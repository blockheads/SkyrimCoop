"""Check the cases actually linked into the rewrite's Catch2 v2 GameTests binary."""
import re
import subprocess
import sys
from pathlib import Path


def listing(binary, option, *filters):
    # Catch2 v2 returns the number listed (the low byte on Unix).
    result = subprocess.run([binary, option, *filters], text=True, stdout=subprocess.PIPE)
    lines = result.stdout.splitlines()
    if option == "--list-tags":
        lines = [tag for line in lines for tag in re.findall(r"\[([^]]+)\]", line)]
    if result.returncode not in (len(lines), len(lines) % 256):
        raise SystemExit(f"Could not list {option} (exit {result.returncode})")
    return lines


def check_rule_links(known, tags):
    stale = sorted(set(tags) - known)
    if stale:
        raise SystemExit("Unknown requirement tags\n" + "\n".join(stale))
    # Every rule needs a game case. Some engine facts can only be observed in Skyrim.
    missing = sorted(tag for tag in known.difference(tags) if ":R" in tag)
    if missing:
        raise SystemExit("Requirements without a linked GameTest\n" + "\n".join(missing))


def check(binary):
    docs = Path(__file__).resolve().parents[1] / "docs" / "requirements"
    known = {f"req:{file.relative_to(docs).with_suffix('').as_posix()}:{number}"
             for file in docs.rglob("*.md")
             for number in re.findall(r"\*\*([RE]\d+)\.", file.read_text())}
    tags = [tag for tag in listing(binary, "--list-tags") if tag.startswith("req:")]
    if not tags:
        raise SystemExit("No requirement tags in GameTests")
    check_rule_links(known, tags)

    # Let Catch apply its own filters. A test can exercise several rules.
    names = set(listing(binary, "--list-test-names-only"))
    linked = set(listing(binary, "--list-test-names-only", ",".join(f"[{tag}]" for tag in tags)))
    internal = set(listing(binary, "--list-test-names-only", "[infrastructure]"))
    missing = names - linked - internal
    print(f"GameTests {len(linked)}/{len(names)} linked to {len(tags)} requirements or engine facts, "
          f"{len(internal - linked)} infrastructure cases")
    if missing:
        raise SystemExit("Missing requirement tags\n" + "\n".join(sorted(missing)))


if __name__ == "__main__":
    check(sys.argv[1])
