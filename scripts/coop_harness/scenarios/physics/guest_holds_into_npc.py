"""A bucket in a player's hand never goes into Lydia, swung past her or pressed against her for half a minute. The other
game shows it held up the whole time.
"""
from ...actions.held_bucket import lydia_and_bucket


# hand-written: the bucket sank into her slowly (the 2026-11-02 playtest), so every frame of the press is measured
NAME = "guest-holds-into-npc"
TAGS = ("objects", "physics")
FIXTURE = "baseline"
REQUIREMENTS = ("features/physics:R1", "general/own-game-first:R3", "general/close-enough:R6", "general/own-game-first:R5")
TESTS = ("test_body_evidence",)


def run(ctx):
    for player in ("guest", "host"):
        swings_past_lydia(ctx, player)
        presses_against_lydia(ctx, player)


def swings_past_lydia(ctx, player):
    with lydia_and_bucket(ctx, player) as bucket:
        bucket.lift_to_chest_height()
        bucket.bring_lydia_beside_it()
        bucket.swing_past_lydia()
        bucket.expect_stays_outside_lydia()


def presses_against_lydia(ctx, player):
    with lydia_and_bucket(ctx, player) as bucket:
        bucket.lift_to_chest_height()
        bucket.carry_about()
        bucket.bring_lydia_beside_it()
        bucket.swing_into_lydia()
        bucket.hold_against_lydia()
        bucket.expect_stays_outside_lydia()
