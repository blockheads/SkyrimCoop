"""Each player prays at a different shrine in a temple."""
from contextlib import contextmanager

from .pickup import PLAYERS
from ..checks import story
from ..checks.story import present
from ..common import HOME_CELL, SHRINE_CELL, SHRINES
from ..errors import cleanup
from ..evidence import check, until

ALTARS = {"host": SHRINES[""], "guest": SHRINES["client"]}  # each player's shrine and the blessing it gives


@contextmanager
def unblessed_party(ctx):
    """Both players in the temple without a blessing. Nobody keeps one afterwards."""
    try:
        ctx.both_go(SHRINE_CELL)
        check(ctx, "both players start unblessed", blessings(ctx),
              lambda row: story.blessings(row, {who: [] for who in PLAYERS}), setup=True)
        yield
    finally:
        for who in PLAYERS:
            with cleanup(ctx):
                if ctx.blessings(who):
                    ctx.console_on(who, "player.dispelallspells")
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def blessings(ctx):
    return {who: sorted(ctx.blessings(who)) for who in PLAYERS}


def pray(ctx, who):
    shrine, blessing = ALTARS[who]
    ctx.place_before(who, shrine, 150)
    ctx.activate_on(who, shrine)
    until(ctx, f"[{who}] blessed by shrine {shrine:X}", lambda: sorted(ctx.blessings(who)),
          lambda spells: present(spells, blessing, "blessings"), 5)


def expect_own_blessing_only(ctx):
    wanted = {who: [blessing] for who, (_, blessing) in ALTARS.items()}
    check(ctx, "each player holds only their own blessing", blessings(ctx), lambda row: story.blessings(row, wanted))
