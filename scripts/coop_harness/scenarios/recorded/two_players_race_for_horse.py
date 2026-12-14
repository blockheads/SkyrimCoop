"""Both players press Activate on a free horse. The host drives and the refused guest can walk away."""
# recorded: 20261117-084441-two-players-race-for-horse.jsonl, 16 calls (scripts/check_scenarios.py)
# hand-written: schedule both edges of Activate and follow the losing rider on both screens.
from .. import native_mounts
from ...actions.exchanges import exchanges
from ...actions.magic import reading
from ...checks import combat, denials, mounts
from ...checks.exchanges import refusal
from ...common import ACTIVATE_KEY, FLOAT_TOLERANCE, LOW_PELVIS, OUTDOOR_CELL, RAISED_PELVIS
from ...errors import Inconclusive, cleanup
from ...evidence import observing, sample, until

NAME = "two-players-race-for-horse"
TAGS = ["movement", "ownership", "spawn"]
DOC = __doc__


def activate(ctx):
    # Skyrim acts on E's release. Only the first input of each lane is scheduled.
    def edge(down):
        lanes = [lambda who=who: ctx.key(who, ACTIVATE_KEY, down) for who in mounts.PLAYERS]
        results = ctx.together(lanes, sync="frame", lead=0.4 if down else 0.12)
        sample(ctx, "Activate down" if down else "Activate up", results)
        if ctx.landed_apart(results) is None:
            raise Inconclusive(f"missing Activate timing for one or both games: {results}")

    try:
        edge(True)
    finally:
        edge(False)


def run(ctx):
    try:
        with observing("stage both players at a new Riverwood horse"):
            ctx.both_go(OUTDOOR_CELL)
            subject = native_mounts.shared_horse(ctx, native_mounts.place_horse(ctx))

            def seats():
                return {who: reading(ctx, who, "mount_status", subject=subject) for who in mounts.PLAYERS}

            forms = {who: row["horse"]["form"] for who, row in seats().items()}
            ctx.staged().append(("npc", forms["host"]))
            ctx.name_handle("horse", forms)
            for who in mounts.PLAYERS:
                native_mounts.approach(ctx, subject, who)
            free = until(ctx, "both players see Ride on the same free horse", seats, denials.ready_to_race, 8, setup=True)
            initial = mounts.identities(free)
            target = denials.target({who: reading(ctx, who, "actor", actor=form)["actor"] for who, form in forms.items()})
            ctx.line_delay(150)

        with exchanges(ctx) as read:
            with observing("simultaneous Activate presses"):
                activate(ctx)
            until(ctx, "the guest loses its press on this horse", read,
                  lambda row: refusal(row, "ride", target=target), 5)
            ctx.line_delay(0)

        def riding(rows):
            return denials.race_result(rows, initial)

        won = until(ctx, "only the host holds the saddle and steering on both games", seats, riding, 15)
        guest = mounts.PLAYERS["guest"]

        def bodies():
            return {who: reading(ctx, who, "actor", actor=row["riders"][guest]["form"]).get("actor")
                    for who, row in won.items()}

        until(ctx, "the guest stands upright on both games", bodies,
              lambda rows: denials.standing(rows, LOW_PELVIS, RAISED_PELVIS, FLOAT_TOLERANCE), 10)
        start = won["guest"]["riders"][guest]["position"]
        ctx.press("client", "back")
        try:
            until(ctx, "the guest can walk back from the saddle", lambda: ctx.my_position("client"),
                  lambda at: combat.moved(at, start, 30, horizontal=True), 5)
        finally:
            with cleanup(ctx):
                ctx.release("client", "back")
        until(ctx, "the host keeps driving after the guest walks away", seats, riding, 5)
        ctx.horse_owned_by("horse", "host")
        ctx.get_off("")
        until(ctx, "the same horse is free on both games", seats,
              lambda rows: denials.race_result(rows, initial, riding=False), 15)
        ctx.expect("horse", "agree")
    finally:
        with cleanup(ctx):
            ctx.unstage()
