"""The guest's refused kill move lands as a plain sword hit and leaves the guest in control."""
# recorded: 20261118-121025-frozen-wolf-kill-move.jsonl, 13 calls (scripts/check_scenarios.py)
# hand-written: arm the native listeners after the wolf lands, then watch through the next player input.
from .. import native_pairs
from ...actions.combat import count_item
from ...actions.exchanges import exchanges
from ...actions.magic import reading
from ...checks import denials, pairs
from ...checks.exchanges import refusal
from ...checks.session import field
from ...common import IRON_SWORD, WEAPON_DRAWN, WEAPON_SHEATHED
from ...errors import cleanup
from ...evidence import check, observing, until

NAME = "frozen-wolf-kill-move"
TAGS = ["copies", "kill-move"]
DOC = __doc__


def watch(ctx, op="read", **subjects):
    return {who: reading(ctx, who, "pair_status", op=op, **subjects) for who in native_pairs.PLAYERS}


def run(ctx):
    try:
        with observing("stage a lethal guest swing on the host's wolf"):
            guest = field(reading(ctx, "guest", "pair_status", op="check"), "local", int)
            ctx.staged().append(("item", ("client", f"{IRON_SWORD:X}", count_item(ctx, "client", IRON_SWORD))))
            subjects, ready = native_pairs.prepare(ctx, guest)
            wolf = ready["host"]["victim"]["form"]
            ctx.staged().append(("npc", wolf))
            # A wolf frozen at spawn can leave its copy below the floor. Freeze only after vanilla picks it.
            ctx.freeze("", wolf)
            actors = {who: reading(ctx, who, "actor", actor=row["victim"]["form"])["actor"]
                      for who, row in ready.items()}
            target = denials.target(actors)
            before = watch(ctx, "arm", **subjects)
            check(ctx, "same native actors after freezing", before, lambda rows: pairs.participants(ready, rows), setup=True)
            check(ctx, "only the host wolf is frozen and the guest still has a lethal target", before,
                  lambda rows: denials.frozen(rows, target), setup=True)

        _, mark = ctx.engine_events("")
        with exchanges(ctx) as read:
            ctx.attack("client")
            until(ctx, "host refuses the guest's kill move on this wolf", read,
                  lambda row: refusal(row, "pair", target=target), 5)
            until(ctx, "both wolves fall once with no pair or deferred kill", lambda: watch(ctx),
                  lambda rows: denials.recovered(rows, before, WEAPON_DRAWN), 10)
            ctx.tap("client", "ready")
            until(ctx, "guest sheathes the sword and both games stay clear of the pair", lambda: watch(ctx),
                  lambda rows: denials.recovered(rows, before, WEAPON_SHEATHED), 5)
            check(ctx, "one plain guest sword hit reached the host", ctx.engine_events("", mark, strict=True)[0],
                  lambda events: denials.plain_hit(events, before["host"]["attacker"]["form"], wolf, IRON_SWORD))
    finally:
        for who in native_pairs.PLAYERS:
            with cleanup(ctx):
                ctx.player_command(who, {"cmd": "pair_status", "op": "stop"})
        with cleanup(ctx):
            ctx.unstage()
