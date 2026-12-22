"""Whether `run` may play the next scenario on the pair it already has (docs/design/testing.md, One pair for
consecutive scenarios). The decision is pure: readings in, (go, reason) out."""
from dataclasses import dataclass
import hashlib
import json
import sys

from .common import BUNDLED_START, DLL, LOADER, ROOT, UI_SOURCE
from .duo_lock import CAP_MINUTES
from .errors import TestFailure

GIB = 1 << 30

# A hard stop: memory no reading sees (Wine's heaps, the driver's) still ends with the pair.
FLOWS_PER_PAIR = 10
# A game's resident and swapped bytes over its reading after the first baseline settle. A connected game settles
# at about 2.2 GiB and grew 0.25 GiB over a 20-scenario soak round on one pair (2026-10-23).
GROWTH_BYTES = 1 * GIB
# Below this the machine has no room to spare: one pair takes about 5 GiB, a boot more while it loads.
MIN_AVAILABLE_BYTES = 2 * GIB
# Share of the last 10 s some task stood waiting for memory: the kernel is reclaiming hard; idle reads 0.
MAX_PRESSURE_SOME_AVG10 = 10.0


@dataclass(frozen=True)
class Decision:
    go: bool
    reason: str

    kept: bool = False  # the run ends here and leaves the pair for this checkout's next run

    def row(self):
        action = "keep the pair for the next run" if self.kept else "next flow on this pair" if self.go else "stop the pair"
        return {"action": action, "reason": self.reason}


def footprint(game):
    return game["rss_bytes"] + game["swap_bytes"]


def rebase(reference, games):
    """The reference readings, with a game whose process changed (a scenario restarted it) counted from now."""
    updated = dict(reference)
    for name, now in games.items():
        if "pid" in now and (name not in updated or updated[name].get("pid") != now["pid"]):
            updated[name] = now
    return updated


def decide(*, uses, reference, games, machine, waited_minutes, ending=False):
    """uses: flows played on this pair over its life; reference: each game's reading after the first settle
    (rebase first); games: their readings now; machine: utilities.machine_reading(); waited_minutes: how long the
    pair was held with someone in the queue (duo_lock.waited_minutes), None when nobody waits. ending: the run
    ends here, and a pair the guards allow is kept only while nobody waits."""
    if uses >= FLOWS_PER_PAIR:
        return Decision(False, f"{uses} flows on this pair (cap {FLOWS_PER_PAIR})")
    if waited_minutes is not None and waited_minutes >= CAP_MINUTES:
        return Decision(False, f"held {waited_minutes:.0f} min with others waiting (cap {CAP_MINUTES:.0f} min)")
    for name, now in sorted(games.items()):
        if "pid" not in now:
            return Decision(False, f"{name}'s memory unreadable: {now.get('unavailable', 'no process')}")
        grown = footprint(now) - footprint(reference[name])
        if grown > GROWTH_BYTES:
            return Decision(False, f"{name} grew {grown / GIB:.2f} GiB since the first settle "
                                   f"(limit {GROWTH_BYTES / GIB:.2f})")
    available = machine.get("mem_available_kb")
    if available is not None and available * 1024 < MIN_AVAILABLE_BYTES:
        return Decision(False, f"the machine has {available / (1 << 20):.1f} GiB available "
                               f"(minimum {MIN_AVAILABLE_BYTES / GIB:.0f})")
    pressure = machine.get("memory_pressure", {}).get("some", {}).get("avg10")
    if pressure is not None and pressure >= MAX_PRESSURE_SOME_AVG10:
        return Decision(False, f"memory pressure some avg10 {pressure:.1f}% (limit {MAX_PRESSURE_SOME_AVG10:g}%)")
    growth = ", ".join(f"{name} {(footprint(now) - footprint(reference[name])) / GIB:+.2f} GiB"
                       for name, now in sorted(games.items()))
    if ending:
        if waited_minutes is not None:
            return Decision(False, "the run ends and someone is waiting: not kept")
        return Decision(True, f"{uses} of at most {FLOWS_PER_PAIR} flows played; {growth}", kept=True)
    return Decision(True, f"flow {uses + 1} of at most {FLOWS_PER_PAIR}; {growth}")


def source_hashes():
    """What a boot deploys from this checkout: the plugin, the loader, the UI files and the bundled start plugin."""
    files = [DLL, LOADER, ROOT / "assets" / BUNDLED_START]
    files += sorted(path for path in UI_SOURCE.rglob("*") if path.is_file()) if UI_SOURCE.is_dir() else []
    return {str(path.relative_to(ROOT) if path.is_relative_to(ROOT) else path):
            hashlib.sha256(path.read_bytes()).hexdigest() for path in files if path.is_file()}


def adoption_problem(record, key, sources, boot):
    """Why a run may not adopt the kept pair `record` (KEPT_FILE) for a flow booting with `key`, or None.
    sources: source_hashes() now; boot: the running games' boot.json."""
    if not record:
        return "no record of a kept pair"
    if record.get("key") != json.loads(json.dumps(key)):
        return "the next scenarios boot with other arguments"
    if changed := sorted(name for name in record.get("sources", {}).keys() | sources.keys()
                         if record["sources"].get(name) != sources.get(name)):
        return "rebuilt or changed since the pair booted: " + ", ".join(changed)
    if not boot or record.get("boot_started") != boot.get("started"):
        return "the running games are not the kept pair"
    return None


KEEPER = [sys.executable, str(ROOT / "scripts/duo.py"), "keep"]  # holds the duo for games left running
KEPT_FILE = "kept-pair.json"  # beside the host's boot.json: what the next run needs to adopt the pair


def game_readings(ctx):
    """Each game's Skyrim process: pid, resident, swapped and virtual bytes (or why it could not be read)."""
    games = {}
    for game in ctx.games:
        name = game.name or "host"
        try:
            pid = ctx.game_process(game.name)
            games[name] = {"pid": pid, **ctx.process_memory(pid)}
        except (TestFailure, OSError, ValueError) as error:
            games[name] = {"unavailable": str(error)}
    return games


def describe(games, machine):
    """One log line: each game's footprint and the machine's room."""
    parts = [f"{name} pid {game['pid']} {footprint(game) / GIB:.2f} GiB" if "pid" in game
             else f"{name} unreadable" for name, game in sorted(games.items())]
    if "mem_available_kb" in machine:
        parts.append(f"available {machine['mem_available_kb'] / (1 << 20):.1f} GiB, "
                     f"swap used {machine.get('swap_used_kb', 0) / (1 << 20):.1f} GiB")
    if (pressure := machine.get("memory_pressure", {}).get("some", {}).get("avg10")) is not None:
        parts.append(f"pressure {pressure:.1f}%")
    return "; ".join(parts)
