"""Wilhelm's copy leaves the guest's view in forced clothes and is shown again by the host's load."""
from contextlib import contextmanager

from ..checks import actors, compare_each
from ..evidence import check, until

VILEMYR_INN = "IvarsteadVilemyrInn"
WILHELM, HIS_OUTFIT = 0x19E08, 0x1BE1A
WORN, WORN_BY_FORCE, LEVELED_BASE = 22, 61, 142  # ExtraWorn, ExtraCannotWear, ExtraLeveledItemBase
GAMES = dict(host="", guest="client")


@contextmanager
def heap_watched(ctx):
    """Both games record every free from their start. They boot again with the recording if it was off."""
    ctx.count_double_frees()
    try:
        yield
    finally:
        ctx.unstage()


def party_visits_vilemyr_inn(ctx):
    ctx.both_go(VILEMYR_INN)


def expect_wilhelm_wears_one_of_two(ctx):
    """His copy wears an outfit piece that it cannot take off beside an equal one that it carries.

    Unwearing the first empties its list into the twin's, the case that freed it twice (16059, 19694): three extras on
    the worn list, so 16059 expects it to survive. Our copy's equip no longer forces the wear (20261219-191659:
    [[142, 22], [142]]); a script's EquipItem with abPreventRemoval does (16066's forceEquip), here the console's."""
    def stacks():
        reply = ctx.game("client").rpc({"cmd": "stack_extras", "object": WILHELM, "item": HIS_OUTFIT}, timeout=10) or {}
        if reply.get("ok") is not True or not isinstance(reply.get("stacks"), list):
            return None
        return [stack.get("types") if isinstance(stack, dict) else None for stack in reply["stacks"]]

    worn, twin = [LEVELED_BASE, WORN, WORN_BY_FORCE], [LEVELED_BASE]
    until(ctx, f"[guest] {WILHELM:X} wears his {HIS_OUTFIT:X} beside its twin", stacks,
          lambda held: actors.stacks_exactly(held, [LEVELED_BASE, WORN], twin) if not any(
              isinstance(types, list) and WORN_BY_FORCE in types for types in held or []) else [], 15, setup=True)
    ctx.console_on("client", f"{WILHELM:X}.equipitem {HIS_OUTFIT:X} 1")
    until(ctx, f"[guest] {WILHELM:X}'s {HIS_OUTFIT:X} is worn by force beside its twin", stacks,
          lambda held: actors.stacks_exactly(held, worn, twin), 15, setup=True)


def party_leaves_him_behind(ctx):
    ctx.both_go("QASmoke")


def host_loads_the_party(ctx):
    """The world ends on both games. The guest's game shows every held copy again as it goes."""
    ctx.host_loads_party(quick=False)


def expect_nothing_freed_twice(ctx):
    heaps = {who: ctx.game(game).rpc({"cmd": "heap"}) or {} for who, game in GAMES.items()}
    check(ctx, "neither game freed a block twice", heaps,
          lambda rows: compare_each(rows, lambda who: [f"[{who}] {p}" for p in actors.heap_history(rows[who])]))
