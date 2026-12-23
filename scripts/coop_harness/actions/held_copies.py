"""Wilhelm's copy goes in forced clothes, and the guest's game shows it again."""
from contextlib import contextmanager

from ..common import INSTANCE
from .actors import stack_extras
from ..checks import actors, compare_each
from ..evidence import check, until

VILEMYR_INN = "IvarsteadVilemyrInn"
WILHELM, HIS_OUTFIT = 0x19E08, 0x1BE1A
WORN, WORN_BY_FORCE, OUTFIT_ITEM = 22, 61, 142  # ExtraWorn, ExtraCannotWear, ExtraOutfitItem (0x8E)
FORCED = [OUTFIT_ITEM, WORN, WORN_BY_FORCE]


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


def wears(ctx, worn):
    until(ctx, f"[guest] {WILHELM:X} wears his {HIS_OUTFIT:X} with extras {worn} beside its twin",
          lambda: stack_extras(ctx, "client", WILHELM, HIS_OUTFIT),
          lambda held: actors.stacks_exactly(held, worn, [OUTFIT_ITEM]), 15, setup=True)


def wilhelm_is_forced_into_his_outfit(ctx):
    """His copy then wears a piece it cannot take off beside an equal one that it carries.

    Unwearing the first empties its list into the twin's, the case that freed it twice (16059, 19694): three extras on
    the worn list, so 16059 expects it to survive. A script's EquipItem with abPreventRemoval forces the wear (16066's
    forceEquip), here the console's."""
    wears(ctx, [OUTFIT_ITEM, WORN])
    ctx.console_on("client", f"{WILHELM:X}.equipitem {HIS_OUTFIT:X} 1")
    wears(ctx, FORCED)


def places(ctx):
    return {who: ctx.actor_place(who, WILHELM) for who in INSTANCE}


def host_takes_him_away(ctx):
    """The guest's game disables its own Wilhelm too. An actor without a process keeps what it was forced to wear."""
    ctx.console_on("host", f"{WILHELM:X}.disable")
    until(ctx, "Wilhelm is gone from both games", lambda: places(ctx), actors.taken_away, 10)
    wears(ctx, FORCED)


def host_brings_him_back(ctx):
    """Enabling an actor resets its inventory before it has a process (19800, 37322): the unwear that freed twice."""
    ctx.console_on("host", f"{WILHELM:X}.enable")
    until(ctx, "both games show Wilhelm again", lambda: places(ctx), actors.shown_again, 15)


def expect_nothing_freed_twice(ctx):
    heaps = {who: ctx.game(game).rpc({"cmd": "heap"}) or {} for who, game in INSTANCE.items()}
    check(ctx, "neither game freed a block twice", heaps,
          lambda rows: compare_each(rows, lambda who: [f"[{who}] {p}" for p in actors.heap_history(rows[who])]))
