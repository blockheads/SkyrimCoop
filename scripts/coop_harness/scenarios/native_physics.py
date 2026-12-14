"""Drop a guest-held tankard on both games using the normal keyboard handler."""
import time

from . import carry, pickup
from ..checks import bodies
from ..checks.carry import carrying_problems, grip
from ..checks.inventory import ready
from ..checks.pickup import matches
from ..errors import GameCrash, Inconclusive, TestFailure
from ..evidence import check, sample, until


def run(ctx):
    """Hold E to grab, lift, then tap E to drop in the Sleeping Giant Inn."""
    pickup.connect(ctx)
    player = (ctx.game("guest").read_status() or {}).get("player_id")
    if type(player) is not int or player <= 1:
        raise Inconclusive(f"missing guest player number ({player!r})")
    carry.place_at_tankard(ctx)

    def read():
        try:
            return carry.both(ctx)
        except GameCrash:
            raise
        except TestFailure as error:
            raise Inconclusive(f"tankard reading unavailable: {error}") from error

    before = until(ctx, "Both games see the same loose tankard", read, bodies.loose, 10, setup=True)
    until(ctx, "guest takes input before the lift", lambda: bool(ctx.takes_input("guest")), ready, 10, setup=True)
    carry.press_at_tankard(ctx, "guest", 1.0)
    until(ctx, "Guest holds the tankard", read, lambda r: carrying_problems(r, before, player), 10)
    high = lift(ctx, read, before, player)

    carry.key(ctx, "guest", "e", 0.12)
    flying = until(ctx, "Guest writes the released flight", read, lambda r: bodies.flight(r, player), 4)
    flight = flying["guest"]["physics"]["action"]
    rest = until(ctx, "Host confirms one quiet orientation and position", read,
                 lambda r: bodies.reliable_rest(r, flight, high), 10)
    time.sleep(1)
    check(ctx, "Tankard stays at the reliable rest", read(),
          lambda r: bodies.reliable_rest(r, flight, high, rest["guest"]["physics"]["action"]))


def lift(ctx, read, before, player):
    # A sudden turn can break the grip. Share the lift deadline with the two-game readback.
    deadline = time.monotonic() + 10
    action = ctx.act_start("guest", {
        "name": "lift the tankard", "turn": {"pitch": -24, "rate": 30},
        "keep": [{"holding": carry.TANKARD}], "until": ["aimed"], "seconds": 10,
    })
    outcome = ctx.act_finish("guest", action, max(0, deadline - time.monotonic()))
    check(ctx, "Guest keeps hold through the lift", outcome, bodies.action_done)

    def held():
        rows = read()
        if lost := grip(rows, before, player):
            sample(ctx, "Guest retains the tankard", rows, lost)
            raise ctx.failure("Tankard grip interrupted: " + " | ".join(lost))
        return rows

    raised = until(ctx, "Both bodies lift", held, lambda r: bodies.lifted(r, before, player),
                   max(0, deadline - time.monotonic()))
    return raised["guest"]["body"][2]


def released(rows, writer):
    return matches(bodies.flight, rows, writer)


def resting(rows, flight, high):
    return matches(bodies.reliable_rest, rows, flight, high)
