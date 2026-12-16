"""Lydia follows the host while the guest she walks after is dead, and follows the guest again once it recovers."""
from ...actions.followers import expect_guest_recovers, guest_dies, lydia_follows_guest


# hand-written: whom a follower walks after is engine state that no player input shows
NAME = "follower-anchor-dies"
TAGS = ("dialogue", "followers", "npc")
FIXTURE = "baseline"
REQUIREMENTS = ("features/followers:R2", "features/followers:R3", "party/which-player:R3", "party/which-player:R4")
TESTS = ("test_native_followers", "test_actor_evidence")


def run(ctx):
    with lydia_follows_guest(ctx) as lydia:
        lydia.expect_follows("guest")
        guest_dies(ctx)
        lydia.expect_follows("host")
        expect_guest_recovers(ctx)
        lydia.expect_follows("guest")
