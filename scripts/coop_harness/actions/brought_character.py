"""A character from the guest's own game enters the host's world for the first time."""
from contextlib import contextmanager

from . import arrival, population, visit_exit
from .visits import kept_character
from ..checks import join, visits
from ..checks.session import field
from ..common import ARMSMAN, FIREBOLT_SPELL, INN, IRON_SWORD
from ..evidence import check, until

SWORD = f"0:{IRON_SWORD:X}"


@contextmanager
def guests_own_character(ctx):
    """Two fresh solo games. The guest's character differs from the host's in race, level, talents and gold."""
    population.fresh(ctx, INN)
    for who in ("host", "guest"):
        visit_exit.finishes_startup(ctx, who)
    yield BroughtCharacter(ctx)


class BroughtCharacter:
    def __init__(self, ctx):
        self.ctx = ctx
        sheets = arrival.characters(ctx)
        guest = arrival.prepare_guest(ctx, sheets["host"], sheets["guest"])
        ctx.console_on("guest", f"player.additem {IRON_SWORD:X} 1")
        self.record = until(ctx, "[guest] carries a sword of its own", lambda: ctx.player_record("guest"),
                            lambda row: [] if field(row, "items", dict).get(SWORD) else ["no iron sword"],
                            10, setup=True)
        self.sheets = dict(host=sheets["host"], guest=guest)

    def host_starts_session(self):
        self.ctx.start_session("", _game=self.ctx.host)
        self.kept_before = sorted(self.ctx.kept_records(""))

    def guest_joins(self):
        self.ctx.joins_picking("from its own game", "bring", name=self.record["name"])

    def expect_both_characters_unchanged(self):
        """Returns both sheets. --quit-to-desktop compares the survivor with them."""
        return check(self.ctx, "both characters after transfer",
                     dict(before=self.sheets, after=arrival.characters(self.ctx)), visits.arrival_problems)["after"]

    def expect_own_id_and_sword(self):
        self.entered = check(self.ctx, "[guest] plays the character it brought", self.ctx.player_record("guest"),
                             lambda row: join.brought_problems(dict(before=self.record, after=row, item=SWORD,
                                                                    existing=self.kept_before)))

    def expect_host_keeps_it(self):
        expected = dict(name=self.record["name"], level=self.sheets["guest"]["level"])
        until(self.ctx, "[host] keeps the new character", lambda: kept_character(self.ctx, self.entered["key"]),
              lambda row: join.kept_problems(row, expected, perk=ARMSMAN, spell=FIREBOLT_SPELL), 15)

    def expect_both_players_animate(self):
        arrival.healthy(self.ctx)
