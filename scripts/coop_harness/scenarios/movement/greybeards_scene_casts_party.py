"""A scene that walks its player walks both. The Greybeards' greeting never does that in Skyrim (stage 270 of The Way of
the Voice only takes the controls, and none of its scenes has the player among its actors), so this plays the scene that
does: the wedding at the Temple of Mara walks its player to the altar. Both players are walked there, and both are let
go when the priest asks for the vows, which the host says."""
from ...actions.wedding import TEMPLE, ceremony_at_the_temple


# hand-written: the scene's package is only readable in each game's AI state
NAME = "greybeards-scene-casts-party"
TAGS = ("ai", "quests", "scripts")
FIXTURE = "loaded"
CELL = TEMPLE
REQUIREMENTS = ("party/who-the-player-is:R6",)
TESTS = ("test_story_evidence",)


def run(ctx):
    with ceremony_at_the_temple(ctx) as ceremony:
        ceremony.everyone_comes_in()
        ceremony.expect_both_walk_to_the_altar()
        ceremony.expect_both_let_go_for_the_vows()
        ceremony.host_says_the_vows()
