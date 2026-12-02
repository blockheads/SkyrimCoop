#!/usr/bin/env python3
"""Run shared specs in Skyrim, or print their steps with --dry (no games required)."""
import sys
from coop_harness import Session
from coop_harness.scenarios import specs


def duo_specs(all_specs, names):
    """The duo's specs among the named ones (all when none are named), and the named ones it cannot run."""
    known = {spec["name"]: spec for spec in all_specs}
    if not names:
        return [spec["name"] for spec in all_specs if spec.get("duo", True)], []
    refused = [f"{name} (unknown)" if name not in known else f"{name} (GameTests only: \"duo\": false)"
               for name in names if not known.get(name, {}).get("duo", True) or name not in known]
    return [name for name in names if name in known and known[name].get("duo", True)], refused


def main():
    session = Session()
    try:
        arguments = sys.argv[1:]
        if "--dry" in arguments:
            specs.dry(session, [a.removeprefix("spec:") for a in arguments if a != "--dry"])
            return
        names = [a for a in arguments if not a.startswith("-") and not a.isdigit()]
        options = [a for a in arguments if a not in names]
        selected, refused = duo_specs(specs.load(session), [n.removeprefix("spec:") for n in names])
        if refused:
            # An empty name list would run the whole suite: refuse instead.
            sys.exit(f"coop_specs: cannot run on the duo: {', '.join(refused)}")
        selected = ["spec:" + name for name in selected]
        sys.argv = [sys.argv[0], "scenario", *selected, *options]
        session.cli()
    finally:
        session.close()


if __name__ == "__main__":
    main()
