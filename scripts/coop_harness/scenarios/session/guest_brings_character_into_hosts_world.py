"""A friend new to the host's world brings the character from its own game. It arrives on the host's spot without
pushing the host, and both characters stay as they were."""
from ...actions.arrival_trace import watched_host
from ...actions.brought_character import guests_own_character


# hand-written: traces every frame of the host through the arrival and compares both whole character sheets
NAME = "guest-brings-character-into-hosts-world"
TAGS = ("gate", "inventory", "join", "save", "session")
FIXTURE = "loaded"
CELL = "RiverwoodSleepingGiantInn"
REQUIREMENTS = ("features/session:R2", "features/travel:R3", "party/each-players-own:R1", "general/arriving-later:R1")
TESTS = ("test_join_evidence",)


def run(ctx):
    with guests_own_character(ctx) as character:
        character.host_starts_session()
        with watched_host(ctx) as host:
            character.guest_joins()
            host.expect_not_pushed()
            host.expect_guest_on_spot()

        entered = character.expect_both_characters_unchanged()
        character.expect_own_id_and_sword()
        character.expect_host_keeps_it()
        character.expect_both_players_animate()
        return entered
