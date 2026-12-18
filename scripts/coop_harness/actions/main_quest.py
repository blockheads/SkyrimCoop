"""Two moments of the main quest, reached from late saves, that act on the player."""
from contextlib import contextmanager

from .exchanges import exchanges
from .pickup import PLAYERS
from ..checks import story
from ..checks.exchanges import host_vision
from ..checks.story import expected
from ..common import DYNAMIC_MOTIONS, MQ105, MQ206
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

    def expect_vision_bodies_rest_on_the_host(self):
        """The vision's corpses lie where Alduin's attack left them, and Skyrim wakes them again late in the fight:
        settled 37.2 to 38.4 s after appearing on one game alone (three boots) and 37.8 s on the host in a session,
        after a last wake in stage 35, the fight. Stage 40 followed it (41.45 s after setstage, the corpses asleep
        from about 40.9 s; one boot). So: the fight over, then the host, which simulates them, has them asleep; the
        guest then has check_world's own wait to follow the last rest."""
        until(self.ctx, "MQ206 past the vision's fight (stage 40)", lambda: self.ctx.quest_stage("host", MQ206),
              lambda stage: story.stage_reached(stage, 40), 90)
        until(self.ctx, "the vision's jointed bodies asleep on the host", lambda: self.ctx.world_state("host"),
              lambda world: story.vision_bodies_awake(world, DYNAMIC_MOTIONS), 30)

    def expect_guest_followed_the_host(self):
        """The guest's own copy of the story's move must not lead a trip."""
        until(self.ctx, "the guest followed the host's scripted trip", self.read, host_vision, 30)


class Greybeards:
    """The Way of the Voice, whose greeting scene gives the player a package to run."""

    def __init__(self, ctx):
        self.ctx = ctx
        ctx.needs_quest(MQ105, "The Way of the Voice", "LateAfterDragonRising")

    def scene(self):
        return (self.ctx.player_snapshot("host").get("ai_state") or {}).get("scene")

    def packages(self):
        return {who: (self.ctx.player_snapshot(who).get("ai") or {}).get("running_package") for who in PLAYERS}

    def greet_the_dragonborn(self):
        self.ctx.console_on("host", "setstage MQ105 270")
        until(self.ctx, "the scene casts the host's player", self.scene, lambda value: story.changed(value, 0), 60)

    def expect_both_take_part(self):
        until(self.ctx, "the guest runs the host player's package", self.packages, story.scene_packages, 15)

    def expect_both_released(self):
        until(self.ctx, "the scene releases the host's player", self.scene, lambda value: expected(value, 0, "scene"), 180)
        until(self.ctx, "the guest runs independently again", self.packages,
              lambda row: story.scene_packages(row, released=True), 15)
