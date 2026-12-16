"""Lydia comes along when the guest leads the party out of the inn, and still follows the guest there."""
from ...actions.followers import guest_leads_party_outside, lydia_follows_guest
from ...common import INN


# hand-written: the follower has to come through a real load door with the party
NAME = "follower-travels-with-anchor"
TAGS = ("dialogue", "followers", "npc")
FIXTURE = "baseline"
REQUIREMENTS = ("features/followers:R4",)
TESTS = ("test_native_followers", "test_actor_evidence")


def run(ctx):
    with lydia_follows_guest(ctx, cell=INN) as lydia:
        lydia.expect_follows("guest")
        guest_leads_party_outside(ctx)
        lydia.expect_arrived_with_party()
        lydia.expect_follows("guest")
        lydia.expect_still_recruited()
