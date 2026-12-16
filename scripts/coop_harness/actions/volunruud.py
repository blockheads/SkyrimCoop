"""Volunruud's burial door, whose relief takes the ceremonial axe from the player who brings it."""
from contextlib import contextmanager

from .inventory import bags, count_now, open_menus
from .pickup import PLAYERS
from ..checks import inventory, world
from ..checks.story import expected, integer
from ..common import (
    HOME_CELL, VOLUNRUUD_AXE, VOLUNRUUD_AXE_SHOWN, VOLUNRUUD_CELL, VOLUNRUUD_DOOR, VOLUNRUUD_QUEST, VOLUNRUUD_QUEST_ID,
    VOLUNRUUD_SCRIPT,
)
from ..errors import cleanup
from ..evidence import check, until


@contextmanager
def empty_relief(ctx):
    """Both players at the door. Its script already holds the host's player, and only the guest has the axe."""
    try:
        ctx.both_go(VOLUNRUUD_CELL)
        relief = Relief(ctx)
        check(ctx, "nobody carries the axe", relief.axes(),
              lambda row: inventory.counts(row, dict(host=0, guest=0, record=0)), setup=True)
        check(ctx, "the relief starts empty", relief.shown(), lambda row: world.both(row, False), setup=True)
        until(ctx, "the door's script holds the host's player",
              lambda: ctx.script_var("host", VOLUNRUUD_DOOR, VOLUNRUUD_SCRIPT, "player"),
              lambda player: expected(player, 0x14, "stored player"), 10, setup=True)
        start_quest(ctx)
        ctx.console_on("guest", f"player.additem {VOLUNRUUD_AXE:08X} 1")
        until(ctx, "only the guest carries the axe", relief.axes,
              lambda row: inventory.counts(row, dict(host=0, guest=1, record=1)), 5, setup=True)
        for who in PLAYERS:
            ctx.place_before(who, VOLUNRUUD_DOOR, 200)
        yield relief
    finally:
        restore(ctx)


def start_quest(ctx):
    stage = check(ctx, "Volunruud's quest stage", ctx.quest_stage("host", VOLUNRUUD_QUEST_ID),
                  lambda value: [] if integer(value, "stage") <= 10 else [f"already at stage {value}"], setup=True)
    if stage < 10:
        ctx.console_on("host", f"setstage {VOLUNRUUD_QUEST} 10")
    until(ctx, f"{VOLUNRUUD_QUEST} is at stage 10", lambda: ctx.quest_stage("host", VOLUNRUUD_QUEST_ID),
          lambda value: expected(value, 10, "stage"), 5, setup=True)


def restore(ctx):
    for who in PLAYERS:
        with cleanup(ctx):
            if "MessageBoxMenu" in ctx.menus(who):
                ctx.close_message_box(who)
    with cleanup(ctx):
        if count := count_now(ctx, "guest", 0x14, VOLUNRUUD_AXE):
            ctx.console_on("guest", f"player.removeitem {VOLUNRUUD_AXE:08X} {count}")
    with cleanup(ctx):
        if ctx.ref_enabled("host", VOLUNRUUD_AXE_SHOWN):
            ctx.console_on("host", f"{VOLUNRUUD_AXE_SHOWN:08X}.disable")
    with cleanup(ctx):
        ctx.script_var("host", VOLUNRUUD_DOOR, VOLUNRUUD_SCRIPT, "relic01in", 0)
    with cleanup(ctx):
        ctx.both_go(HOME_CELL)


class Relief:
    def __init__(self, ctx):
        self.ctx = ctx

    def axes(self):
        return bags(self.ctx, VOLUNRUUD_AXE)

    def shown(self):
        return {who: self.ctx.ref_enabled(who, VOLUNRUUD_AXE_SHOWN) for who in PLAYERS}

    def guest_tries_the_door(self):
        self.ctx.activate_on("guest", VOLUNRUUD_DOOR)

    def expect_guest_gave_the_axe(self):
        until(self.ctx, "the guest gave up the axe and the host gained none", self.axes,
              lambda row: inventory.counts(row, dict(host=0, guest=0, record=0)), 10)

    def expect_axe_in_relief(self):
        until(self.ctx, "both games show the axe in the relief", self.shown, lambda row: world.both(row, True), 5)

    def expect_only_guest_asked_for_the_sword(self):
        menus = until(self.ctx, "the guest reads that a sword is missing",
                      lambda: {who: open_menus(self.ctx, who) for who in ("guest", "host")},
                      lambda row: inventory.menu_state(row["guest"], "MessageBoxMenu", True), 5)
        check(self.ctx, "the host sees no box", menus["host"],
              lambda row: inventory.menu_state(row, "MessageBoxMenu", False))
        self.ctx.close_message_box("guest")

    def expect_host_kept_no_axe(self):
        check(self.ctx, "the host still has no axe after the guest closes the box",
              self.ctx.item_count("host", 0x14, VOLUNRUUD_AXE), lambda count: inventory.equals(count, 0, "host axes"))
