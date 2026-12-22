"""The wedding at the Temple of Mara walks both players to the altar and lets both go for the vows."""
from ...actions.wedding import TEMPLE, ceremony_at_the_temple


# hand-written: the scene's package is only readable in each game's AI state
NAME = "wedding-walks-both-players"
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
