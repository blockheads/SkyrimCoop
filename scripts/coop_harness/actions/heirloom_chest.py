"""A tempered, enchanted, named sword passed from the host to the guest through a chest."""
from contextlib import contextmanager

from .inventory import guest_record, wait_menu
from ..checks.dialogue import expect
from ..checks.inventory import counts, integer
from ..common import ACTIVATE_KEY, HEIRLOOM, IRON_SWORD, ITEM_LISTS, SMALL_CHEST, TAB_KEY
from ..errors import cleanup
from ..evidence import check, until

MENU = "ContainerMenu"


@contextmanager
def heirloom_chest(ctx):
    """Both players beside the small QASmoke chest. Afterwards everyone holds the swords they started with."""
    chest = HeirloomChest(ctx)
    try:
        yield chest
    finally:
        with cleanup(ctx):
            if MENU in ctx.menus("client", required=True):
                ctx.tap_key("client", TAB_KEY)
                wait_menu(ctx, "client", MENU, False, 5)
        with cleanup(ctx):
            if (extra := ctx.heirlooms("", SMALL_CHEST) - chest.stored) > 0:
                ctx.console_on("", f"{SMALL_CHEST:X}.removeitem {IRON_SWORD:X} {extra}")
        with cleanup(ctx):
            ctx.put_back_heirlooms(*chest.start)


class HeirloomChest:
    def __init__(self, ctx):
        self.ctx = ctx
        self.start = ctx.heirloom_start()
        _, self.swords, self.heirlooms = self.start
        self.stored = ctx.heirlooms("", SMALL_CHEST)
        self.recorded = check(ctx, "the host's record of the guest's iron swords", guest_record(ctx, IRON_SWORD),
                              lambda n: [] if integer(n, "recorded swords") >= 0 else [f"{n} swords"], setup=True)

    def host_stores_heirloom(self):
        self.ctx.player_command("", {"cmd": "give_item", **HEIRLOOM})
        self.ctx.player_command("", {"cmd": "store", "item": IRON_SWORD, "container": SMALL_CHEST})

    def guest_opens(self):
        ctx = self.ctx
        ctx.place_before("client", SMALL_CHEST, 110)
        ctx.activate_on("client", SMALL_CHEST)
        until(ctx, "the chest's item list takes input", lambda: ctx.menu_var("client", MENU, ITEM_LISTS + ".currentState"),
              lambda state: expect("chest list state", state, 2), 5)

    def expect_heirloom_inside(self):
        """The same sword on both games. A guest's chest refreshes when it opens."""
        self._expect("the chest holds the exact heirloom on both games",
                     lambda: dict(host=self.ctx.heirlooms("", SMALL_CHEST),
                                  guest=self.ctx.heirlooms("client", SMALL_CHEST)),
                     dict(host=self.stored + 1, guest=self.stored + 1))

    def guest_takes_heirloom(self):
        self.ctx.select_entry("client", MENU, ITEM_LISTS + ".ItemsList", HEIRLOOM["name"])
        self.ctx.tap_key("client", ACTIVATE_KEY)

    def expect_only_guest_has_heirloom(self):
        """Name, temper, enchantment and charge all arrive with the one sword."""
        ctx = self.ctx
        self._expect("the guest alone gained the exact heirloom",
                     lambda: dict(guest=ctx.heirlooms("client"), host=ctx.heirlooms(""),
                                  chest=ctx.heirlooms("", SMALL_CHEST)),
                     dict(guest=self.heirlooms["client"] + 1, host=self.heirlooms[""], chest=self.stored))

    def expect_one_sword_gained(self):
        """Once in the guest's bag and once in the host's record of it."""
        ctx = self.ctx
        self._expect("the guest's bag and the host's record gained one sword",
                     lambda: dict(guest=ctx.item_count("client", 0x14, IRON_SWORD),
                                  record=guest_record(ctx, IRON_SWORD)),
                     dict(guest=self.swords["client"] + 1, record=self.recorded + 1))

    def _expect(self, what, read, expected):
        until(self.ctx, what, read, lambda row: counts(row, expected), 10)
