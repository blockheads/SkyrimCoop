"""Reading the Elder Scroll at the Throat of the World takes both players into the vision, with the guest following the
host."""
from ...actions.main_quest import throat_of_the_world


# hand-written: the trip's messages have to be recorded from before the Scroll is read
NAME = "elder-scroll-vision-reaches-party"
TAGS = ("late-save", "quests", "scripts", "travel")
FIXTURE = "saved-story"
SAVE = "LateAfterElderKnowledge"
REQUIREMENTS = ("party/who-the-player-is:R6", "features/travel:R1")
TESTS = ("test_story_evidence",)


def run(ctx):
    with throat_of_the_world(ctx) as scroll:
        scroll.host_reads_it()
        scroll.expect_party_in_the_vision()
        scroll.expect_guest_followed_the_host()
        scroll.expect_vision_bodies_rest_on_the_host()
