"""The world goes on while each player reads the world and local maps, and first person returns afterwards.

Once the guest plays alone, its journal pauses the game again.
"""
from ...actions.menus import guest_offline, journal
from ...actions.world_map import open_map, riverwood


# hand-written: switch the real map between both views on each game
NAME = "host-map-keeps-world-running"
TAGS = ("menus", "ui", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/time:R2",)
TESTS = ("test_menu_evidence",)


def run(ctx):
    with riverwood(ctx):
        for player in ("host", "guest"):
            player_reads_both_maps(ctx, player)
    guest_reads_offline(ctx)


def player_reads_both_maps(ctx, player):
    with open_map(ctx, player) as world_map:
        world_map.expect_arms_hidden()
        world_map.expect_world_runs()
        world_map.show_local()
        world_map.expect_world_runs()
        world_map.show_world()
        world_map.close()
        world_map.expect_first_person_back()


def guest_reads_offline(ctx):
    with guest_offline(ctx), journal(ctx, "guest") as guest_journal:
        guest_journal.expect_world_paused()
