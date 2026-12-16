"""The host loads a save from before its game had mods, and the guest comes along. A quicksave then belongs to the
loaded character, and the Load menu lists every playthrough."""
from ...actions.unflagged_saves import unflagged_host_save


# recorded: 20261127-183227-load-lists-only-playthrough.jsonl, 6 calls (scripts/check_scenarios.py)
# hand-written: the second playthrough is a copy of the quicksave under another character's name
NAME = "host-quicksaves-after-loading-unflagged-save"
TAGS = ("join", "load", "save", "saves", "session")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R3", "features/session:E4")
TESTS = ("test_session_probes", "test_join_reload",)


def run(ctx):
    with unflagged_host_save(ctx) as host:
        host.loads_unflagged_save()
        host.expect_guest_came_along()
        host.expect_safe_character()

        host.quicksaves()
        host.expect_quicksave_belongs_to_character()
        host.adds_second_playthrough()
        host.expect_load_menu_lists_both()
