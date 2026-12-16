"""An ingredient eaten and a sword disenchanted by the host, and what each player knows afterwards."""
import argparse
from contextlib import ExitStack, contextmanager

from . import solo_save
from .inventory import open_menus, wait_menu
from .magic import reading
from ..checks import Missing, knowledge as rules
from ..checks.dialogue import expect
from ..checks.inventory import equals
from ..checks.session import differences, field
from ..common import (
    ACTIVATE_KEY,
    BLUE_MOUNTAIN_FLOWER,
    BOOT_TIMEOUT,
    FIRE_DAMAGE_ENCHANTMENT,
    IRON_SWORD,
    ITEM_LISTS,
    MENU_RIGHT_KEY,
    TAB_KEY,
    WHEAT,
    WINDOWS,
    WORLD_TIMEOUT,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until

ENCHANTER = 0x101971
SWORD_NAME = "V1 Fire Sword"
# Blue mountain flower, wheat, then two more that QASmoke's player may not have tasted.
INGREDIENTS = (BLUE_MOUNTAIN_FLOWER, WHEAT, 0x727E0, 0x59B86)
LISTS = "_root.Menu.InventoryLists"


@contextmanager
def undiscovered(ctx):
    """The host knows neither discovery yet. Its save goes to an unused slot and is removed at the end."""
    if WINDOWS:
        raise Inconclusive("the host knowledge check needs isolated Proton saves. Windows shares Documents.")
    with ExitStack() as files:
        slot = solo_save.console_slot(ctx, "host").stem
        try:
            yield Discoveries(ctx, files, slot)
        finally:
            for menu in ("InventoryMenu", "Crafting Menu"):
                with cleanup(ctx):
                    if menu in ctx.menus("host"):
                        ctx.tap_key("host", TAB_KEY)


class Discoveries:
    def __init__(self, ctx, files, slot):
        self.ctx, self.files, self.slot = ctx, files, slot
        before = check(ctx, "the host does not know Fire Damage yet", knowledge(ctx, "host", FIRE_DAMAGE_ENCHANTMENT),
                       lambda row: differences(row, dict(known=False)), setup=True)
        self.base = check(ctx, "Fire Damage's base enchantment", before.get("form"),
                          lambda form: [] if type(form) is int and form > 0 else [f"unreadable form {form}"], setup=True)
        self.ingredient, self.name, known = unknown_ingredient(ctx)
        self.learned = known | 1
        self.guest = check(ctx, "what the guest knows before", self._known("client"), rules.readable, setup=True)

    def host_eats_ingredient(self):
        ctx = self.ctx
        ctx.player_command("host", {"cmd": "give_item", "item": self.ingredient, "count": 1})
        ctx.open_inventory("host", "$Ingredients")
        ctx.select_entry("host", "InventoryMenu", ITEM_LISTS + ".ItemsList", self.name)
        ctx.tap_key("host", ACTIVATE_KEY)
        eaten = until(ctx, "eating teaches the first ingredient effect", lambda: knowledge(ctx, "host", self.ingredient),
                      lambda row: rules.ingredient(row, self.learned), 10)
        self.learned |= eaten["effects"]
        ctx.tap_key("host", TAB_KEY)
        wait_menu(ctx, "host", "InventoryMenu", False, 5)

    def host_disenchants_sword(self):
        disenchant(self.ctx)
        until(self.ctx, "disenchanting teaches Fire Damage", lambda: knowledge(self.ctx, "host", FIRE_DAMAGE_ENCHANTMENT),
              lambda row: rules.fire_damage(row, self.base), 10)
        leave_enchanter(self.ctx)

    def host_restarts_from_save(self):
        """Save, quit the whole game and load the save in a fresh one."""
        ctx = self.ctx
        # Check isolation and the unused name again immediately before the write.
        solo_save.console_save(ctx, self.files, "host", self.slot)
        online = ctx.game_state("client").get("online")
        if type(online) is not bool:
            raise Inconclusive("guest connection unavailable before host restart")
        if online:
            ctx.disconnect_client()
        if not ctx.stop_game(_game=ctx.host):
            raise Inconclusive("could not stop the host for the knowledge check")
        ctx.launch(argparse.Namespace(cell=None, save=self.slot, boot_timeout=BOOT_TIMEOUT, world_timeout=WORLD_TIMEOUT),
                   ctx.new_run_dir("knowledge-host-control"), _game=ctx.host)

    def guest_rejoins(self):
        self.ctx.start_session("", _game=self.ctx.host)
        self.ctx.joins_with_world("rejoins the host's saved world")

    def expect_host_knows_both(self, when):
        check(self.ctx, f"the host knows ingredient {self.ingredient:X} effects {self.learned:#x} and Fire Damage {when}",
              self._known("host"), lambda rows: rules.both(rows, self.learned, self.base))

    def expect_guest_learned_nothing(self, when):
        check(self.ctx, f"the guest's own discoveries are unchanged {when}", self._known("client"),
              lambda rows: rules.unchanged(rows, self.guest))

    def _known(self, who):
        rows = {}
        for kind, form in (("ingredient", self.ingredient), ("enchantment", FIRE_DAMAGE_ENCHANTMENT)):
            try:
                rows[kind] = knowledge(self.ctx, who, form)
            except Inconclusive as error:
                rows[kind] = dict(gap=str(error))
        return rows


def knowledge(ctx, who, form):
    return reading(ctx, who, "knowledge", form=form)


def unknown_ingredient(ctx):
    """The first candidate whose first effect the host has not found: its form, name and known effects."""
    for form in INGREDIENTS:
        row = knowledge(ctx, "host", form)
        try:
            known = rules.effects(row)
            if known & 1:
                continue
            name = field(row, "name", str)
        except Missing as error:
            raise Inconclusive(f"ingredient {form:X}: {error}") from error
        if not name:
            raise Inconclusive(f"ingredient {form:X} has no selectable name")
        sample(ctx, f"ingredient {form:X} before eating", row)
        return form, name, known
    raise Inconclusive("the fixture needs an ingredient with an unknown first effect")


def disenchant(ctx):
    ctx.player_command("host", {"cmd": "give_item", "item": IRON_SWORD, "count": 1, "enchantment": FIRE_DAMAGE_ENCHANTMENT,
                                "enchant_charge": 1000, "name": SWORD_NAME})
    ctx.place_before("host", ENCHANTER, 110)
    ctx.activate_on("host", ENCHANTER)
    wait_menu(ctx, "host", "Crafting Menu", True, 10)

    def page():
        return ctx.menu_var("host", "Crafting Menu", LISTS + ".currentState")

    until(ctx, "the enchanting categories take input", page, lambda state: expect("category state", state, 1), 10)
    ctx.select_entry("host", "Crafting Menu", LISTS + ".CategoriesList", "$Disenchant")
    ctx.tap_key("host", MENU_RIGHT_KEY)
    until(ctx, "the disenchantment items take input", page, lambda state: expect("item state", state, 2), 5)
    ctx.select_entry("host", "Crafting Menu", LISTS + ".ItemsList", SWORD_NAME)
    ctx.tap_key("host", ACTIVATE_KEY)
    wait_menu(ctx, "host", "MessageBoxMenu", True, 5)
    ctx.presses_box_button("host", 0)


def leave_enchanter(ctx):
    def notice():
        menus = open_menus(ctx, "host")
        text = (ctx.menu_var("host", "MessageBoxMenu", "_root.MessageMenu.MessageText.text")
                if isinstance(menus, list) and "MessageBoxMenu" in menus else None)
        return dict(menus=menus, text=text)

    until(ctx, "the learned-enchantment notice opens", notice, rules.notice, 5)
    ctx.presses_box_button("host", 0)
    wait_menu(ctx, "host", "MessageBoxMenu", False, 5)
    ctx.tap_key("host", TAB_KEY)
    wait_menu(ctx, "host", "Crafting Menu", False, 10)
    until(ctx, "the player leaves the enchanter", lambda: ctx.sit_state("host", 0x14),
          lambda state: equals(state, 0, "sit state"), 10)
