#!/usr/bin/env python3
"""The RE notes this branch added since origin/dev hold up (docs/re/README.md): every IDA notes or journal row names a
real Address Library ID at its own RVA (build_re_data.py drops a bad row silently), and the notes and
docs/re/systems/ name functions rather than citing IDA's auto names (sub_...; journals are history, not checked); and
every engine function is typed once, in Code/engine/Functions/, and called and hooked through that type
(engine_function_problems), agreeing with the prototypes set by hand in IDA (prototype_problems;
docs/re/systems/engine-functions.md). Run by scripts/check.sh."""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "scripts"), str(ROOT / "scripts/re")]
from address_library import load as load_address_library  # noqa: E402
from skyrim_runtime import library_name  # noqa: E402

AUTO_NAME = re.compile(r"\bsub_[0-9A-Fa-f]{6,}\b")
NOTES = re.compile(r"^docs/re/ida_notes(?:_(?P<version>[\d.]+))?\.tsv$")
JOURNAL = re.compile(r"^docs/re/journal/(?P<version>[\d.]+)/[^/]+\.tsv$")


def version_of(path):
    """The runtime whose Address Library a notes or journal file uses (ida_notes.tsv is 1.6.1170's)."""
    match = NOTES.match(path) or JOURNAL.match(path)
    return (match.group("version") or "1.6.1170") if match else None


def row_problem(path, line, library):
    """What is wrong with one added row, or None. `library` is {id: rva}, or None when not installed."""
    if line.startswith(("id\t", "time\t")):
        return None
    parts = line.split("\t")
    if JOURNAL.match(path):
        if len(parts) != 5:
            return f"{len(parts)} columns, not 5"
        ident, rva = parts[2], parts[3]
        if not ident:
            return None  # no ID: a declaration, a data rename, or code the Address Library doesn't list
    else:
        if len(parts) < 3:
            return f"{len(parts)} columns, not 4"
        ident, rva = parts[0], parts[1]
    if not ident.isdigit():
        return f"ID {ident!r} is not a number"
    try:
        offset = int(rva, 16)
    except ValueError:
        return f"RVA {rva!r} is not hex"
    if library is not None and library.get(int(ident)) != offset:
        actual = library.get(int(ident))
        return f"ID {ident} is not in the Address Library" if actual is None else \
            f"ID {ident} is at {actual:#x}, not {offset:#x}"
    return None


def problems(added, libraries):
    """`added` {path: [added lines]}; `libraries` {version: {id: rva} or None}. Returns one line per problem."""
    found = []
    for path, lines in sorted(added.items()):
        version = version_of(path)
        for line in lines:
            if version and (problem := row_problem(path, line, libraries.get(version))):
                found.append(f"{path}: {problem}: {line[:100]}")
            elif (path.startswith("docs/re/systems/") or NOTES.match(path)) and (match := AUTO_NAME.search(line)):
                found.append(f"{path}: {match.group(0)} is IDA's auto name; name the function in IDA and use the "
                             f"name (with its ID): {line.strip()[:100]}")
    return found


TABLE = "Code/engine/Functions/"
# A hook typed apart from the table: a trampoline with its own signature, or a raw MinHook/FunctionHook install of an
# engine address. Call-site trampolines (SwapCall, PutCall) hook a call, not an ID, and keep their own type.
UNTYPED = (
    (re.compile(r"\bHooks::Trampoline<(?!\s*Engine::SignatureOf<)"), "a trampoline typed apart from its ID: "
     "Hooks::TrampolineOf<id> (or Hooks::Trampoline<Engine::SignatureOf<id>> shared by IDs of one signature)"),
    (re.compile(r"\bMH_CreateHook\(\s*\w+\.GetPtr\(\)"), "an engine function hooked through MinHook: Hooks::HookNow<id>"),
    (re.compile(r"\bFunctionHook\("), "a FunctionHook built by hand: HOOK_ID, Hooks::Chain or Hooks::HookNow"),
)


def engine_function_problems(uses, texts):
    """What breaks the one-signature rule, as lines. `uses` is build_re_data.scan_our_code()'s {id: [use]} (both
    runtimes' merged), `texts` {path: source} of Code/. Each engine function has one ENGINE_SIGNATURE, in
    Code/engine/Functions/, that something calls or hooks; every hook takes its type from there (the compiler checks
    a hook's type against it: FunctionHook.h)."""
    found = []
    for ident, each in sorted(uses.items()):
        signatures = [use for use in each if use["kind"] == "signature"]
        found += [f"{use['file']}:{use['line']}: ENGINE_SIGNATURE({ident}) outside {TABLE}" for use in signatures
                  if not use["file"].startswith(TABLE)]
        if len(signatures) > 1:
            found.append(f"ENGINE_SIGNATURE({ident}) more than once: "
                         + ", ".join(f"{use['file']}:{use['line']}" for use in signatures))
        if signatures and not any(use["kind"] in ("call", "hook") for use in each):
            found.append(f"{signatures[0]['file']}:{signatures[0]['line']}: ENGINE_SIGNATURE({ident}) is neither "
                         "called nor hooked: delete it")
    for path, text in sorted(texts.items()):
        if path.startswith("Code/engine/Hooks/") or not path.startswith(("Code/engine/", "Code/plugin/", "Code/harness/")):
            continue
        for number, line in enumerate(text.splitlines(), 1):
            found += [f"{path}:{number}: {why}" for pattern, why in UNTYPED
                      if not line.lstrip().startswith("//") and pattern.search(line)]
    return found


def split_arguments(text):
    """A parameter list's parameters, split at its own commas (not a template's or a function type's)."""
    found, depth, current = [], 0, ""
    for char in text:
        depth += (char in "<([") - (char in ">)]")
        if char == "," and depth == 0:
            found.append(current.strip())
            current = ""
        else:
            current += char
    found.append(current.strip())
    return [each for each in found if each and each != "void"]


def register_class(text):
    """How a value travels on x64: "f" in an XMM register (float, double), else "i" (an integer register or memory,
    pointers and IDA's __int64 alike; IDA's hand types often say __int64 for a pointer)."""
    return "f" if re.search(r"\b(float|double)\b", text) and not re.search(r"[*&\[]", text) else "i"


def prototype_of(signature):
    """(return class, [parameter classes]) of an ENGINE_SIGNATURE type `R(A, B)` or an IDA one `R __fastcall f(A, B)`;
    None for a variadic one."""
    text = re.sub(r"\s*noexcept$", "", signature.strip())
    if not text.endswith(")"):
        return None
    depth, start = 0, None
    for index in range(len(text) - 1, -1, -1):  # the parameter list's own bracket: a parameter may hold brackets
        depth += (text[index] == ")") - (text[index] == "(")
        if depth == 0:
            start = index
            break
    if start is None or "..." in text[start:]:
        return None
    head, arguments = text[:start].strip(), text[start + 1:-1]
    # IDA names the function after a calling convention; ours is the return type alone.
    convention = re.search(r"\b__\w+\b", head)
    returns = head[:convention.start()] if convention else head
    return register_class(returns), [register_class(each) for each in split_arguments(arguments)]


def prototype_problems(uses, types):
    """ENGINE_SIGNATUREs that disagree with a prototype set by hand in IDA (`types`: {id: IDA signature}, the RE
    journals' latest function type each): their count of parameters, or which travel in XMM registers."""
    found = []
    for ident, ida in sorted(types.items()):
        ours = next((use for use in uses.get(ident, []) if use["kind"] == "signature"), None)
        theirs = prototype_of(ida)
        if not ours or not theirs or not (mine := prototype_of(ours["type"])):
            continue
        if len(mine[1]) != len(theirs[1]):
            why = f"{len(mine[1])} parameters, IDA's type {len(theirs[1])}"
        elif mine != theirs:
            why = "float parameters or return differ from IDA's type"
        else:
            continue
        found.append(f"{ours['file']}:{ours['line']}: ENGINE_SIGNATURE({ident}) {why}: {ida}")
    return found


def journaled_types(version="1.7.104"):
    """{id: the latest function type the RE journals set}."""
    import journal
    return {row.id: row.item["signature"] for row in journal.load_all(ROOT, version)
            if row.op == "type" and row.id is not None and row.item.get("kind") == "function"}


def scan_both_runtimes():
    """scan_our_code() for each runtime, merged: an ID one runtime's #if leaves out is still used by the other."""
    import build_re_data
    merged = {}
    for runtime in ("1.7.104", "1.6.1170"):
        build_re_data.configure_runtime(runtime)
        for ident, each in build_re_data.scan_our_code().items():
            seen = merged.setdefault(ident, [])
            seen += [use for use in each if use not in seen]
    build_re_data.configure_runtime()
    return merged


def our_sources():
    return {str(path.relative_to(ROOT)): path.read_text(errors="replace") for path in sorted((ROOT / "Code").rglob("*"))
            if path.suffix in (".h", ".cpp")}


def git(*arguments):
    return subprocess.run(["git", "-C", str(ROOT), *arguments], capture_output=True, text=True).stdout


def added_lines(base):
    """{path: [lines added since base]} for the RE docs, untracked files whole."""
    added, path = {}, None
    for line in git("diff", "-U0", base, "--", "docs/re").splitlines():
        if line.startswith("+++ "):
            path = line[6:] if line.startswith("+++ b/") else None
        elif path and line.startswith("+"):
            added.setdefault(path, []).append(line[1:])
    for path in git("ls-files", "--others", "--exclude-standard", "--", "docs/re").split():
        added[path] = (ROOT / path).read_text().splitlines()
    return added


def library(version):
    path = ROOT / "build/runtime-vendor" / version / "Data/SKSE/Plugins" / library_name(version)
    return load_address_library(path) if path.exists() else None


def main():
    uses = scan_both_runtimes()
    if found := engine_function_problems(uses, our_sources()):
        print("Engine functions not typed once in Code/engine/Functions/ (docs/re/systems/engine-functions.md):")
        for each in found:
            print(f"  {each}")
        return 1
    if found := prototype_problems(uses, journaled_types()):
        print("Engine signatures that disagree with IDA's hand-set types (docs/re/systems/engine-functions.md):")
        for each in found:
            print(f"  {each}")
        return 1
    base =git("merge-base", "HEAD", "origin/dev").strip()
    if not base:
        print("check_re: no origin/dev to compare with; skipped")
        return 0
    added = added_lines(base)
    versions = {version_of(path) for path in added} - {None}
    libraries = {version: library(version) for version in versions}
    if found := problems(added, libraries):
        print("RE notes added on this branch that don't hold up:")
        for each in found:
            print(f"  {each}")
        return 1
    unchecked = sorted(version for version, ids in libraries.items() if ids is None)
    note = f" (no Address Library for {', '.join(unchecked)}: IDs not checked)" if unchecked else ""
    print(f"check_re: {sum(map(len, added.values()))} added RE line(s) hold up{note}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
