"""Bleak Falls Barrow's pillar lever and the word wall at its end."""
from contextlib import contextmanager

from ..errors import cleanup

PILLAR_LEVER = 0xAA8C3  # the same placed reference in both games
WALL, WORD, DRAUGR_TRIGGER = 0x709D4, 0x13E22, 0x493B7


@contextmanager
def barrow(ctx, cell):
    """Both players in one part of the barrow with the clock stopped."""
    try:
        ctx.scene(at=f"coc {cell}")
        yield
    finally:
        with cleanup(ctx):
            ctx.unstage()


@contextmanager
def pillar_room(ctx):
    with barrow(ctx, "BleakFallsBarrow01"):
        ctx.name_handle("pillar_lever", {"host": PILLAR_LEVER, "guest": PILLAR_LEVER})
        ctx.place_before("guest", PILLAR_LEVER, 120)
        ctx.place_before("host", PILLAR_LEVER, 250)
        yield


def pull_lever(ctx, who):
    """The lever moves once on both screens, whoever pulls it."""
    ctx.use_object_graphs("client" if who == "guest" else "", "pillar_lever", inputs=["Lever_PlayerPush"],
                          until="LeverPushReset")


@contextmanager
def word_wall(ctx):
    """The wall before anyone has read it, saved so that another reader can start over."""
    with barrow(ctx, "BleakFallsBarrow02"):
        ctx.checkpoint("wall-before")
        yield WordWall(ctx)


class WordWall:
    def __init__(self, ctx):
        self.ctx = ctx

    def start_over(self):
        self.ctx.retry("wall-before")

    def looks(self, who):
        self.ctx.place_before(who, WALL, 150 if who == "guest" else 220)

    def guest_looks_at_the_draugr(self):
        """The guest stands in reach of the wall with its back to the word."""
        self.ctx.place_before("guest", WALL, 290, 90)
        self.ctx.face("guest", "draugr")

    def expect_still_unread(self):
        self.ctx.expect_wall_waits("guest", look_target=WALL, word=WORD)

    def expect_read_by_party(self):
        """Both players know the word, and the draugr's trigger is armed on both games."""
        self.ctx.expect_word_wall_read(word=WORD, enables=DRAUGR_TRIGGER, seconds=15)
