"""What anyone wears and draws shows on the other player's screen.

The guest wears, draws and removes a sword, the host draws with the R key and the host's Lydia changes equipment.
"""
from ...actions.equipment import IRON_HELMET, lydia_on_stage, player_character
from ...common import IRON_SWORD


# hand-written: compare the wearer on its own game with the same copy on the other after every change
NAME = "player-equipment-guest"
TAGS = ("gate", "hands", "input", "inventory")
FIXTURE = "baseline"
REQUIREMENTS = ("general/same-on-every-game:R1", "general/same-on-every-game:R4", "general/same-on-every-game:R2", "general/own-game-first:R1")
TESTS = ("test_item_evidence",)


def run(ctx):
    guest_wears_and_draws_a_sword(ctx)
    host_draws_with_the_r_key(ctx)
    lydia_changes_equipment(ctx)


def guest_wears_and_draws_a_sword(ctx):
    guest = player_character(ctx, "guest")
    guest.equip(IRON_SWORD)
    guest.expect_worn(IRON_SWORD)
    guest.draw()
    guest.expect_drawn()
    guest.sheathe()
    guest.expect_sheathed()
    guest.take_off(IRON_SWORD)
    guest.expect_taken_off(IRON_SWORD)


def host_draws_with_the_r_key(ctx):
    host = player_character(ctx, "host")
    host.equip(IRON_SWORD)
    host.expect_worn(IRON_SWORD)
    host.press_r()
    host.expect_drawn()
    host.press_r()
    host.expect_sheathed()


def lydia_changes_equipment(ctx):
    with lydia_on_stage(ctx) as lydia:
        lydia.equip(IRON_SWORD)
        lydia.expect_worn(IRON_SWORD)
        lydia.take_off(IRON_SWORD)
        lydia.expect_taken_off(IRON_SWORD)
        lydia.equip(IRON_HELMET)
        lydia.expect_worn(IRON_HELMET)
