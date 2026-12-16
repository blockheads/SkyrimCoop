"""The small QASmoke chest, opened and emptied by either player through its real menu."""
from contextlib import ExitStack, contextmanager

from . import native_save, solo_save
from .inventory import chest_list, count_now, open_menus, remove_surplus, wait_menu
from ..checks import chest as rules, menus as lists
from ..checks.inventory import equals, menu_state, ready
from ..checks.pickup import PLAYERS
from ..common import DOOR_CLOSED, SMALL_CHEST, SWEETROLL, TAB_KEY
from ..errors import cleanup
from ..evidence import check, sample, until
from .menus import assert_live, damage_stamina, item_list
from .physics import place_before
from .pickup import connect

MENU = "ContainerMenu"
# What these scenarios stock, by the name the menu lists.
ITEMS = {SWEETROLL: "Sweet Roll"}


@contextmanager
def shared_chest(ctx):
    """Both players beside a chest without any of ITEMS. Leftover stock is removed."""
    connect(ctx)
    for who in PLAYERS:
        until(ctx, f"[{who}] ready for the chest", lambda: ctx.takes_input(who), ready, 10, setup=True)
    place_before(ctx, "host", SMALL_CHEST, 130, bearing=90)
    place_before(ctx, "guest", SMALL_CHEST, 130, bearing=270)
    chest = Chest(ctx)
    for item, name in ITEMS.items():
        until(ctx, f"no {name} in either chest", lambda: chest.read(item),
              lambda rows: rules.held(rows, 0), 10, setup=True)
    try:
        yield chest
    finally:
        for item in ITEMS:
            with cleanup(ctx):
                remove_surplus(ctx, "host", item, holder=SMALL_CHEST)


@contextmanager
def host_save(ctx):
    """Let the guest observe the write before retiring the host's temporary files."""
    path = solo_save.console_slot(ctx, "host")
    ctx.console_on("host", f"save {path.stem}")
    with ExitStack() as files:
        try:
            yield path
        except Exception:
            # The menu can fail while Skyrim is still writing. Wait for our files before cleanup.
            with cleanup(ctx):
                native_save.own_pair(ctx, files, path)
            raise
        native_save.own_written_pair(ctx, files, path)


class Chest:
    def __init__(self, ctx):
        self.ctx = ctx
        self.readers = set()

    def read(self, item, players=PLAYERS):
        request = {"cmd": "holder_status", "object": SMALL_CHEST, "item": item}
        return {who: self.ctx.game(who).rpc(request) or {} for who in players}

    def add(self, item, count):
        """The host adds to the chest, open or closed."""
        self.ctx.console_on("host", f"{SMALL_CHEST:X}.additem {item:X} {count}")

    @contextmanager
    def open(self, who):
        """The player activates the chest. Tab closes a menu that Take All has not."""
        ctx = self.ctx
        # ContainerMenu lists both inventories. Count the player's stacks before the menu borrows them.
        carried = {item for item in ITEMS if count_now(ctx, who, 0x14, item)}
        self.readers.add(who)
        try:
            ctx.activate_on(who, SMALL_CHEST)
            wait_menu(ctx, who, MENU, True, 10)
            chest_list(ctx, who, 8)
            yield ChestMenu(ctx, who, carried)
        finally:
            self.readers.remove(who)
            with cleanup(ctx):
                if MENU in ctx.menus(who):
                    ctx.tap_key(who, TAB_KEY)
        until(ctx, f"[{who}] closed the chest", lambda: ctx.takes_input(who), ready, 5)
        # Both games animate the lid. Either can ignore a new activation while it is closing.
        if not self.readers:
            for game in PLAYERS:
                until(ctx, f"[{game}] chest lid closed",
                      lambda: ctx.world_state(game, [SMALL_CHEST]).get(SMALL_CHEST, {}).get("open_state"),
                      lambda state: equals(state, DOOR_CLOSED, "lid"), 5)

    def snapshot_inventories(self):
        return Inventories(self)

    def expect_count(self, item, count):
        """The host's chest and each open one. A guest's closed chest refreshes when it next opens."""
        players = [who for who in PLAYERS if who == "host" or who in self.readers]
        until(self.ctx, f"the chest holds {count} {ITEMS[item]}", lambda: self.read(item, players),
              lambda rows: rules.held(rows, count), 10)

    def expect_closed(self, who):
        check(self.ctx, f"[{who}] no shared container menu", open_menus(self.ctx, who),
              lambda names: menu_state(names, MENU, False))


class Inventories:
    """Each player's bag on its own game. Take it with the menus closed, they borrow the bag's lists."""

    def __init__(self, chest):
        self.chest = chest
        self.before = {item: self._settled(item) for item in ITEMS}

    def _settled(self, item):
        rows = until(self.chest.ctx, f"both bags settle their {ITEMS[item]} count", lambda: self.chest.read(item),
                     rules.settled, 10, setup=True)
        return {who: row["carried"] for who, row in rows.items()}

    def expect_change(self, item, *, host, guest):
        before = self.before[item]
        after = dict(host=before["host"] + host, guest=before["guest"] + guest)
        until(self.chest.ctx, f"{ITEMS[item]} gained: host {host}, guest {guest}", lambda: self.chest.read(item),
              lambda rows: rules.carried(rows, after), 10)


class ChestMenu:
    def __init__(self, ctx, who, carried):
        self.ctx = ctx
        self.who = who
        self.carried = carried

    def take_all(self):
        self.ctx.take_from_open_container(self.who)

    def spend_stamina(self):
        damage_stamina(self.ctx, self.who)

    def expect_listed(self, item):
        self._expect_entry(item, True)

    def expect_not_listed(self, item):
        self._expect_entry(item, False)

    def _expect_entry(self, item, present):
        verb = "lists" if present else "no longer lists"
        stacks = int(item in self.carried) + int(present)
        until(self.ctx, f"[{self.who}] the open chest {verb} {ITEMS[item]}",
              lambda: item_list(self.ctx, self.who, MENU), lambda row: lists.listed_stacks(row, ITEMS[item], stacks), 8)

    def expect_open_until_saved(self, save):
        """The save and co-save are written, and the menu never closes meanwhile."""
        written = self.ctx.saves_written(save)

        def saving():
            names = open_menus(self.ctx, self.who)
            if problems := menu_state(names, MENU, True):
                sample(self.ctx, f"[{self.who}] menu during the save", names, problems)
                raise self.ctx.failure(f"[{self.who}] {MENU} closed during the host's save")
            return dict(menus=names, written=written())

        until(self.ctx, "the save and co-save are written", saving,
              lambda row: equals(row["written"], True, "written"), 20)

    def expect_game_runs(self):
        """Stamina recovers and the host's clock advances behind the open menu."""
        assert_live(self.ctx, self.who, MENU)
