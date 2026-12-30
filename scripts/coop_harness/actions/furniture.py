"""The cooking spit a player works at, and Riverwood's sawmill which Hod drives."""
from contextlib import contextmanager

from ..checks import Missing, difference, furniture
from ..checks.inventory import equals
from ..common import COOKING_SPIT, IN_FURNITURE, OUTDOOR_CELL
from ..evidence import check, until
from ..pace import played
from . import expectations
from .locomotion import installed_copy, other_player
from .travel import visiting

SAWMILL = 0x71DFC


class CookingSpit:
    """QASmoke's spit, with one player at it and the other watching its copy."""

    def __init__(self, ctx, cook):
        self.ctx, self.cook, self.watcher = ctx, cook, other_player(cook)
        self.copy = installed_copy(ctx, self.watcher)

    def start_cooking(self):
        """Moving a player onto the spit puts it to work there."""
        self.ctx.console_on(self.cook, f"player.moveto {COOKING_SPIT:08X}")

    def stop_cooking(self):
        self.ctx.activate_on(self.cook, COOKING_SPIT)

    def expect_both_cooking(self):
        self._expect("works at the spit", IN_FURNITURE)

    def expect_both_left(self):
        self._expect("leaves the spit", 0)

    def _expect(self, verb, state):
        ctx = self.ctx
        until(ctx, f"[{self.cook}] the player {verb}", lambda: ctx.sit_state(self.cook, 0x14),
              lambda sit: equals(sit, state, "sit state"), 5)
        until(ctx, f"[{self.watcher}] its copy {verb}",
              lambda: dict(copy=ctx.other_player(ctx.actors_on(self.watcher, live=True)),
                           sit=ctx.sit_state(self.watcher, self.copy)),
              lambda row: furniture.sits(row, self.copy, state), 5)


@contextmanager
def riverwood_sawmill(ctx):
    """The party in Riverwood, with the host's clock stopped so Hod keeps to his work."""
    with visiting(ctx, f"coc {OUTDOOR_CELL}"):
        ctx.name_handle("mill", {"host": SAWMILL, "guest": SAWMILL})
        ctx.find("Hod", "hod")
        yield Sawmill(ctx)


class Sawmill:
    def __init__(self, ctx):
        self.ctx = ctx

    def _log(self, who):
        """The mill graph's state: idle, loading, in the chute or being cut."""
        row = self.ctx.world_state(who, [SAWMILL]).get(SAWMILL) or {}
        state = (row.get("graph") or {}).get("IsLoaded")
        if state is None:
            raise Missing(f"[{who}] the sawmill's graph has no IsLoaded")
        return state

    def expect_hod_works(self):
        """He walks between his chores, so this can take minutes."""
        self.ctx.expect_actor("hod", "ai.furniture", "host", SAWMILL, 300)

    def expect_log_moves_on_both(self):
        """An idle mill agrees too: the host's log has to move first. A guest that came in as Hod loaded a log missed
        that cue, and its mill joins at the next log."""
        ctx = self.ctx
        start = until(ctx, "[host] the mill before its log moves", lambda: self._log("host"), lambda state: [], 5,
                      setup=True)
        until(ctx, f"[host] the log moves on from {start!r}", lambda: self._log("host"),
              lambda state: [f"still {start!r}"] if state == start else [], 300)
        until(ctx, "[guest] the log moves with the host's", lambda: dict(host=self._log("host"), guest=self._log("guest")),
              lambda row: ["idle"] if not row["guest"] else difference("log", row["guest"], row["host"]), 120)

    def expect_logs_stay_together(self, seconds=20):
        ctx, samples = self.ctx, []

        def watch():
            samples.append(dict(at=played(), host=self._log("host"), guest=self._log("guest")))
            return samples

        until(ctx, f"the mill runs for {seconds} s", watch,
              lambda rows: [] if rows[-1]["at"] - rows[0]["at"] >= seconds else ["still watching"], seconds + 10,
              setup=True)
        check(ctx, "the guest's log keeps up with the host's", samples, lambda rows: furniture.in_step(rows, 5))
        expectations.agreement(ctx, "mill")
