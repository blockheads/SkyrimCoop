"""A late guest inherits a running effect and a held fade exactly once."""
import math

from . import pickup, population
from .. import probes
from ..common import FADE_TO_BLACK_IMOD, HOME_CELL
from ..utilities import log


SEQUENCE = 0x613A4  # TG05SequenceImod, animated for 165 seconds.
HOLD = 0xF756E  # FadeToBlackHoldImod has no timer.
STAGED = {FADE_TO_BLACK_IMOD, SEQUENCE, HOLD}


def images(ctx, who):
    return [image for image in ctx.screen(who)["images"] if image["form"] in STAGED]


def age(rows, held_strength):
    if len(rows) != 2 or {row["form"] for row in rows} != {SEQUENCE, HOLD}:
        return None
    sequence = next(row for row in rows if row["form"] == SEQUENCE)
    hold = next(row for row in rows if row["form"] == HOLD)
    if not (math.isclose(hold["strength"], held_strength, abs_tol=1e-5)
            and math.isclose(sequence["strength"], 0.1, abs_tol=1e-5)):
        return None
    value = sequence["elapsed"]
    if sequence["animated"] and not hold["animated"] and 0 < value < sequence["duration"]:
        return value
    return None


def reject_replay(ctx, who, rows):
    if any(row["form"] == FADE_TO_BLACK_IMOD for row in rows):
        raise ctx.failure(f"[{who}] replayed the expired fade after entry {rows}")


def restored(ctx, before):
    screen = ctx.screen("guest")
    reject_replay(ctx, "guest", screen["images"])
    snapshot = screen["last_load"]
    effects = [row for row in snapshot["images"] if row["form"] in STAGED]
    if (snapshot["number"] <= before or len(effects) != 2
            or {row["form"] for row in effects} != {SEQUENCE, HOLD}
            or not all(math.isclose(row["strength"], 0.1, abs_tol=1e-5) for row in effects)):
        raise ctx.failure(f"Guest did not restore both original effects from the save: {snapshot}")
    return effects


def sent(ctx):
    counts = probes.read(ctx, "host")["counters"]
    return (counts.get("sent NotifyEntry bytes", {}).get("count", 0),
            counts.get("sent NotifySaveChunk bytes", {}).get("count", 0))


def transferring(ctx, start):
    entries, chunks = sent(ctx)
    if chunks <= start[1]:
        return False
    # This clean join has Waiting and Transfer. Ready would let ordinary live playback pass the check.
    if entries - start[0] != 2:
        raise ctx.failure(f"Missed the image transfer window after {entries - start[0]} entry notifications")
    return True


def run(ctx):
    """Observe a short fade expiring, then join mid-sequence and remove each survivor on both games."""
    population.fresh(ctx, HOME_CELL)
    session = ctx.start_session("", _game=ctx.host)
    if images(ctx, "host"):
        raise ctx.failure("The host already has an effect needed by the image check")
    last = {}

    def sample(who):
        last[who] = images(ctx, who)
        return last[who]

    for form in (HOLD, SEQUENCE, FADE_TO_BLACK_IMOD):
        ctx.script_call("host", "ImageSpaceModifier", "Apply", [0.1], on=form)
    ctx.wait_for("three distinct effects before the fade ends",
                 lambda: {row["form"] for row in sample("host")} == STAGED, 5, explain=lambda: str(last))
    ctx.wait_for("short fade ended while the other two stayed active",
                 lambda: (age(sample("host"), 0.1) or 0) >= 4, 10, explain=lambda: str(last))
    initial = age(last["host"], 0.1)
    log(f"Images before arrival {last}")

    # The first chunk proves that the file is fixed. Change the same form while the guest loads it.
    start = sent(ctx)
    before = ctx.screen("guest")["last_load"]["number"]
    ctx.start_session(f"join {session['port']}", _game=ctx.guest, until="joining")
    ctx.wait_for("host sending the save with the original fade", lambda: transferring(ctx, start), 60)
    ctx.script_call("host", "ImageSpaceModifier", "Remove", on=HOLD)
    ctx.script_call("host", "ImageSpaceModifier", "Apply", [0.25], on=HOLD)
    ctx.wait_for("host playback at the new strength", lambda: age(sample("host"), 0.25), 5,
                 explain=lambda: str(last))

    if not transferring(ctx, start):
        raise ctx.failure("Host transfer counters reset before the new fade appeared")
    log("Host replaced the fade after transfer began and before guest admission")

    def installed():
        state = (ctx.guest.read_status() or {}).get("session", {})
        if state.get("state") == "failed":
            raise ctx.failure(f"Image transfer failed: {state}")
        return state.get("state") == "ready"

    ctx.wait_for("guest entered the party", installed, 195, _game=ctx.guest)
    log(f"Guest image list on load {restored(ctx, before)}")
    pickup.connect(ctx)
    if sent(ctx)[0] - start[0] != 3:
        raise ctx.failure("Expected one Ready after the replacement fade")

    first = None

    def aligned():
        nonlocal first
        for who in pickup.PLAYERS:
            reject_replay(ctx, who, sample(who))
        host, guest = (age(last[who], 0.25) for who in pickup.PLAYERS)
        if host is None or guest is None or min(host, guest) < initial or abs(host - guest) >= 1:
            if first is not None:
                raise ctx.failure(f"Images fell out of sync after alignment: {last}")
            return False
        if first is None:
            first = min(host, guest)
        return min(host, guest) >= first + 2

    ctx.wait_for("the replacement strength and clocks stay aligned for two game seconds", aligned, 10,
                 explain=lambda: str(last))
    log(f"Images after arrival {last}")
    for form in (HOLD, SEQUENCE):
        ctx.script_call("host", "ImageSpaceModifier", "Remove", on=form)
    ctx.wait_for("one Remove per form clears both games",
                 lambda: not any(sample(who) for who in pickup.PLAYERS), 5, explain=lambda: str(last))
    log(f"Images after removal {last}")
