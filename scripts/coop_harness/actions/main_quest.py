"""A moment of the main quest, reached from a late save, that acts on the player."""
from contextlib import contextmanager

from .exchanges import exchanges
from .pickup import PLAYERS
from ..checks import story
from ..checks.exchanges import host_vision
from ..common import MQ206
from ..evidence import sample, until


@contextmanager
def throat_of_the_world(ctx):
    """Alduin's Bane under way, with the guest's travel requests recorded from before the Scroll is read."""
    ctx.needs_quest(MQ206, "Alduin's Bane", "LateAfterElderKnowledge")
    with exchanges(ctx) as read:
        yield ElderScroll(ctx, read)


class ElderScroll:
    def __init__(self, ctx, read):
        self.ctx, self.read = ctx, read
        self.before = self.positions()
        sample(ctx, "before the Elder Scroll vision", self.before)

    def positions(self):
        return {who: self.ctx.my_position(who) for who in PLAYERS}

    def host_reads_it(self):
        self.ctx.console_on("host", "setstage MQ206 20")

    def expect_party_in_the_vision(self):
        until(self.ctx, "both players moved into the vision", self.positions,
              lambda row: story.vision_arrival(row, self.before), 60)

    def expect_guest_followed_the_host(self):
        """The guest's own copy of the story's move must not lead a trip."""
        until(self.ctx, "the guest followed the host's scripted trip", self.read, host_vision, 30)
