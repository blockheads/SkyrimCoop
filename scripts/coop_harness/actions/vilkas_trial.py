"""The Companions' trial, where Vilkas counts three hits from the player he spars with."""
from contextlib import contextmanager

from ..checks import quests
from ..checks.story import expected
from ..common import C00_QUEST, MELEE_GAP, VILKAS, VILKAS_HATE, VILKAS_TRAINING
from ..errors import Inconclusive, cleanup
from ..evidence import check, until


@contextmanager
def sparring_match(ctx):
    """Vilkas waits on the stage for his three hits. The guest has a sword drawn."""
    try:
        ctx.console_on("host", "resetquest C00VilkasTrainingQuest")
        ctx.console_on("host", "setstage C00 20")
        expect_stage(ctx, C00_QUEST, 20)
        vilkas = ctx.stage_host_npc(VILKAS)
        ctx.console_on("host", "setstage C00VilkasTrainingQuest 10")
        expect_stage(ctx, VILKAS_TRAINING, 10)
        full = ctx.host_npc_health(VILKAS)
        if type(full) not in (int, float):
            raise Inconclusive("no full health reading for Vilkas")
        ctx.give_sword("guest")
        ctx.draw("guest")
        yield Trial(ctx, vilkas, full)
    finally:
        with cleanup(ctx):
            ctx.release_host_npc(VILKAS)
        for command in (f"{VILKAS:X}.setfactionrank {VILKAS_HATE:X} -1", f"{VILKAS:X}.stopcombat",
                        f"{VILKAS:X}.restoreav health 1000", "resetquest C00VilkasTrainingQuest"):
            with cleanup(ctx):
                ctx.console_on("host", command)


def expect_stage(ctx, quest, stage):
    until(ctx, f"quest {quest:X} is at stage {stage}", lambda: ctx.quest_stage("host", quest),
          lambda value: expected(value, stage, "stage"), 5, setup=True)


class Trial:
    def __init__(self, ctx, vilkas, full):
        self.ctx, self.vilkas, self.full = ctx, vilkas, full

    def guest_hits_vilkas(self):
        """Each hit knocks Vilkas back, and he heals before the next one."""
        self.ctx.place_before("guest", self.vilkas, MELEE_GAP)
        until(self.ctx, "Vilkas's health is full", lambda: self.ctx.host_npc_health(VILKAS),
              lambda health: quests.healed(health, self.full), 5)
        self.ctx.attack("guest")

    def expect_hit_counted(self):
        """He loses health on the host without taking the blow for someone else's."""
        self.ctx.hit_lands(VILKAS, self.full, "the guest's hit")
        check(self.ctx, "Vilkas accepts the guest's hit", self.ctx.quest_snapshot("host", VILKAS_TRAINING), quests.trial)

    def expect_passed(self):
        until(self.ctx, "the trial is passed", lambda: self.ctx.quest_snapshot("host", VILKAS_TRAINING),
              lambda row: quests.trial(row, passed=True), 5)
