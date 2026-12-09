#!/usr/bin/env python3
"""Functions of ours that nothing calls: the plugin's dev link drops each function no caller reaches (/opt:ref, with
/Gy's section per function) and lists what it kept in SkyrimCoop.map. A function defined out of line in one of our
.cpp files (a no-duplicates COMDAT; an inline or template copy is "any") that the map lacks is dead: delete it.
Reads the objects and map of the last plugin build. Run by scripts/check.sh after the plugin's build
(docs/design/lint.md, Dead code)."""
import concurrent.futures
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LLVM = ROOT / "build/toolchains/LLVM/bin"
# The targets whose objects make the plugin (Code/<layer>, xmake's .objs/<target>: its own and the static libraries
# it links), and what is not ours.
TARGETS = ("SkyrimCoopObjects", "SkyrimCoopPlugin", "SkyrimCoopEngine", "SkyrimCoopSync", "SkyrimEncoding", "Network", "BaseLib",
           "CommonLib", "UiModels")
# The global operator new and delete we replace (??2, ??3, ??_U, ??_V): the runtime's callers pick the forms.
REPLACED = re.compile(r"^\?\?(2|3|_U|_V)@YA")
NOT_OURS = re.compile(r"/Code/(external|tests)/")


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
            storage = line
        elif line.startswith("Number: "):
            number = int(line[8:])
        elif line.startswith("Selection: "):
            selection[number] = line[11:].split(" ")[0]
        elif line == "}" and name is not None and kind is not None:
            if ("Function" in kind and "External" in (storage or "") and selection.get(section) == "NoDuplicates"
                    and not REPLACED.match(name)):
                found.append(name)
            name = kind = storage = None
    return found


def functions_of(path):
    out = subprocess.run([str(LLVM / "llvm-readobj"), "--symbols", str(path)], capture_output=True, text=True).stdout
    return path, comdat_functions(out)


def source_of(obj_path):
    """The .cpp an object was built from; a deleted source leaves its stale object behind."""
    return ROOT / re.sub(r".*?/(Code/.*)\.obj$", r"\1", obj_path.as_posix())


def kept(map_path):
    """The symbol names the map lists (its publics and statics)."""
    names = set()
    for line in map_path.read_text(errors="replace").splitlines():
        parts = line.split()
        if len(parts) >= 3 and re.match(r"^[0-9a-fA-F]{4}:[0-9a-fA-F]{8}$", parts[0]):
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
        print(f"dead_code: no {map_path.relative_to(ROOT)}: build the plugin in dev mode (a link flag change needs "
              "a relink: delete SkyrimCoop.dll)")
        return 1
    found = [path for target in TARGETS for path in (ROOT / objects / target).rglob("*.obj")
             if not NOT_OURS.search(str(path)) and source_of(path).exists()]
    # A source that changed targets leaves its old target's object behind: the newest object is the one linked.
    newest = {}
    for path in found:
        source = source_of(path)
        if source not in newest or path.stat().st_mtime > newest[source].stat().st_mtime:
            newest[source] = path
    files = list(newest.values())
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        defined = dict(pool.map(functions_of, files))
    names = kept(map_path)
    dead = sorted({(name, path) for path, each in defined.items() for name in each if name not in names},
                  key=lambda pair: (str(pair[1]), pair[0]))
    if not dead:
        print(f"dead_code: every one of our {sum(map(len, defined.values()))} out-of-line functions is reached")
        return 0
    pretty = demangle([name for name, _ in dead])
    print(f"Functions nothing calls ({len(dead)}): delete them, or call them (docs/design/lint.md, Dead code)")
    for name, path in dead:
        print(f"  {source_of(path).relative_to(ROOT)}: {pretty.get(name, name)}")
    return 1


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
