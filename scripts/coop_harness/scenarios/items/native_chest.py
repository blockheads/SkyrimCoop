"""Both players share one chest. An open list follows what the other player and the host do to it, a refill
shows on the next open and only the taker gains the items. The guest can still take after the host saves."""
from ...actions.chest import host_save, shared_chest
from ...common import SWEETROLL


# hand-written: keep a live menu open across edits and compare both bags with the chest
NAME = "native-chest"
TAGS = ("inventory", "menus", "objects", "save", "ui", "v1")
FIXTURE = "loaded"
CELL = "QASmoke"
REQUIREMENTS = ("features/items:R1", "party/each-players-own:R3", "party/each-players-own:R8", "general/same-on-every-game:R2", "features/session:R3", "features/time:R2")
TESTS = ("test_native_chest", "test_item_evidence")


def run(ctx):
    with shared_chest(ctx) as chest:
        guest_takes_a_live_edit(chest)
        guest_sees_a_refill_the_host_takes(chest)
        list_follows_the_other_player(chest, reader="guest", taker="host")
        list_follows_the_other_player(chest, reader="host", taker="guest")
        host_saves_while_the_guest_reads(ctx, chest)


def guest_takes_a_live_edit(chest):
    bags = chest.snapshot_inventories()
    with chest.open("guest") as menu:
        chest.add(SWEETROLL, 3)
        menu.expect_listed(SWEETROLL)
        chest.expect_count(SWEETROLL, 3)
        chest.expect_closed("host")
        menu.take_all()
    chest.expect_count(SWEETROLL, 0)
    bags.expect_change(SWEETROLL, guest=3, host=0)


def guest_sees_a_refill_the_host_takes(chest):
    bags = chest.snapshot_inventories()
    chest.add(SWEETROLL, 2)
    chest.expect_count(SWEETROLL, 2)
    bags.expect_change(SWEETROLL, guest=0, host=0)

    with chest.open("guest") as menu:
        menu.expect_listed(SWEETROLL)
        chest.expect_count(SWEETROLL, 2)

    with chest.open("host") as menu:
        menu.expect_listed(SWEETROLL)
        chest.expect_closed("guest")
        menu.take_all()
    chest.expect_count(SWEETROLL, 0)
    bags.expect_change(SWEETROLL, guest=0, host=2)


def list_follows_the_other_player(chest, *, reader, taker):
    bags = chest.snapshot_inventories()
    chest.add(SWEETROLL, 2)
    with chest.open(reader) as menu:
        menu.expect_listed(SWEETROLL)
        with chest.open(taker) as other:
            other.expect_listed(SWEETROLL)
            other.take_all()
        menu.expect_not_listed(SWEETROLL)
        chest.expect_count(SWEETROLL, 0)
    bags.expect_change(SWEETROLL, **{reader: 0, taker: 2})


def host_saves_while_the_guest_reads(ctx, chest):
    bags = chest.snapshot_inventories()
    chest.add(SWEETROLL, 2)
    with chest.open("guest") as menu:
        menu.expect_listed(SWEETROLL)
        with host_save(ctx) as save:
            menu.expect_open_until_saved(save)
        menu.spend_stamina()
        menu.expect_game_runs()
        menu.take_all()
    chest.expect_count(SWEETROLL, 0)
    bags.expect_change(SWEETROLL, guest=2, host=0)
