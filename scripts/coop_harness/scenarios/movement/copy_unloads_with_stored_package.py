"""A guest leaves an NPC behind while a quest still holds it and its interrupted package is stored. The guest's game
can save, keeps the NPC while the quest holds it after its area unloads, and goes on when the quest lets go."""
from ...actions.stored_package import riverwood_copy_with_stored_package


# hand-written: a guest crashed here. Storing a package and the quest's hold need harness controls
NAME = "copy-unloads-with-stored-package"
TAGS = ("ai", "copies", "matrix")
FIXTURE = "baseline"
REQUIREMENTS = ("features/actors:E13", "features/actors:E6")
TESTS = ("test_actor_evidence",)


def run(ctx):
    with riverwood_copy_with_stored_package(ctx) as npc:
        npc.takes_do_nothing_package()
        npc.quest_alias_holds_it()
        npc.expect_stored_package_kept()
        npc.expect_guest_game_can_save_it()

        npc.party_leaves_riverwood()
        npc.expect_held_with_its_cell_unloaded()
        npc.quest_alias_lets_go()
        npc.expect_guest_game_goes_on()
