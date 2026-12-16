"""A friend joins as the character the host's world keeps for it, then as one from a save of its own, then as a new one
and at last as the first again. Each enters with the name and level the join panel showed."""
from ...actions.character_picks import guest_characters


# recorded: 20261128-235848-guest-picks-character-at-join.jsonl, 15 calls (scripts/check_scenarios.py)
# hand-written: the own-save row is gone (one id per character), so the player loads its own save between the recorded picks
# and makes the new character. The objects' poses come from guest-joins-from-main-menu-as-kept-character, merged here
NAME = "guest-picks-character-at-join"
TAGS = ("join", "save", "session")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R2", "general/arriving-later:R1")
TESTS = ("test_create_guest", "test_join_world")


def run(ctx):
    with guest_characters(ctx) as guest:
        returns_as_first_character(guest)
        guest.expect_room_as_hosts()
        brings_character_from_own_save(guest)
        creates_new_character(guest)
        returns_as_first_character(guest)


def returns_as_first_character(guest):
    guest.goes_to_main_menu()
    guest.picks_first_character()
    guest.expect_first_character()
    guest.expect_enters_as_shown()


def brings_character_from_own_save(guest):
    guest.goes_to_main_menu()
    guest.loads_own_save()
    guest.picks_loaded_character()
    guest.expect_second_character()
    guest.expect_enters_as_shown()


def creates_new_character(guest):
    guest.goes_to_main_menu()
    guest.creates_character()
    guest.expect_created_character()
