"""The Greybeards greet the Dragonborn at High Hrothgar. Both players take part in the scene and both are let go when it
ends."""
from ...actions.main_quest import Greybeards


# hand-written: the scene's package is only readable in each game's AI state
NAME = "greybeards-scene-casts-party"
TAGS = ("ai", "late-save", "quests", "scripts")
FIXTURE = "saved-story"
SAVE = "LateAfterDragonRising"
REQUIREMENTS = ("party/who-the-player-is:R6",)
TESTS = ("test_story_evidence",)


def run(ctx):
    greybeards = Greybeards(ctx)
    greybeards.greet_the_dragonborn()
    greybeards.expect_both_take_part()
    greybeards.expect_both_released()
