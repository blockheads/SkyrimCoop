"""Lucan's pockets, with two sweet rolls for the guest to lift."""
from contextlib import contextmanager

from .expectations import GAMES
from .inventory import count_now, guest_record, remove_surplus
from .theft import PartyCrime, original_crime, restore
from ..checks import crime as rules
from ..checks.inventory import counts
from ..common import SWEETROLL
from ..errors import cleanup
from ..evidence import until

LUCAN = 0x13487
ROLLS = 2


@contextmanager
def lucans_pockets(ctx):
    """Lucan stands still with two more sweet rolls, and the party has a clean record."""
    record = original_crime(ctx)
    guest, lucan = count_now(ctx, "client", 0x14, SWEETROLL), ctx.container_items("", LUCAN).get(SWEETROLL, 0)
    try:
        restore(ctx, {})
        ctx.stage({"npcs": [{"name": "lucan", "ref": LUCAN, "frozen": True}]})
        ctx.console_on("", f"{LUCAN:X}.additem {SWEETROLL:X} {ROLLS}")
        pockets = Pockets(ctx)
        # The host's Lucan: a guest's copy is filled from it when its menu opens (HostHolders, a viewer only).
        until(ctx, "Lucan carries the sweet rolls on the host", lambda: dict(host=pockets.victim()["host"].get(SWEETROLL, 0)),
              lambda row: counts(row, dict(host=lucan + ROLLS)), 10, setup=True)
        yield pockets
    finally:
        with cleanup(ctx):
            remove_surplus(ctx, "client", SWEETROLL, guest)
        with cleanup(ctx):
            if (extra := ctx.container_items("", LUCAN).get(SWEETROLL, 0) - lucan) > 0:
                ctx.console_on("", f"{LUCAN:X}.removeitem {SWEETROLL:X} {extra}")
        with cleanup(ctx):
            ctx.crime_command("", "reset_alarm", actor=LUCAN)
        with cleanup(ctx):
            restore(ctx, *record)
        with cleanup(ctx):
            ctx.unstage()


class Pockets(PartyCrime):
    def __init__(self, ctx):
        super().__init__(ctx, LUCAN, ctx.resolve("guest_player", "host"))

    def victim(self):
        return {who: self.ctx.container_items(game, self.ctx.resolve("lucan", who)) for who, game in GAMES}

    def snapshot(self):
        """Lucan's pockets in both games, the guest's own bag and the host's record of it."""
        return {**self.victim(), "guest bag": count_now(self.ctx, "client", 0x14, SWEETROLL),
                "guest record": guest_record(self.ctx, SWEETROLL)}

    def guest_picks(self, *, caught):
        """The guest sneaks up and takes a sweet roll through the menu. Skyrim's odds are pinned for the try."""
        self.ctx.pickpocket("client", "lucan", "Sweet Roll", caught)

    def expect_taken(self, before, count):
        until(self.ctx, f"Lucan lost {count} sweet rolls to the guest in both games", self.snapshot,
              lambda after: rules.pickpocketed(before, after, SWEETROLL, count), 5)

    def expect_guest_inventory_matches(self):
        def inventory():
            guest = self.ctx.player_record("guest")
            kept = self.ctx.kept_records("host").get(guest.get("key"), {})
            return dict(bag=guest.get("items"), record=kept.get("items"))

        until(self.ctx, "the host knows the guest's inventory after the take", inventory, rules.guest_inventory, 5)
