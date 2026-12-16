#!/usr/bin/env python3
"""Functions of ours that nothing calls: the plugin's dev link drops each function no caller reaches (/opt:ref, with
/Gy's section per function) and lists what it kept in SkyrimCoop.map. A function defined out of line in one of our
.cpp files (a no-duplicates COMDAT; an inline or template copy is "any") that the map lacks is dead: delete it.
Ask xmake for the configured Windows compile commands and read only those dev objects and their map.
Run after the plugin build (docs/design/lint.md, Dead code)."""
import concurrent.futures
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LLVM = ROOT / "build/toolchains/LLVM/bin"
# Code/plugin/xmake.lua and Code/sync/xmake.lua. Include whole archives: a member the linker never
# pulls in is still code to check. The loader and vanilla harness link separately.
TARGETS = {"SkyrimCoopPlugin", "SkyrimCoopObjects", "SkyrimCoopEngine", "SkyrimCoopSync", "SkyrimCoopRules",
           "SkyrimSaveTransfer", "SkyrimEncoding", "Network", "BaseLib", "CommonLib", "UiModels"}
# The global operator new and delete we replace (??2, ??3, ??_U, ??_V): the runtime's callers pick the forms.
REPLACED = re.compile(r"^\?\?(2|3|_U|_V)@YA")


def compile_commands():
    """A previous lint or clangd database can belong to another configuration or predate a source move."""
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
        output = Path(directory)
        subprocess.run(["bash", "scripts/xmake-msvc.sh", "project", "-k", "compile_commands",
                        output.relative_to(ROOT).as_posix()], cwd=ROOT, stdout=subprocess.DEVNULL, check=True)
        return json.loads((output / "compile_commands.json").read_text(encoding="utf-8"))


def arguments(entry):
    return entry.get("arguments") or shlex.split(entry.get("command", "").replace("\\", "/"))


def uses_harness(entry):
    args = arguments(entry)
    for i, arg in enumerate(args):
        if arg in ("-D", "/D") and i + 1 < len(args):
            arg += args[i + 1]
        if arg in ("-DCOOP_TEST_HARNESS=1", "/DCOOP_TEST_HARNESS=1"):
            return True
    return False


def object_name(entry):
    if entry.get("output"):
        return entry["output"]
    args = arguments(entry)
    for i, arg in enumerate(args):
        if arg in ("-Fo", "/Fo", "-o") and i + 1 < len(args):
            return args[i + 1]
        if arg.startswith(("-Fo", "/Fo")):
            return arg[3:]
    raise ValueError(f"no object output for {entry['file']}")


def plugin_objects(entries, objects, map_path, root=ROOT):
    """Map each active object to its source, even if another target built the same source more recently."""
    linked = map_path.stat().st_mtime_ns
    sources = {}
    missing = TARGETS.copy()
    layers = {"adapters", "base", "common", "encoding", "engine", "hooks", "network", "plugin", "sync", "ui_models"}
    for entry in entries:
        directory = root / entry["directory"].replace("\\", "/")
        source = (directory / entry["file"].replace("\\", "/")).resolve()
        if source.suffix != ".cpp" or not source.is_relative_to(root / "Code"):
            continue
        path = source.relative_to(root / "Code")
        if path.parts[0] in ("external", "tests"):
            continue
        obj = (directory / object_name(entry).replace("\\", "/")).resolve()
        if not obj.is_relative_to(objects):
            continue
        parts = obj.relative_to(objects).parts
        if len(parts) < 5 or parts[0] not in TARGETS or parts[1:4] != ("windows", "x64", "dev"):
            continue
        if parts[0] == "SkyrimCoopObjects" and uses_harness(entry):
            layers.add("harness")
        rule = path.parts[0] == "sync" and len(path.parts) >= 4 and path.parts[2] == "rules"
        if rule and parts[0] != "SkyrimCoopRules":
            raise ValueError(f"{path} must compile in SkyrimCoopRules (found in {parts[0]})")
        if not source.stat().st_mtime_ns <= obj.stat().st_mtime_ns <= linked:
            raise ValueError(f"stale object or map for {source.relative_to(root)}: rebuild SkyrimCoopPlugin")
        missing.discard(parts[0])
        sources[obj] = source.relative_to(root)
    if missing:
        raise ValueError(f"no Windows dev objects for {', '.join(sorted(missing))}: check the plugin configuration")
    # Looking only at compile commands would miss a file dropped from the build entirely.
    expected = {p.relative_to(root) for layer in layers for p in (root / "Code" / layer).rglob("*.cpp")}
    absent = expected.difference(sources.values())
    if absent:
        raise ValueError("not in the plugin build: " + ", ".join(sorted(p.as_posix() for p in absent)))
    return sources


def comdat_functions(readobj_text):
    """External functions in a no-duplicates COMDAT section, from llvm-readobj --symbols of one object."""
    found, selection, section = [], {}, None
    name = number = storage = kind = None
    for line in readobj_text.splitlines():
        line = line.strip()
        if line.startswith("Name: "):
            name = line[6:]
        elif line.startswith("Section: "):
            match = re.search(r"\((\d+)\)$", line)
            section = int(match[1]) if match else None
        elif line.startswith("ComplexType: "):
            kind = line
        elif line.startswith("StorageClass: "):
            storage = line.split()[1]
        elif line.startswith("Number: "):
            number = int(line[8:])
        elif line.startswith("Selection: "):
            selection[number] = line[11:].split(" ")[0]
        elif line == "}" and name is not None and kind is not None:
            if ("Function" in kind and storage == "External" and selection.get(section) == "NoDuplicates"
                    and not REPLACED.match(name)):
                found.append(name)
            name = kind = storage = None
    return found


def functions_of(path):
    out = subprocess.run([str(LLVM / "llvm-readobj"), "--symbols", str(path)],
                         capture_output=True, text=True, check=True).stdout
    return path, comdat_functions(out)


def kept(map_path):
    """The symbol names the map lists (its publics and statics)."""
    names = set()
    for line in map_path.read_text(errors="replace").splitlines():
        parts = line.split()
        # Section ranges have the same first column, but no symbol address in the third.
        if (len(parts) >= 3 and re.fullmatch(r"[0-9a-fA-F]{4}:[0-9a-fA-F]{8}", parts[0])
                and re.fullmatch(r"[0-9a-fA-F]+", parts[2])):
            names.add(parts[1])
    return names


def demangle(names):
    """{mangled: readable} by llvm-undname, which echoes each name, then its demangling, then a blank line."""
    if not names:
        return {}
    out = subprocess.run([str(LLVM / "llvm-undname")], input="\n".join(names), capture_output=True, text=True).stdout
    blocks = [block.splitlines() for block in out.strip().split("\n\n")]
    return {block[0]: block[1] for block in blocks if len(block) == 2}


def main(build="build/windows/x64/dev", objects="build/.objs"):
    map_path = ROOT / build / "SkyrimCoop.map"
    if not map_path.exists():
        print(f"dead_code: no {map_path}: build the plugin in dev mode (a link flag change needs "
              "a relink: delete SkyrimCoop.dll)")
        return 1
    try:
        files = plugin_objects(compile_commands(), (ROOT / objects).resolve(), map_path)
        names = kept(map_path)
        if not names:
            raise ValueError(f"no symbols in {map_path}")
        with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 4) as pool:
            defined = dict(pool.map(functions_of, files))
        if not any(defined.values()):
            raise ValueError("no out-of-line functions found: check /Gy and llvm-readobj")
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"dead_code: {error}", file=sys.stderr)
        return 1
    dead = sorted({(name, path) for path, each in defined.items() for name in each if name not in names},
                  key=lambda pair: (str(pair[1]), pair[0]))
    if not dead:
        print(f"dead_code: every one of our {sum(map(len, defined.values()))} out-of-line functions is reached")
        return 0
    pretty = demangle([name for name, _ in dead])
    print(f"Functions nothing calls ({len(dead)}): delete them, or call them (docs/design/lint.md, Dead code)")
    for name, path in dead:
        print(f"  {files[path].as_posix()}: {pretty.get(name, name)}")
    return 1


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
