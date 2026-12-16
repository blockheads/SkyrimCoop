"""The guest forges the iron dagger that the blacksmithing lesson asks for. The lesson moves on once in both journals,
and only the guest has the dagger."""
from ...actions.forge import smithing_lesson


# hand-written: the lesson has to be at its dagger step in both journals before the guest reaches the forge
NAME = "guest-craft-raises-story"
TAGS = ("menus", "quest", "story", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("party/who-the-player-is:R1", "general/same-on-every-game:R4")
TESTS = ("test_story_evidence",)


def run(ctx):
    with smithing_lesson(ctx) as lesson:
        lesson.guest_forges_dagger()
        lesson.expect_only_guest_has_it()
        lesson.expect_lesson_moved_on_once()
