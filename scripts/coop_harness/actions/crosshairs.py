"""What a player's crosshair finds, and the prompt Skyrim writes for it."""
from contextlib import contextmanager

from ..errors import cleanup

LUCAN = "lucan_valerius"  # the scene names the NPCs around by their own names
LEANING = 3  # Actor sit state: in its furniture


@contextmanager
def lucans_counter(ctx):
    """The party in the Riverwood Trader with the clock stopped, so Lucan's schedule keeps him at his counter."""
    try:
        ctx.scene(at="coc RiverwoodRiverwoodTrader")
        ctx.stage(dict(players=dict(host=dict(near=LUCAN, gap=110, bearing=30),
                                    guest=dict(near=LUCAN, gap=110, bearing=90))))
        yield Crosshairs(ctx)
    finally:
        with cleanup(ctx):
            ctx.unstage()


@contextmanager
def players_face_to_face(ctx):
    try:
        ctx.name_players()
        ctx.place_before("guest", "host_player", 100)
        yield Crosshairs(ctx)
    finally:
        with cleanup(ctx):
            ctx.unstage()


class Crosshairs:
    def __init__(self, ctx):
        self.ctx = ctx

    @contextmanager
    def sneaking(self, who):
        try:
            self.ctx.sneak(who, True)
            yield
        finally:
            with cleanup(self.ctx):
                self.ctx.sneak(who, False)

    def expect_lucan_leans(self):
        """Lucan walks to his counter by himself. Both games show him leaning on it."""
        self.ctx.expect(LUCAN, "actor", value=LEANING, field="state.sit_sleep", seconds=120.0)

    def expect_finds_lucan(self, who):
        """The player turns to him in first person and the crosshair takes him."""
        self.ctx.expect_crosshair(LUCAN, who)

    def expect_finds_player(self, who, other):
        self.ctx.expect_crosshair(f"{other}_player", who)

    def expect_no_prompt(self, who, other, word):
        self.ctx.expect_prompt_lacks(who, f"{other}_player", word)
