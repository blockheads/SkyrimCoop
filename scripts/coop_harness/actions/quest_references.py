"""A Companions job whose spawn point is a reference in a mine neither game has visited."""
from contextlib import contextmanager

from ..checks import quests
from ..checks.story import expected
from ..common import CR03_QUEST, CR03_SPAWN_ALIAS, EMBERSHARD_MINE, EMBERSHARD_REFS
from ..errors import Inconclusive, cleanup
from ..evidence import check, until


@contextmanager
def companions_job(ctx):
    ctx.console_on("host", "stopquest CR03")
    ctx.client_quest_matches(CR03_QUEST, "CR03 is stopped")
    try:
        ctx.console_on("host", "startquest CR03")
        ctx.client_quest_matches(CR03_QUEST, "CR03 runs with the host's roles")
        yield UnvisitedTarget(ctx)
    finally:
        with cleanup(ctx):
            ctx.console_on("host", "stopquest CR03")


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
        demoted = self.ctx.player_command("host", {"cmd": "demote_reference", "ref": self.ref, "owner": CR03_QUEST})
        check(self.ctx, f"the job releases {self.ref:X}", demoted,
              lambda row: expected(row.get("let_go"), True, "let_go"), setup=True)
        until(self.ctx, f"the host forgets {self.ref:X}", lambda: self.ctx.in_memory("host", self.ref),
              lambda loaded: expected(loaded, False, "in memory"), 10, setup=True)

    def expect_loaded_on_both(self):
        """Each game reads it from its own plugin, and the journals agree on every role."""
        for who in ("host", "guest"):
            until(self.ctx, f"[{who}] {self.ref:X} is loaded and in the role",
                  lambda: self.ctx.quest_snapshot(who, CR03_QUEST),
                  lambda row: quests.filled(row, CR03_SPAWN_ALIAS, self.ref), 10)
        self.ctx.client_quest_matches(CR03_QUEST, "CR03's roles are the host's")
