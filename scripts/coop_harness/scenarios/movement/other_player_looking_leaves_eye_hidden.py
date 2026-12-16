"""A sneaking player's stealth eye stays shut when only the other player is there to see it, whether that player sneaks
too or stands and looks straight at it."""
from ...actions.stealth import expect_eye_hidden, expect_unseen_by_other, face_other, settle_face_to_face, sneaking


# hand-written: the eye's own sources have to show that the other player was left out, not merely out of sight
NAME = "other-player-looking-leaves-eye-hidden"
TAGS = ("ai", "crime", "movement")
FIXTURE = "baseline"
REQUIREMENTS = ("party/between-players:R7", "features/stealth:R2")
TESTS = ("test_movement_evidence",)


def run(ctx):
    with sneaking(ctx, "host", "guest"):
        settle_face_to_face(ctx)
        expect_eye_hidden(ctx, "host")
        expect_eye_hidden(ctx, "guest")

    for sneaker, onlooker in (("host", "guest"), ("guest", "host")):
        with sneaking(ctx, sneaker):
            face_other(ctx, onlooker)
            expect_unseen_by_other(ctx, sneaker)
