"""Deaths around the party's saves: a wipe, a load in the middle of a death and a door."""
from contextlib import ExitStack, contextmanager
from time import monotonic

from . import native_save, reloads
from .party_save import PartySaves
from ..checks import Missing, death
from ..checks.combat import elapsed, expected
from ..common import FIREBOLT, INN_DOOR_INSIDE
from ..evidence import check, until

BLESSING = 0xFB99A


@contextmanager
def inn_party(ctx):
    """Two fresh solo games in the inn with empty save folders. Only this run's saves are removed."""
    with ExitStack() as files:
        yield InnParty(ctx, files)


class InnParty(PartySaves):
    """The party's saves, and who is alive when each one loads."""

    def guest_readies_firebolt_and_blessing(self):
        # The inn guest learned the spell on arrival. Compare actual hands, not selected spells.
        self.ctx.console_on("guest", f"player.equipspell {FIREBOLT:X} right")
        self.ctx.console_on("guest", f"player.cast {BLESSING:X} player left")
        ready = observe(self.ctx, "The guest has a readied right hand and the timed blessing",
                        lambda rows: death.prepared(rows, FIREBOLT, BLESSING), setup=True)["guest"]
        self.equipment = ready["hands"], sorted(ready["abilities"])

    def guest_dies(self):
        self.ctx.console_on("guest", "player.kill")

    def host_dies(self):
        self.ctx.console_on("host", "player.kill")

    def expect_guest_counting(self, seconds=15):
        observe(self.ctx, "The guest lies dead and its countdown runs", death.counting, seconds)

    def expect_guest_recorded_dead(self):
        native_save.expect_counts(self.ctx, {"guest": {"alive": False}}, archive=True)

    def expect_wipe_waits_for_the_host(self):
        observe(self.ctx, "Both players see the wipe", death.wiped)
        hold_wipe(self.ctx, self.world)
        self.expect_files()

    def expect_both_alive(self):
        observe(self.ctx, "Both players stand alive", death.standing)

    def expect_normal_speed(self):
        reloads.expect_normal_speed(self.ctx, "wipe's load")

    def expect_loaded(self):
        """The host's load has both players in a new world, alive or not."""
        native_save.wait_world(self.ctx, self.world)

    def host_takes_door(self):
        before = observe(self.ctx, "Both players are in the inn", death.together)
        self.inn = before["host"]["cell"]
        self.ctx.player_command("host", {"cmd": "activate", "object": INN_DOOR_INSIDE})

    def expect_dead_guest_follows(self):
        observe(self.ctx, "The dead guest follows the host outside", lambda rows: death.outside(rows, self.inn), 45)

    def expect_guest_back_outside(self):
        observe(self.ctx, "The guest stands with the host and leaves the death camera",
                lambda rows: death.outside(rows, self.inn, revived=True), 30)

    def expect_only_blessing_lost(self):
        observe(self.ctx, "Hands and active abilities return without the timed blessing",
                lambda rows: death.restored(rows, *self.equipment, BLESSING))

    def keeps_door_autosave(self):
        """Skyrim may save at the door. The file is this run's either way."""
        if auto := next(self.host_folder.glob("Autosave*.ess"), None):
            self._keep(auto, "Autosave", self.owned)


def read_deaths(ctx):
    return {who: ctx.game(who).rpc({"cmd": "death_status"}) for who in native_save.PLAYERS}


def observe(ctx, label, problems, timeout=15, *, setup=False):
    def compare(rows):
        for who, row in rows.items():
            if not isinstance(row, dict) or row.get("ok") is not True:
                raise Missing(f"[{who}] no death_status")
        return problems(rows)

    return until(ctx, label, lambda: read_deaths(ctx), compare, timeout, setup=setup)


def hold_wipe(ctx, world):
    start = monotonic()

    def read():
        rows = read_deaths(ctx)
        # A revival is final even if another wipe is visible at the deadline.
        if differences := death.wiped(rows):
            check(ctx, "The wipe ended before the host chose a save", rows, lambda _: differences)
        return dict(rows=rows, elapsed=monotonic() - start)

    until(ctx, "No automatic reload while the party waits", read, lambda row: elapsed(row["elapsed"], 12), 20)
    check(ctx, "The world stays put until the host chooses a save", native_save.wait_world(ctx),
          lambda now: expected(now, world, "world"))
