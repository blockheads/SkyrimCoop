"""Onmund's enchanted robes raise his magicka once. The guest's copy of him wears the same robes and shows the host's
magicka, without adding the enchantment a second time."""
from ...actions.npc_choices import restrained_onmund


# hand-written: no screen shows an NPC's magicka, so both games' values are read directly
NAME = "enchanted-npc-pools-match-owner"
TAGS = ("copies", "magic", "npc", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("general/same-on-every-game:R1", "general/same-on-every-game:R4")
TESTS = ("test_actor_evidence",)


def run(ctx):
    with restrained_onmund(ctx) as onmund:
        onmund.expect_robes_fortify_magicka()
        onmund.expect_same_magicka()
        onmund.expect_games_agree()
