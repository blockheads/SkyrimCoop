"""What the long journeys share: each player's own items, the character the host keeps and the clean-up."""
from .inventory import bags, open_menus
from .magic import reading, status
from ..checks import Missing, inventory, travel
from ..checks.inventory import equals, menu_state
from ..common import GOLD, SWEETROLL
from ..errors import Inconclusive, cleanup
from ..evidence import check, until

PLAYER = 0x14
NAMES = {SWEETROLL: "sweet rolls", GOLD: "gold"}


class Bags:
    """What each player carries on its own game, and the host's record of the guest."""

    def __init__(self, ctx, *items):
        self.ctx = ctx
        self.before = {item: until(ctx, f"the host's record of the guest's {NAMES[item]} is settled",
                                   lambda item=item: bags(ctx, item), inventory.balances, 10, setup=True) for item in items}

    def expect_gained(self, item, *, host, guest):
        before = self.before[item]
        expected = dict(host=before["host"] + host, guest=before["guest"] + guest, record=before["guest"] + guest)
        until(self.ctx, f"{NAMES[item]} gained: host {host}, guest {guest}", lambda: bags(self.ctx, item),
              lambda row: inventory.counts(row, expected), 10)


def actor_copy(ctx, game, form):
    actors = status(ctx, game).get("actors")
    if not isinstance(actors, dict):
        raise Inconclusive(f"[{game}] actor list unavailable")
    if str(form) not in actors:
        raise ctx.failure(f"[{game}] copy {form:X} disappeared")
    return actors[str(form)]


def faded_in(ctx, copy, name):
    until(ctx, f"[guest] {name}'s copy has faded in",
          lambda: (ctx.actor_state("guest", copy).get("mod") or {}).get("fade_state"),
          lambda state: equals(state, 0, "fade state"), 10)


def expect_kept(ctx, key, **facts):
    """The character the host would hand back to the guest, read from the party's records."""
    def record():
        rows = reading(ctx, "host", "records").get("records")
        if not isinstance(rows, list) or any(not isinstance(row, dict) or not row.get("key") for row in rows):
            raise Missing("unreadable host records")
        return next((row for row in rows if row["key"] == key), {})

    until(ctx, f"the host keeps {facts} for {key}", record, lambda row: travel.kept(row, key, **facts), 15)


def expect_host_menu_closed(ctx, menu):
    check(ctx, f"the guest's {menu} stays off the host's screen", open_menus(ctx, "host"),
          lambda names: menu_state(names, menu, False))


# Clean-up

def close_menu(ctx, menu):
    for game in ("host", "guest"):
        with cleanup(ctx):
            if menu in ctx.menus(game):
                ctx.menu(game, menu, show=False)


def carried(ctx):
    return {game: ctx.container_items(game, PLAYER) for game in ("guest", "host")}


def restore_carried(ctx, bags):
    for game, before in bags.items():
        with cleanup(ctx):
            restore_items(ctx, game, PLAYER, "player", before)


def restore_items(ctx, game, holder, ref, before):
    current = ctx.container_items(game, holder)
    for item in set(current) | set(before):
        if difference := before.get(item, 0) - current.get(item, 0):
            ctx.console_on(game, f"{ref}.{'additem' if difference > 0 else 'removeitem'} {item:X} {abs(difference)}")
