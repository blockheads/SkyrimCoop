"""Both players strafe in step with their copies, and the guest's jumps, walks, runs, sprints and turns look smooth."""
from ...actions.locomotion import movement_course


# hand-written: smoothness is judged on every drawn frame of both games, which a recording's single readings cannot hold
NAME = "copy-poses-every-frame-guest"
TAGS = ("animation", "copies", "gate", "movement")
FIXTURE = "baseline"
REQUIREMENTS = ("general/close-enough:R2", "general/same-on-every-game:R4", "general/close-enough:R6", "features/animation:R4")
TESTS = ("test_movement_evidence",)


def run(ctx):
    with movement_course(ctx, "host") as course:
        course.strafe()
        course.expect_strafe_in_step()

    with movement_course(ctx, "guest") as course:
        course.jump_three_times()
        course.expect_smooth_jumps()

        course.strafe()
        course.expect_strafe_in_step()

        course.walk()
        course.run()
        course.sprint_back()
        course.curve()
        course.expect_pose_moves_every_frame()
