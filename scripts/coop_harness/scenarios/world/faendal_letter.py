"""The host offers to help Faendal with Sven. A Lovely Letter starts in both players' journals."""
from ...actions.lovely_letter import faendal


# hand-written: the original recording's log was not kept, so its calls are written out as actions
NAME = "faendal-letter"
TAGS = ("late-save", "quest", "scene")
FIXTURE = "scene"
SAVE = "LateAfterDragonslayerBackinSkyrim"
REQUIREMENTS = ("party/the-partys:R1",)
TESTS = ("test_story_evidence",)


def run(ctx):
    with faendal(ctx) as faendal_at_home:
        faendal_at_home.host_offers_help()
        faendal_at_home.expect_letter_quest_on_both()
