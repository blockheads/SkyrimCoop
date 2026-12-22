"""A Companions job whose spawn point is a reference in a mine neither game has visited."""
from contextlib import contextmanager

from ..checks import quests
from ..checks.story import expected
from ..common import CR03_PELT_ALIAS, CR03_QUEST, CR03_SPAWN_ALIAS, EMBERSHARD_MINE, EMBERSHARD_REFS
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from .menus import objectives

COLLECT, CR03_PELTS = 10, 0x9B156  # its objective, CR03PeltsGotten
POLL_SECONDS = 10  # CR03QuestScript counts the bag's pelts at this interval (UpdateInterval), from Accepted on


@contextmanager
def companions_job(ctx):
    ctx.console_on("host", "stopquest CR03")
    ctx.client_quest_matches(CR03_QUEST, "CR03 is stopped")
    try:
        ctx.console_on("host", "startquest CR03")
        # Its Setup places the pelt last. A player accepts the job in dialogue, after that (quest-change-form.md).
        until(ctx, "the host's job has its sample pelt", lambda: ctx.quest_snapshot("host", CR03_QUEST)["bases"],
              lambda bases: [] if bases.get(CR03_PELT_ALIAS) else ["the sample pelt's role is empty"], 10, setup=True)
        ctx.script_answer("host", "CR03QuestScript", "Accepted", on=CR03_QUEST)
        job = UnvisitedTarget(ctx)
        job.expect_same_job("CR03 runs with the host's roles and words")
        yield job
    finally:
        with cleanup(ctx):
            ctx.console_on("host", "stopquest CR03")


def quest_lets_go(ctx, who, ref, quest):
    demoted = ctx.player_command(who, {"cmd": "demote_reference", "ref": ref, "owner": quest})
    check(ctx, f"[{who}] the quest releases {ref:X}", demoted,
          lambda row: expected(row.get("let_go"), True, "let_go"), setup=True)


def wait_forgotten(ctx, who, ref):
    """Skyrim saves and collects a reference that nothing holds outside the loaded cells."""
    until(ctx, f"[{who}] {ref:X} is forgotten", lambda: ctx.in_memory(who, ref),
          lambda loaded: expected(loaded, False, "in memory"), 10, setup=True)


class UnvisitedTarget:
    def __init__(self, ctx):
        self.ctx = ctx
        self.ref = next((ref for ref in EMBERSHARD_REFS
                         if not ctx.in_memory("host", ref) and not ctx.in_memory("guest", ref)), None)
        if self.ref is None:
            raise Inconclusive("both games must lack a reference from Embershard Mine")

    def job_takes_it(self):
        request = dict(cmd="quest_force_alias", quest=CR03_QUEST, alias=CR03_SPAWN_ALIAS, ref=self.ref,
                       parent=EMBERSHARD_MINE)
        check(self.ctx, f"the job takes {self.ref:X}", self.ctx.game("host").rpc(request),
              lambda row: expected(row.get("ok"), True, f"load {self.ref:X} ({row.get('error')})"))

    def job_drops_it(self):
        """The host's engine forgets the reference, which keeps its saved note of the job."""
        quest_lets_go(self.ctx, "host", self.ref, CR03_QUEST)
        wait_forgotten(self.ctx, "host", self.ref)

    def expect_loaded_on_both(self):
        """Each game reads it from its own plugin, and the journals agree on every role."""
        for who in ("host", "guest"):
            until(self.ctx, f"[{who}] {self.ref:X} is loaded and in the role",
                  lambda: self.ctx.quest_snapshot(who, CR03_QUEST),
                  lambda row: quests.filled(row, CR03_SPAWN_ALIAS, self.ref), 10)
        self.expect_same_job("CR03's roles are the host's")

    def expect_same_job(self, label, *holding):
        """Roles, stages and what each journal tells its player, the pelt's name and the counts included."""
        until(self.ctx, "[guest] the objective of CR03 is shown", lambda: self.ctx.synced_quest("client", CR03_QUEST),
              lambda row: expected(row["objectives"].get(COLLECT), 1, "the collect objective"), 10)
        said = objectives(self.ctx, CR03_QUEST)
        check(self.ctx, "both journals say the same", said, lambda row: quests.same_words(row, *holding))
        until(self.ctx, f"[guest] {label} as on the host",
              lambda: dict(guest=self.ctx.synced_quest("client", CR03_QUEST), host=self.ctx.synced_quest("", CR03_QUEST)),
              lambda rows: quests.job_problems(rows, said, CR03_PELT_ALIAS), 5)

    def host_takes_a_pelt(self):
        """The job counts one of the animal it asks for."""
        pelt = self.ctx.quest_snapshot("host", CR03_QUEST)["bases"].get(CR03_PELT_ALIAS)
        if not pelt:
            raise Inconclusive("the job names no pelt")
        self.ctx.console_on("host", f"player.additem {pelt:X} 1")
        until(self.ctx, "the host's job counts the pelt", lambda: self.ctx.global_value("host", CR03_PELTS),
              lambda count: expected(count, 1, "pelts"), POLL_SECONDS + 5, setup=True)
        self.expect_same_job("CR03 counts one pelt", "(1/")

    def host_loads_the_party(self):
        self.ctx.host_loads_party(quick=False)
        self.expect_same_job("CR03 after the load", "(1/")
