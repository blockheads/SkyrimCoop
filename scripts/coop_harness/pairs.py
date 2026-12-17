"""The machine's two duos (docs/design/testing.md, Two pairs): which one this checkout uses, and what each one owns.

Pair 1 keeps the names every checkout had before there were two, so older checkouts and their lock work beside this.
Light imports only: the hook and the nudge use it."""
import os
from pathlib import Path

from local_paths import setting

PAIRS = (1, 2)
LIMIT = "COOP_DUO_PAIRS"  # how many duos this machine runs at once: 1 unless the environment or paths.env says 2
PAIR_ENV = "COOP_DUO_PAIR"  # one command's pair; a checkout's own is in build/coop-test/pair (scripts/duo.py pair)
PAIR_FILE = "build/coop-test/pair"


def checkout_pair(root):
    """The pair this checkout's commands use: the environment, then its pair file, else 1."""
    source, raw = PAIR_ENV, os.environ.get(PAIR_ENV, "").strip()
    if not raw:
        source = str(Path(root) / PAIR_FILE)
        try:
            raw = Path(source).read_text().strip()
        except FileNotFoundError:
            return 1
    if raw not in {str(pair) for pair in PAIRS}:
        raise SystemExit(f"{source}: no duo pair {raw!r} (1 or 2)")
    return int(raw)


def allowed(pair):
    """Whether this machine may start that pair's games (LIMIT). Stopping them is always allowed."""
    return pair == 1 or setting(LIMIT, "1") == "2"


def suffix(pair):
    """What a pair's shared files add to pair 1's names: duo.json, duo-2.json."""
    return "" if pair == 1 else f"-{pair}"


def label(pair):
    return "duo" if pair == 1 else f"duo pair {pair}"


def pair_home(root, pair):
    """A checkout's own games of that pair: install, control files, prefixes, saves, logs and evidence."""
    home = Path(root) / "build/coop-test"
    return (home if pair == 1 else home / f"pair-{pair}").resolve()


def first_display(pair):
    """The host's off-screen display; the guest's is the next one."""
    return 99 + 100 * (pair - 1)


def tracy_port(pair, guest):
    return 8086 + 2 * (pair - 1) + bool(guest)
