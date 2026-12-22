"""Wilhelm's copy leaves the guest's view in forced clothes and is shown again by the host's load."""
from contextlib import contextmanager

from .actors import stack_extras
from ..checks import actors, compare_each
from ..evidence import check, until

VILEMYR_INN = "IvarsteadVilemyrInn"
WILHELM, HIS_OUTFIT = 0x19E08, 0x1BE1A
WORN, WORN_BY_FORCE, OUTFIT_ITEM = 22, 61, 142  # ExtraWorn, ExtraCannotWear, ExtraOutfitItem (0x8E)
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


def wilhelm_is_forced_into_his_outfit(ctx):
    """His copy then wears a piece it cannot take off beside an equal one that it carries.

    Unwearing the first empties its list into the twin's, the case that freed it twice (16059, 19694): three extras on
    the worn list, so 16059 expects it to survive. A script's EquipItem with abPreventRemoval forces the wear (16066's
    forceEquip), here the console's."""
    worn, twin = [OUTFIT_ITEM, WORN], [OUTFIT_ITEM]

    def wears(worn):
        until(ctx, f"[guest] {WILHELM:X} wears his {HIS_OUTFIT:X} with extras {worn} beside its twin",
              lambda: stack_extras(ctx, "client", WILHELM, HIS_OUTFIT),
              lambda held: actors.stacks_exactly(held, worn, twin), 15, setup=True)

    wears(worn)
    ctx.console_on("client", f"{WILHELM:X}.equipitem {HIS_OUTFIT:X} 1")
    wears([*worn, WORN_BY_FORCE])


def party_leaves_him_behind(ctx):
    ctx.both_go("QASmoke")


def host_loads_the_party(ctx):
    """The world ends on both games. The guest's game shows every held copy again as it goes."""
    ctx.host_loads_party(quick=False)


def expect_nothing_freed_twice(ctx):
    heaps = {who: ctx.game(game).rpc({"cmd": "heap"}) or {} for who, game in GAMES.items()}
    check(ctx, "neither game freed a block twice", heaps,
          lambda rows: compare_each(rows, lambda who: [f"[{who}] {p}" for p in actors.heap_history(rows[who])]))
