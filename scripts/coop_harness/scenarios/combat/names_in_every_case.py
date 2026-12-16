"""Both games call every character by the same name, whatever happens to it in a session.

The party travels, a quest on the host renames Hulda, the guest rejoins and renames its own character, the host loads a
save, and the guest dies and respawns."""
from ...actions.names import party_names


# recorded: 20261105-145828-names-in-every-case.jsonl, 35 calls (scripts/check_scenarios.py)
NAME = "names-in-every-case"
TAGS = ("death", "join", "names", "session")
FIXTURE = "baseline"
REQUIREMENTS = ("general/same-on-every-game:R1", "general/arriving-later:R1", "party/each-players-own:R1", "features/tools:R3")
TESTS = ("test_world_evidence",)


def run(ctx):
    with party_names(ctx) as names:
        names.expect_same_on_both_games(seconds=5)
        names.party_goes_to_the_bannered_mare()
        names.expect_same_on_both_games(seconds=10)

        names.quest_calls_hulda_petra()
        names.expect_hulda_called_petra()
        names.guest_rejoins()
        before = names.expect_same_on_both_games(seconds=10)
        names.expect_hulda_called_petra()

        names.guest_renames_character(before)
        names.expect_same_on_both_games()
        names.host_saves_and_loads()
        names.expect_same_on_both_games()

        names.guest_dies()
        names.expect_same_on_both_games(seconds=5)
        names.guest_respawns()
        names.expect_same_on_both_games()
