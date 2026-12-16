"""While the host talks to Orgnar its game cannot save, so a joining guest is told to wait. Tab does nothing until the
guest cancels with Esc, back in its own game as it was."""
from ...actions.join_wait import host_in_conversation


# hand-written: the wait only lasts while the host stays in the conversation, so each key must follow the visible prompt
NAME = "join-wait"
TAGS = ("join", "session")
FIXTURE = "loaded"
CELL = "RiverwoodSleepingGiantInn"
REQUIREMENTS = ("features/session:R1", "features/session:R2")
TESTS = ("test_join_world",)


def run(ctx):
    with host_in_conversation(ctx) as guest:
        guest.joins_with_own_character()
        guest.expect_told_why()
        guest.presses_tab()
        guest.expect_still_waiting()

        guest.cancels()
        guest.expect_back_in_own_game()
        guest.presses_tab()
        guest.expect_character_menu_open()
