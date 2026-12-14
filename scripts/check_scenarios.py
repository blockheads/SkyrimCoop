#!/usr/bin/env python3
"""Every scenario added since origin/dev says where it came from (docs/design/repro-mcp.md, Robustness): a recorded one
carries record_export's `# recorded:` stamp, a hand-written registration a `# hand-written: <why>` comment on its line.
New flows are the registry's names on this branch that the base lacks, so a loop's new input counts and a move into a
loop does not. Also report any loss from the default gate by name. Run by scripts/check.sh."""
import io
import json
import re
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
REGISTRATIONS = "scripts/coop_harness/registrations.py"
RECORDED = "scripts/coop_harness/scenarios/recorded/"
# A registration's name in either quote, plain or an f-string.
ADD = re.compile(r"""^\s*registry\.add\(f?(['"])(?P<name>.+?)\1""")
NAMES = ("import json, sys; sys.path.insert(0, 'scripts'); from coop_harness.registry import Registry; "
         "from coop_harness.registrations import register_flows; r = Registry(); register_flows(r); "
         "print(json.dumps([sorted(r), sorted(f.name for f in r.values() if 'gate' in f.tags)]))")


def spells(template, name):
    """Whether a registration's name (an f-string's `{...}` matching anything) spells `name`."""
    return re.fullmatch(".+".join(map(re.escape, re.split(r"\{[^}]*\}", template))), name) is not None


def unstated(new_names, registrations, recorded_files):
    """The new flows with no origin: `new_names` the names the base lacks, `registrations` registrations.py's text,
    `recorded_files` {path: text} of the recorded scenario files added. A new name no registry.add line spells is a
    recorded or spec flow: its file says its origin."""
    lines = [(match["name"], line) for line in registrations.splitlines() if (match := ADD.match(line))]
    missing = [f"{name} ({REGISTRATIONS})" for name in sorted(new_names)
               if (adds := [line for template, line in lines if spells(template, name)])
               and not any("# hand-written:" in line for line in adds)]
    missing += [path for path, text in recorded_files.items()
                if not path.endswith("__init__.py") and not re.search(r"^# (recorded|hand-written):", text, re.M)]
    return missing


def git(*arguments, text=True):
    return subprocess.run(["git", "-C", str(ROOT), *arguments], capture_output=True, text=text).stdout


def flow_names(tree):
    """All names and the gate subset in a checkout of the scripts at `tree`."""
    done = subprocess.run([sys.executable, "-c", NAMES], cwd=tree, capture_output=True, text=True)
    if done.returncode:
        raise SystemExit(f"check_scenarios: could not list the flows in {tree}:\n{done.stderr[-2000:]}")
    return tuple(map(set, json.loads(done.stdout)))


def main():
    base = git("merge-base", "HEAD", "origin/dev").strip()
    if not base:
        print("check_scenarios: no origin/dev to compare with; skipped")
        return 0
    with tempfile.TemporaryDirectory() as tree:
        # A base from before the shared specs went registers them from their folder.
        paths = ["scripts", *git("ls-tree", "--name-only", base, "Code/tests/specs").split()]
        tarfile.open(fileobj=io.BytesIO(git("archive", base, *paths, text=False))).extractall(tree, filter="data")
        names, gate = flow_names(ROOT)
        previous, previous_gate = flow_names(tree)
    if dropped := previous_gate - gate:
        print("check_scenarios: dropped from the gate since origin/dev:", ", ".join(sorted(dropped)))
        return 1
    new_names = names - previous
    added = set(git("diff", "--name-only", "--diff-filter=A", base, "--", RECORDED).split())
    added |= set(git("ls-files", "--others", "--exclude-standard", "--", RECORDED).split())
    files = {path: (ROOT / path).read_text() for path in sorted(added) if path.endswith(".py") and (ROOT / path).exists()}
    if missing := unstated(new_names, (ROOT / REGISTRATIONS).read_text(), files):
        print("New scenarios that don't say where they came from:")
        for each in missing:
            print(f"  {each}")
        print("Record them through the skyrim-coop MCP (record_export stamps them), or say why not: a "
              "`# hand-written: <why>` comment on the registry.add line (or atop the file).")
        return 1
    print(f"check_scenarios: {len(new_names)} new flow(s) and {len(files)} recorded file(s) say their origin")
    return 0


if __name__ == "__main__":
    sys.exit(main())
