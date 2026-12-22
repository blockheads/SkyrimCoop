#!/usr/bin/env python3
"""The two duos' locks from the shell (docs/design/testing.md, The duo lock and Two pairs).

  scripts/duo.py status [--json]       who holds each pair, its queue, their ages
  scripts/duo.py pair [1|2]            show or choose the pair this checkout's commands use (COOP_DUO_PAIR overrides)
  scripts/duo.py run -- <command...>   wait for the duo, hold it while the command runs, stop its games, free it
  scripts/duo.py leave <name or id>    drop a stuck queue place by hand
  scripts/duo.py keep <hold id>        (internal) the keeper of a hold whose games were left running"""
import argparse
import json
import os
import subprocess
import sys
import time

from coop_harness import Session
from coop_harness.common import PAIR, ROOT
from coop_harness.duo_lock import DuoBusy, DuoLock, age, cap_left, polled
from coop_harness.pairs import LIMIT, PAIR_ENV, PAIR_FILE, PAIRS, allowed


def show(pair, state):
    holder = state["holder"]
    left = cap_left(holder, state["queue"])
    print(f"Pair {pair}: " + (f"{DuoLock.describe(holder)}{'' if holder['alive'] else ' (STALE: process ended)'}"
                              + (f" (capped: the first in line takes it in {left:.0f} min)" if left is not None else "")
                              if holder else "free" if allowed(pair) else f"off ({LIMIT})") + (" [this checkout's pair]" if pair == PAIR else ""))
    for index, entry in enumerate(state["queue"], 1):
        print(f"  {index}. {DuoLock.describe(entry)} (waiting {age(entry['since'])}, "
              f"last poll {age(polled(entry))} ago, id {entry['id']})")


def choose(pair, locks):
    """Writes the checkout's pair; refused while one of its commands holds or waits for a pair."""
    if not pair:
        print(f"pair {PAIR}")
        return
    if not allowed(pair):
        sys.exit(f"pair {pair} is off: this machine runs one duo at a time ({LIMIT}=2 allows two)")
    for lock in locks:
        state = lock.status()
        if busy := [entry for entry in [state["holder"], *state["queue"]] if entry and entry["worktree"] == lock.worktree]:
            sys.exit(f"this checkout still uses {lock.label}: {DuoLock.describe(busy[0])}")
    (ROOT / PAIR_FILE).parent.mkdir(parents=True, exist_ok=True)
    (ROOT / PAIR_FILE).write_text(f"{pair}\n")
    print(f"this checkout's commands use pair {pair}; a running MCP server keeps its own until duo_start(pair={pair})"
          + (f". {PAIR_ENV}={os.environ[PAIR_ENV]} is set here and overrides it" if os.environ.get(PAIR_ENV) else ""))


def ready():
    """Answers DuoLock.park, then sends this process's prints and its stop command's to the keeper's log."""
    print("ready", flush=True)
    os.dup2(2, 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    status = commands.add_parser("status")
    status.add_argument("--json", action="store_true")
    run = commands.add_parser("run")
    run.add_argument("--timeout", type=float, default=float(os.environ.get("COOP_DUO_WAIT", 7200)))
    run.add_argument("argv", nargs=argparse.REMAINDER)
    keep = commands.add_parser("keep")
    keep.add_argument("hold")
    leave = commands.add_parser("leave")
    leave.add_argument("who", help="the queue place's name or id (scripts/duo.py status)")
    pair = commands.add_parser("pair")
    pair.add_argument("number", nargs="?", type=int, choices=PAIRS)
    args = parser.parse_args()

    session = Session()
    lock = session.duo_lock()
    if not lock:
        sys.exit("no duo lock on Windows")
    locks = [DuoLock(lock.home, lock.worktree, lock.name, lock.stop_command, pair=each) for each in PAIRS]
    if args.command == "status":
        states = {each.pair: each.status() for each in locks}
        if args.json:
            print(json.dumps(states, indent=1))
            return
        for number, state in states.items():
            show(number, state)
        return
    if args.command == "pair":
        return choose(args.number, locks)
    if args.command == "leave":
        matches = []
        for each in locks:  # a place has one id, and a shared name is never dropped
            matches += each.find_queued(args.who)
        if len(matches) == 1:
            for each in locks:
                each.drop_queued(args.who)
        if len(matches) != 1:
            sys.exit(f"{len(matches)} queue places match {args.who}; none dropped"
                     + "".join(f"\n  id {entry['id']}: {DuoLock.describe(entry)}" for entry in matches))
        print(f"dropped {DuoLock.describe(matches[0])}")
        return
    if args.command == "keep":
        print(f"{time.strftime('%H:%M:%S')} keeping {args.hold} for {lock.worktree}", file=sys.stderr)
        sys.exit(0 if lock.keep(args.hold, session.duo_games_running, ready=ready) else 1)

    argv = args.argv[1:] if args.argv[:1] == ["--"] else args.argv
    if not argv:
        parser.error("run needs a command after --")
    try:
        lock.acquire(" ".join(argv), timeout=args.timeout)
    except DuoBusy as error:
        sys.exit(f"{lock.label} busy after {args.timeout:.0f} s: {error}")
    code = 1
    try:
        code = subprocess.run(argv, env={**os.environ, PAIR_ENV: str(PAIR)}).returncode
    finally:
        if session.duo_games_running():
            session.stop_duo()
        lock.release(f"duo.py run exited {code}")
    sys.exit(code)


if __name__ == "__main__":
    main()
