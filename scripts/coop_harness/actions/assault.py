"""An assault on Orgnar: the hold's enemy flag, a stranger who turns on the criminal and the fine that calms him."""
from contextlib import contextmanager

from .crime import setup, targets
from .expectations import GAMES
from .theft import (
    GUARD, ORGNAR, WHITERUN, PartyCrime, crime_scene, detection, guest_body, npc_copy, spawn_npc, unhurt_party, watch,
)
from ..checks import compare_each, crime as rules
from ..checks.inventory import counts, equals
from ..evidence import check, until

RIFT = 0x2816B  # a hold with no bounty and no witness here


@contextmanager
def orgnar_and_guest(ctx):
    """Orgnar sees the guest before him. The host is invisible."""
    with crime_scene(ctx) as scene, unhurt_party(ctx):
        ctx.console_on("", "player.setav invisibility 1")
        victim = spawn_npc(ctx, ORGNAR, scene.spawned)
        ctx.place_before("client", npc_copy(ctx, victim), 120, bearing=20)
        ctx.console_on("", f"{victim:X}.setangle z 0")
        guest = guest_body(ctx)
        detection(ctx, "Orgnar sees the guest", victim, guest)
        yield Assault(ctx, victim, guest, scene.spawned)


class Assault(PartyCrime):
    def __init__(self, ctx, victim, guest, spawned):
        super().__init__(ctx, victim, guest, spawned)
        self.victim, self.stranger = victim, None

    # The enemy flag of a hold the party owes nothing.

    def set_hold_enemy(self, player, enemy):
        self.ctx.crime_command(player, "set_enemy", faction=RIFT, enemy=enemy)

    def expect_hold_enemy(self, enemy):
        until(self.ctx, f"both games have the party as {'an' if enemy else 'no'} enemy of the hold", self._records,
              lambda rows: self._flag(rows, enemy), 10)

    def expect_still_hold_enemy(self):
        watch(self.ctx, "the guest's pardon changes nothing on the host",
              lambda: {"host": self.ctx.crime_command("", "read")},
              lambda rows: self._flag(rows, True), 1)
        self.expect_hold_enemy(True)

    def _records(self):
        return {who: self.ctx.crime_command(game, "read") for who, game in GAMES}

    @staticmethod
    def _flag(rows, enemy):
        return compare_each(rows, lambda who: [f"{who} {p}" for p in rules.flag_alone(rows[who], RIFT, enemy)])

    # The assault and what a stranger makes of it.

    def guest_assaults_orgnar(self):
        """Skyrim's own assault alarm on the host (37424), with the guest's copy as the attacker."""
        self.ctx.crime_command("", "assault", actor=self.guest, target=self.victim)

    def expect_party_criminal(self):
        """Besides the bounty, both games make the party the hold's enemy, and either player's own record shows it.
        Returns the fine."""
        fine = self.expect_party_charged()
        until(self.ctx, "both games have the party as the hold's enemy", self._records,
              lambda rows: rules.both(rows, lambda row: rules.flagged(row, WHITERUN)), 10)
        check(self.ctx, "the guest owes the party's bounty on both games",
              {"host": self._owes("", self.guest), "guest": self._owes("client", 0x14)},
              lambda row: counts(row, {"host": fine, "guest": fine}))
        return fine

    def _owes(self, game, actor):
        return self.ctx.crime_command(game, "actor_state", actor=actor, faction=WHITERUN).get("bounty")

    def stranger_arrives(self):
        """Another townsman, who heard no alarm. Only the party's record can turn him."""
        ctx = self.ctx
        self.stranger = spawn_npc(ctx, ORGNAR, self.spawned, at=self.victim)
        for setting in ("setav aggression 1", "setav confidence 4", "setangle z 0"):
            ctx.console_on("", f"{self.stranger:X}.{setting}")
        detection(ctx, "the stranger does not see the host", self.stranger, 0x14, seen=False)
        detection(ctx, "the stranger sees the guest", self.stranger, self.guest)
        with setup("the stranger's hold"):
            check(ctx, "the stranger belongs to the hold", self._reaction(),
                  lambda row: equals(row.get("crime_faction"), WHITERUN, "crime faction"), setup=True)

    def _reaction(self):
        return self.ctx.crime_command("", "reaction", actor=self.stranger, target=self.guest)

    def expect_stranger_attacks_guest(self):
        self._expect_hostile(True)
        until(self.ctx, "the stranger fights the guest", lambda: targets(self.ctx, self.stranger),
              lambda row: rules.target(row, self.guest), 15)
        check(self.ctx, "the bounty is the party's, not any copy's", self._owes("", self.stranger),
              lambda value: equals(value, 0, "stranger's bounty"))

    def meets_guard(self):
        """The host meets the guard on the stage. The guest stays in combat with the stranger."""
        self.ctx.put_player("", self.ctx.stage_spot())
        guard = spawn_npc(self.ctx, GUARD, self.spawned)
        copy = npc_copy(self.ctx, guard)
        self.ctx.place_before("", guard, 120, bearing=20)
        return guard, copy

    def expect_stranger_calms_down(self):
        until(self.ctx, "the stranger stops fighting", lambda: targets(self.ctx, self.stranger, copy=self.guest),
              lambda row: rules.target(row, 0), 10)
        self._expect_hostile(False)
        check(self.ctx, "the guest owes nothing on the host", self._owes("", self.guest),
              lambda value: equals(value, 0, "guest's bounty"))

    def _expect_hostile(self, hostile):
        until(self.ctx, f"the stranger is {'hostile' if hostile else 'no longer hostile'} to the guest", self._reaction,
              lambda row: equals(row.get("hostile"), hostile, "hostile"), 10)
