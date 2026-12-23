"""One wait or sleep for the whole party and what the sleepers gain from it."""
from contextlib import contextmanager

from .story import script_frames
from .world import BED, calendars, dismiss_rest, finish_rest
from ..checks import PLAYERS, world
from ..checks.story import expected
from ..common import HOME_CELL, INN, INSTANCE
from ..errors import Inconclusive, cleanup
from ..evidence import check, until

SLEEP_QUEST, SCRIPT = 0xFC1A2, "PlayerSleepQuestScript"
OWN_BED = 7  # the player's base form


def bed_owner(ctx, game):
    return ctx.player_command(game, {"cmd": "form", "form": BED}).get("owner")


def original_owner(ctx):
    owner = bed_owner(ctx, "")
    if type(owner) is not int or owner < 0:
        raise Inconclusive(f"cannot restore unreadable bed owner {owner!r}")
    return owner


def set_owner(ctx, owner, *, setup=False):
    ctx.console_on("", f"{BED:08X}.setownership {owner:08X}")
    until(ctx, f"both games show bed owner {owner:X}",
          lambda: {who: bed_owner(ctx, game) for who, game in INSTANCE.items()},
          lambda row: world.both(row, owner), 5, setup=setup)


@contextmanager
def party_rest(ctx):
    """Both rest menus close at the end, even in the middle of a countdown."""
    try:
        yield PartyRest(ctx)
    finally:
        dismiss_rest(ctx)
        with cleanup(ctx):
            finish_rest(ctx, "both rest menus close", 10)


@contextmanager
def riverwood_inn(ctx):
    """The party stands in the inn beside a bed that any player may use."""
    owner = None
    try:
        ctx.both_go(INN)
        owner = original_owner(ctx)
        set_owner(ctx, OWN_BED, setup=True)
        with party_rest(ctx) as rest:
            yield rest
    finally:
        with cleanup(ctx):
            if owner is not None:
                set_owner(ctx, owner)
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


class PartyRest:
    def __init__(self, ctx):
        self.ctx = ctx

    def health(self, player):
        return (self.ctx.player_snapshot(player).get("values") or {}).get("health")

    def hurt(self, player):
        ctx = self.ctx
        self.full_health = check(ctx, f"[{player}] can take damage", self.health(player), world.rest_health, setup=True)
        ctx.console_on(player, "player.damageav health 25")
        until(ctx, f"[{player}] is hurt before resting", lambda: self.health(player),
              lambda value: world.rest_health(value, self.full_health), 5, setup=True)

    def set_evening(self):
        """The host's clock goes to 22:30, so a four-hour rest crosses midnight."""
        ctx = self.ctx
        ctx.console_on("host", "set gamehour to 22.5")
        until(ctx, "the guest is at the host's 22:30", lambda: ctx.calendar("guest"), world.evening, 10)
        self.day = check(ctx, "the host's day before the rest", ctx.calendar("host").get("raw_days"),
                         world.starting_day, setup=True)

    def begin_wait(self, player, *, hours):
        """One player picks the hours. Both games must then show the same question and count down."""
        self.ctx.begin_shared_wait(player, hours)

    def begin_sleep(self, player, *, hours):
        self.ctx.begin_shared_wait(player, hours, sleeping=True)

    def expect_over(self, seconds=20):
        finish_rest(self.ctx, "both games finish the rest", seconds)

    def expect_next_morning(self):
        check(self.ctx, "the rest reaches 02:30 the next day once", self.ctx.calendar("host"),
              lambda clock: world.next_morning(clock, self.day))
        until(self.ctx, "both calendars agree after the rest", lambda: calendars(self.ctx),
              lambda rows: world.same_morning(rows, self.day), 5)

    def expect_healed(self, player):
        until(self.ctx, f"[{player}] the rest restores its health", lambda: self.health(player),
              lambda value: world.rest_health(value, self.full_health, restored=True), 5)


@contextmanager
def rested_bonuses(ctx):
    """Skyrim's sleep script can reward both players and neither has a bonus yet. Their own return at the end."""
    bonuses = RestedBonuses(ctx)
    before = bonuses.read()
    try:
        bonuses.clear()
        yield bonuses
    finally:
        with cleanup(ctx):
            bonuses.restore(before)


class RestedBonuses:
    """The abilities that the host's PlayerSleepQuest gives a sleeper, read on each player's own game."""

    def __init__(self, ctx):
        self.ctx = ctx
        check(ctx, "PlayerSleepQuest runs", ctx.quest_running("host", SLEEP_QUEST),
              lambda running: expected(running, True, "quest running"), setup=True)
        housekeeping = self.property("CHScript")
        if not housekeeping:
            raise Inconclusive("PlayerSleepQuest has no Companions housekeeping script")
        beast = ctx.script_var("host", housekeeping, "CompanionsHousekeepingScript", "PlayerHasBeastBlood")
        row = dict(beast=beast, lover=self.property("pDoomLoverAbility"),
                   bonuses=[self.property(name) for name in ("Rested", "WellRested", "MarriageSleepAbility")],
                   spells={who: self.spells(who) for who in PLAYERS})
        check(ctx, "both players qualify for a rested bonus", row, world.sleep_fixture, setup=True)
        self.forms = {f"0:{spell:X}": spell for spell in row["bonuses"]}

    def property(self, name):
        return self.ctx.script_var("host", SLEEP_QUEST, SCRIPT, name)

    def spells(self, who):
        spells = self.ctx.player_record(who).get("spells")
        if not isinstance(spells, list):
            raise Inconclusive(f"[{who}] missing spell list")
        return spells

    def read(self):
        return {who: sorted(self.forms.keys() & set(self.spells(who))) for who in PLAYERS}

    def clear(self):
        self.set({who: [] for who in PLAYERS}, setup=True)

    def restore(self, before):
        self.set(before)

    def set(self, wanted, *, setup=False):
        current = self.read()
        for who in PLAYERS:
            for key, spell in self.forms.items():
                if (key in current[who]) != (key in wanted[who]):
                    action = "addspell" if key in wanted[who] else "removespell"
                    self.ctx.console_on(who, f"player.{action} {spell:08X}")
        until(self.ctx, "both players have the rested bonuses set for them", self.read,
              lambda rows: world.bonuses(rows, wanted), 5, setup=setup)

    def expect_none(self):
        """A sleep script still running could grant one later."""
        def no_bonuses(rows):
            return world.bonuses(rows, {who: [] for who in PLAYERS})

        check(self.ctx, "neither player is rested", self.read(), no_bonuses)
        self.expect_script_finished()
        check(self.ctx, "neither player is rested after the event", self.read(), no_bonuses)

    def expect_both_rested(self):
        until(self.ctx, "both players are rested", self.read, world.rested, 10)
        self.expect_script_finished()
        check(self.ctx, "both bonuses survive the sleep event", self.read(), world.rested)

    def expect_script_finished(self):
        until(self.ctx, "the host's sleep script finishes", lambda: script_frames(self.ctx, SCRIPT + "."),
              lambda frames: expected(frames, [], "sleep event frames"), 5)
