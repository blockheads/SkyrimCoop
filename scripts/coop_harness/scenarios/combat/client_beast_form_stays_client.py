"""A player uses Beast Form and both games show the werewolf. The other player keeps its race, its quests and its
factions, and both games show a human again after the change back. The guest goes first, then the host."""
from ...actions.spells import beast_form


# hand-written: the change runs on the Companions' own quest and scripts, so its native events are the evidence
NAME = "client-beast-form-stays-client"
TAGS = ("dragonborn", "gate", "magic", "quests", "scripts", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("party/each-players-own:R6", "party/each-players-own:R9", "general/same-on-every-game:R1")
TESTS = ("test_magic_evidence",)


def run(ctx):
    only_one_player_changes(ctx, "guest")
    only_one_player_changes(ctx, "host")


def only_one_player_changes(ctx, who):
    with beast_form(ctx, who) as change:
        change.uses_power()
        change.expect_werewolf_on_both()
        change.expect_other_player_unchanged()
        change.turns_back()
        change.expect_human_on_both()
