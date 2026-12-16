"""A guest visits the host twice, first with the character it plays alone and then as that visitor again. When it
leaves, and when the host quits, it is back in its own unsaved game."""
from ...actions.visit_exit import inn_guest


# hand-written: compares the unsaved solo game before and after each visit
NAME = "visit-exit"
TAGS = ("save", "session")
FIXTURE = "loaded"
CELL = "RiverwoodSleepingGiantInn"
REQUIREMENTS = ("features/session:R2", "features/session:R4", "features/session:R5", "general/same-on-every-game:R3")
TESTS = ("test_visit_exit",)


def run(ctx):
    guest = inn_guest(ctx)
    visits_and_leaves(guest)
    returns_until_the_host_quits(guest)


def visits_and_leaves(guest):
    guest.plays_alone(level=9, gold=37)
    guest.joins_with_solo_character()
    guest.expect_visiting_as_picked()
    guest.expect_chicken_stayed_home()
    guest.earns(23)

    guest.types_leave()
    guest.expect_host_plays_on()
    guest.expect_home_again()


def returns_until_the_host_quits(guest):
    guest.plays_alone(level=12, gold=37)
    guest.joins_as_last_time()
    guest.expect_visiting_as_picked()
    guest.expect_chicken_stayed_home()
    guest.earns(23)

    guest.host_quits_to_main_menu()
    guest.expect_host_at_main_menu()
    guest.expect_home_again()
    guest.expect_told_host_ended()
