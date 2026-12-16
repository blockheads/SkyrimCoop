"""A player's own moment stays on their screen, while a quest stage their script sets plays on both."""
from ...actions.cutscenes import expect_moment_stays_with, monks_scene, personal_moment


# hand-written: each screen is read at one ordered marker, which a recording cannot place
NAME = "player-stage-cutscene-reaches-party"
TAGS = ("quests", "scripts")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R10",)
TESTS = ("test_story_evidence",)


def run(ctx):
    own_moments(ctx)
    vision_ended_by_the_host(ctx)


def own_moments(ctx):
    for who in ("host", "guest"):
        with personal_moment(ctx, who):
            expect_moment_stays_with(ctx, who)


def vision_ended_by_the_host(ctx):
    with monks_scene(ctx) as vision:
        vision.host_shakes_own_camera()
        vision.expect_shake_stays_with_host()
        vision.starts()
        vision.expect_vision_on_both_screens()
        vision.host_ends_it()
        vision.expect_ending_on_both_screens()
