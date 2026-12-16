"""A cutscene takes both players' controls and gives them back, and a guest who leaves in the middle of one gets them
back too."""
from ...actions.cutscenes import cutscene


# hand-written: the guest has to leave while the cutscene still holds its controls
NAME = "cutscene-controls-reach-party"
TAGS = ("gate", "scripts", "session")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R10", "features/session:R4")
TESTS = ("test_story_evidence",)


def run(ctx):
    with cutscene(ctx) as scene:
        scene.takes_controls()
        scene.expect_controls_taken()
        scene.gives_controls_back()
        scene.expect_controls_returned("host", "guest")

        scene.takes_controls()
        scene.expect_controls_taken()
        scene.guest_leaves_the_party()
        scene.expect_controls_returned("guest")
