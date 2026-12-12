#!/usr/bin/env python3
"""Keep the old actor-side flags, registry components and hook-side dispatch out of the plugin."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LAYERS = ("sync", "engine", "hooks", "adapters", "plugin")
RETIRED = re.compile(r"\b(?:IsCopy|IsActorCopy|IsLocal|IsLocalPlayer|IsOtherPlayer|CopyActor|CopyRef|OwnedActor|"
                     r"OwnedRef|RemoteComponent|LocalComponent|ActorTokens|OnCopy|OnLocal)\b")
DISPATCH = re.compile(r"(?:->|\.)\s*(?:Copy|Own)\s*\(")


def mentions(root=ROOT):
    """Adapters and plugin callbacks can look up a copy. Hooks only forward."""
    for layer in LAYERS:
        for path in sorted((root / "Code" / layer).rglob("*")):
            if path.suffix not in (".h", ".cpp"):
                continue
            for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                code = line.split("//", 1)[0]
                if RETIRED.search(code) or (layer in ("hooks", "engine", "sync") and DISPATCH.search(code)):
                    yield f"{path.relative_to(root).as_posix()}:{number}: {line.strip()}"


def main(root=ROOT):
    found = list(mentions(root))
    print(f"retired actor-side checks: {len(found)} (must be 0)")
    if found:
        print("\n".join(found))
    return int(bool(found))


if __name__ == "__main__":
    sys.exit(main())
