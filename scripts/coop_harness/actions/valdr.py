"""Valdr, wounded at Moss Mother Cavern, whose death fails the quest he gives."""
from contextlib import contextmanager

from . import native_quests
from .combat import dead_on_both
from .native_quests import MOSS_MOTHER, VALDR, SharedQuest
from ..checks import quests

DEATH_STAGE = 105  # the stage his own death script sets


@contextmanager
def wounded_valdr(ctx):
    """The quest's own Valdr beside both players, with his request in both journals."""
    copy, _ = native_quests.prepare_valdr(ctx)
    try:
        yield WoundedValdr(ctx, copy)
    finally:
        native_quests.read(ctx, MOSS_MOTHER, stop=True)


class WoundedValdr:
    def __init__(self, ctx, copy):
        self.ctx, self.copy = ctx, copy
        self.quest = SharedQuest(ctx, "dunMossMotherQST", MOSS_MOTHER)

    def dies(self):
        self.quest.count_afresh()
        self.ctx.console_on("host", f"{VALDR:X}.kill")

    def expect_dead_on_both(self):
        dead_on_both(self.ctx, VALDR, self.copy)

    def expect_quest_failed_once(self):
        self.quest.expect("his death fails the quest once, in both journals",
                          lambda rows: quests.failed_once(rows, DEATH_STAGE))
