"""Faendal in Riverwood, who asks the player for help against Sven."""
from contextlib import contextmanager

from . import expectations
from .travel import visiting
from ..errors import cleanup

LETTER_QUEST = "FreeformRiverwood01"
ASKED_TO_HELP = ["problem with Sven", "hope"]


@contextmanager
def faendal(ctx):
    """Both players beside Faendal in Riverwood, with the clock stopped."""
    with visiting(ctx, "coc Riverwood"):
        try:
            ctx.go_to("client", "faendal", 250.0)
            ctx.go_to("", "faendal", 150.0)  # last: he walks on, over a bridge
            yield Faendal(ctx)
        finally:
            with cleanup(ctx):
                ctx.close_dialogues()


class Faendal:
    def __init__(self, ctx):
        self.ctx = ctx

    def host_offers_help(self):
        self.ctx.talk("", "faendal", ASKED_TO_HELP)
        self.ctx.wait_npc_quiet()

    def expect_letter_quest_on_both(self):
        expectations.stage(self.ctx, LETTER_QUEST, 10, 5)
