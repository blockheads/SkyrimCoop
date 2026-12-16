"""A guest visits from a save made before its game had mods. Back in its own game it has its own items, and a quicksave
belongs to the character it plays alone."""
from ...actions.unflagged_saves import unflagged_guest_save


# hand-written: needs a save file name Skyrim no longer writes in a modded game
NAME = "guest-quicksaves-after-loading-unflagged-save"
TAGS = ("join", "save", "session")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R4", "features/session:E4")
TESTS = ("test_session_probes", "test_join_reload",)


def run(ctx):
    with unflagged_guest_save(ctx) as guest:
        guest.earns_gold_alone()
        guest.saves_and_loads_unflagged()
        guest.expect_solo_game_loaded()

        guest.visits_host()
        guest.expect_kept_inventory()
        guest.leaves()
        guest.expect_solo_game_back()
        guest.expect_safe_character()

        guest.quicksaves()
        guest.expect_quicksave_belongs_to_character()
        guest.expect_load_menu_lists_it()
