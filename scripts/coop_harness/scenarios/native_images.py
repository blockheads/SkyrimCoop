"""A late guest inherits a running effect and a held fade exactly once."""
from . import pickup, population
from ..common import FADE_TO_BLACK_IMOD, HOME_CELL
from ..utilities import log


SEQUENCE = 0x613A4  # TG05SequenceImod, animated for 165 seconds.
HOLD = 0xF756E  # FadeToBlackHoldImod has no timer.
STAGED = {FADE_TO_BLACK_IMOD, SEQUENCE, HOLD}


def images(ctx, who):
    return [image for image in ctx.screen(who)["images"] if image["form"] in STAGED]


def age(rows):
    if len(rows) != 2 or {row["form"] for row in rows} != {SEQUENCE, HOLD}:
        return None
    sequence = next(row for row in rows if row["form"] == SEQUENCE)
    hold = next(row for row in rows if row["form"] == HOLD)
    value = sequence["elapsed"]
    if sequence["animated"] and not hold["animated"] and 0 < value < sequence["duration"]:
        return value
    return None


def run(ctx):
    """Observe a short fade expiring, then join mid-sequence and remove each survivor on both games."""
    population.fresh(ctx, HOME_CELL)
    ctx.start_session("", _game=ctx.host)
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
                 lambda: (age(sample("host")) or 0) >= 4, 10, explain=lambda: str(last))
    initial = age(last["host"])
    log(f"Images before arrival {last}")
    pickup.connect(ctx)

    def aligned():
        host, guest = (age(sample(who)) for who in pickup.PLAYERS)
        return (host is not None and guest is not None and min(host, guest) >= initial
                and abs(host - guest) < 1)

    ctx.wait_for("one copy of each active image, at the host's point in the sequence", aligned, 10,
                 explain=lambda: str(last))
    log(f"Images after arrival {last}")
    for form in (HOLD, SEQUENCE):
        ctx.script_call("host", "ImageSpaceModifier", "Remove", on=form)
    ctx.wait_for("one Remove per form clears both games",
                 lambda: not any(sample(who) for who in pickup.PLAYERS), 5, explain=lambda: str(last))
    log(f"Images after removal {last}")
