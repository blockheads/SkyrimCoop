"""What a character wears and draws on its own game, and what its copy shows on the other."""
from contextlib import contextmanager

from .inventory import open_menus, wait_menu
from .keyboard import press_r
from ..checks import Missing, chest, equipment as rules, inventory, join
from ..checks.inventory import equals, ready
from ..common import (
    ACTIVATE_KEY, IRON_SWORD, ITEM_LISTS, LYDIA, MENU_RIGHT_KEY, TAB_KEY, WEAPON_DRAWN, WEAPON_SHEATHED,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until

PLAYER = 0x14
IRON_ARMOR = 0x00012E49
IRON_HELMET = 0x00012E4D
HIDE_ARMOR = 0x00013911
# What the inventory menu lists.
NAMES = {HIDE_ARMOR: "Hide Armor"}


def player_character(ctx, who):
    """A player with lowered hands."""
    ctx.sheathe(who)
    return Character(ctx, who, PLAYER, lambda copies: next(
        (int(form) for form, row in copies.items() if row.get("other_player")), None))


@contextmanager
def lydia_on_stage(ctx):
    """The host's Lydia, restrained where both players see her. She leaves at the end."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    try:
        yield Character(ctx, "host", npc, lambda copies: copy if str(copy) in copies else None)
    finally:
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


@contextmanager
def guest_in_iron_armor(ctx):
    """The guest starts in iron armor. Only take back pieces given during this round."""
    guest = player_character(ctx, "guest")
    try:
        guest.put_on(IRON_ARMOR)
        until(ctx, "[guest] wears iron armor", guest.worn_by_owner,
              lambda row: inventory.worn(row, IRON_ARMOR), 5, setup=True)
        yield guest
    finally:
        for armor in reversed(guest.given):
            with cleanup(ctx):
                ctx.console_on("guest", f"player.removeitem {armor:X} 1")


class Character:
    def __init__(self, ctx, owner, form, find_copy):
        self.ctx, self.owner, self.form, self.find_copy = ctx, owner, form, find_copy
        self.viewer = "guest" if owner == "host" else "host"
        self.name = f"{owner}'s {'player' if form == PLAYER else format(form, 'X')}"
        self.ref = "player" if form == PLAYER else f"{form:08X}"
        self.copy = None
        self.given = []

    def give(self, item):
        self.ctx.console_on(self.owner, f"{self.ref}.additem {item:08X} 1")
        self.given.append(item)

    def equip(self, item):
        """Put on an item it did not wear."""
        check(self.ctx, f"{self.name} does not wear {item:X} yet", self.worn_by_owner(),
              lambda row: inventory.equipped(row, item, False), setup=True)
        if self.form == PLAYER and item == IRON_SWORD:
            self.ctx.give_sword(self.owner)  # also waits for the sword in the player's hands
        else:
            self.put_on(item)
        if item == IRON_SWORD:
            self._expect_sword(True)

    def put_on(self, item):
        self.give(item)
        self.ctx.console_on(self.owner, f"{self.ref}.equipitem {item:08X}")

    def take_off(self, item):
        self.ctx.console_on(self.owner, f"{self.ref}.unequipitem {item:08X}")
        if item == IRON_SWORD:
            self._expect_sword(False)

    def _expect_sword(self, worn):
        until(self.ctx, f"{self.name} sword equipped = {worn}", self.worn_by_owner,
              lambda row: inventory.equipped(row, IRON_SWORD, worn), 5)

    def draw(self):
        self.ctx.draw(self.owner)

    def sheathe(self):
        self.ctx.sheathe(self.owner)

    def press_r(self):
        press_r(self.ctx, self.owner)

    def equip_from_inventory(self, item, *, instead_of):
        """The player opens the inventory with Tab, picks the piece under Apparel and closes it again."""
        with inventory_menu(self.ctx, self.owner) as menu:
            menu.open_apparel()
            menu.activate(NAMES[item])
            until(self.ctx, f"[{self.owner}] wears {NAMES[item]}", self.worn_by_owner,
                  lambda row: inventory.worn(row, item, instead_of), 5)

    def leave_and_join_again(self):
        """Back to the main menu, then into the host's world with the same character."""
        ctx = self.ctx
        key = ctx.player_record("guest").get("key")
        if not join.valid_key(key):
            raise Inconclusive("missing guest character key before leaving in iron armor")
        ctx.player_command("guest", {"cmd": "leave_session"})
        until(ctx, "[guest] leaving returns to the main menu",
              lambda: ctx.game_state("guest").get("main_menu"), ready, 30)
        until(ctx, "[host] removes the leaving guest", lambda: ctx.game_state("host").get("players"),
              lambda players: equals(players, [], "remaining players"), 15)
        ctx.joins_picking("joins again", "kept", key=key)
        self.copy = None

    def expect_worn(self, item, *, instead_of=None):
        seconds = 15 if item == IRON_SWORD else 10
        self._expect(f"wears {item:X}", lambda row: rules.outfit(row, worn=item, removed=instead_of), seconds)

    def expect_taken_off(self, item):
        self._expect(f"took off {item:X}", lambda row: rules.outfit(row, removed=item), 15)

    def expect_drawn(self):
        self._expect_hands("has drawn", WEAPON_DRAWN)

    def expect_sheathed(self):
        self._expect_hands("has sheathed", WEAPON_SHEATHED)

    def _expect_hands(self, what, state):
        if self.owner == "host":
            until(self.ctx, f"[host] R key, {what}", lambda: self.ctx.weapon_state("host"),
                  lambda value: equals(value, state, "weapon_state"), 3)
        self._expect(what, lambda row: rules.hands(row, state, state == WEAPON_DRAWN), 5)

    def expect_stays_worn(self, item, *, instead_of):
        """No relapse in any reading across the owner's next periodic worn snapshot."""
        start = self.frame
        if type(start) is not int:
            raise Inconclusive("no frame for the guest's new armor")
        gaps = []

        def watch():
            try:
                row = self.read()
                problems = rules.outfit(row, worn=item, removed=instead_of)
            except (Inconclusive, Missing) as error:
                gaps.append(str(error))
                raise
            if problems:
                sample(self.ctx, f"{self.name} lost {item:X}", row, problems)
                raise self.ctx.failure(f"{self.name}: " + " | ".join(problems))
            if type(row["frame"]) is not int:
                gaps.append("unreadable frame")
            return row

        until(self.ctx, f"[{self.viewer}] {self.name} keeps {item:X}", watch,
              lambda row: inventory.through_snapshot(row, start), 15)
        if gaps:
            raise Inconclusive(f"lost a reading during the armor watch: {gaps[0]}")

    def _expect(self, what, problems, seconds):
        self.ctx.show(self.viewer, self.find_copy)
        row = until(self.ctx, f"[both] {self.name} {what}", self.read,
                    lambda row: rules.shown(row) or problems(row), seconds)
        self.copy, self.frame = row["form"], row["frame"]
        self.ctx.hold()

    def worn_by_owner(self):
        return self._on_owner().get("equipment")

    def _on_owner(self):
        world = self._status(self.owner).get("world")
        return (world or {}).get(str(self.form)) or {}

    def _status(self, game):
        return self.ctx.game(game).read_status(live=True) or {}

    def read(self):
        """The owner's own reading beside its copy's. A copy seen before fails at once if it is gone or replaced."""
        owner, status = self._on_owner(), self._status(self.viewer)
        copies = status.get("actors")
        if not isinstance(copies, dict) or not isinstance(status.get("player"), dict):
            raise Inconclusive(f"[{self.viewer}] no loaded player and copy list")
        form = self.find_copy(copies)
        shown = copies[str(form)] if form else {}
        row = dict(form=form, has_3d=shown.get("has_3d"), owner=owner.get("equipment"), copy=shown.get("equipped"),
                   weapon_state=(owner.get("state") or {}).get("weapon_state"), drawn=shown.get("weapon_drawn"),
                   frame=(status.get("frames") or {}).get("frames"))
        if self.copy is not None:
            check(self.ctx, f"[{self.viewer}] {self.name} kept its copy", row,
                  lambda reading: rules.same_copy(reading, self.copy))
        return row


@contextmanager
def inventory_menu(ctx, who):
    """The player's inventory through the character menu. Both close at the end."""
    menu = InventoryMenu(ctx, who)
    try:
        menu.open()
        yield menu
    finally:
        with cleanup(ctx):
            menu.close()


class InventoryMenu:
    def __init__(self, ctx, who):
        self.ctx, self.who = ctx, who

    def open(self):
        ctx = self.ctx
        until(ctx, f"[{self.who}] takes input", lambda: ctx.takes_input(self.who), ready, 10, setup=True)
        ctx.tap_key(self.who, TAB_KEY)
        wait_menu(ctx, self.who, "TweenMenu", True, 5)
        ctx.tap_key(self.who, MENU_RIGHT_KEY)
        ctx.tap_key(self.who, ACTIVATE_KEY)
        wait_menu(ctx, self.who, "InventoryMenu", True, 5)

    def open_apparel(self):
        ctx = self.ctx
        ctx.select_entry(self.who, "InventoryMenu", ITEM_LISTS + ".CategoriesList", "$Apparel")
        ctx.tap_key(self.who, MENU_RIGHT_KEY)
        until(ctx, f"[{self.who}] the apparel list opens",
              lambda: ctx.menu_var(self.who, "InventoryMenu", ITEM_LISTS + ".currentState"),
              lambda state: chest.lists(state, (2,)), 5)

    def activate(self, name):
        self.ctx.select_entry(self.who, "InventoryMenu", ITEM_LISTS + ".ItemsList", name)
        self.ctx.tap_key(self.who, ACTIVATE_KEY)

    def close(self):
        """Tab backs out one menu at a time."""
        while opened := self._open_count():
            self.ctx.tap_key(self.who, TAB_KEY)
            until(self.ctx, f"[{self.who}] a menu closes", self._open_count,
                  lambda count: inventory.fewer_menus(count, opened), 5)

    def _open_count(self):
        menus = open_menus(self.ctx, self.who)
        if menus is None:
            raise Inconclusive(f"[{self.who}] unreadable inventory menus")
        return len({"InventoryMenu", "TweenMenu"}.intersection(menus))
