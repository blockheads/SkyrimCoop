"""A new friend makes a character at the main menu, arrives on the host's spot and takes a sweet roll from a chest.

After quitting, it returns as that character with its sweet roll, beside the host and not where it left."""
from ...actions.chest import shared_chest
from ...actions.first_session import new_friend
from ...common import SWEETROLL


# hand-written: one guest goes through the creator, two joins and a quit without restarting its game
NAME = "journey-first-session"
TAGS = ("inventory", "join", "journey", "restart", "save", "session")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R2", "features/session:R4", "features/travel:R3", "features/items:R1", "general/arriving-later:R1")
TESTS = ("test_travel_evidence",)


def run(ctx):
    with new_friend(ctx) as friend:
        friend.quits_to_main_menu()
        friend.expect_gone()
        arrives_with_a_new_character(friend)
        takes_a_sweet_roll(ctx, friend)
        returns_as_the_same_character(friend)


def arrives_with_a_new_character(friend):
    friend.joins_with_new_character()
    friend.expect_on_hosts_spot()
    friend.expect_created_looks()
    friend.expect_same_character()
    friend.expect_shared_face_untouched()
    friend.expect_starting_kit()


def takes_a_sweet_roll(ctx, friend):
    with shared_chest(ctx) as chest:
        bags = friend.bags()
        chest.add(SWEETROLL, 1)
        friend.stands_at_chest()
        with chest.open("guest") as menu:
            menu.expect_listed(SWEETROLL)
            chest.expect_closed("host")
            friend.takes_one_sweet_roll()
            chest.expect_count(SWEETROLL, 0)
        bags.expect_gained(SWEETROLL, guest=1, host=0)
    friend.expect_sweet_roll_kept()


def returns_as_the_same_character(friend):
    friend.quits_to_main_menu()
    friend.expect_gone()
    friend.host_moves_away()

    friend.rejoins_as_kept_character()
    friend.expect_on_hosts_spot()
    friend.expect_same_character()
    friend.expect_starting_kit()
    friend.expect_sweet_roll_kept()
    friend.expect_world_matches()
