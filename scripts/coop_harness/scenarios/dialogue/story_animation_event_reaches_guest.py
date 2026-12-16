"""A quest on the host knocks the guest's character to its knees and helps it up. The host stays standing."""
from ...actions.cutscenes import expect_knocked_down, guest_in_a_story


# hand-written: no quest in reach sends this animation to the guest alone
NAME = "story-animation-event-reaches-guest"
TAGS = ("cutscenes", "scripts")
FIXTURE = "baseline"
REQUIREMENTS = ("party/who-the-player-is:R6",)
TESTS = ("test_story_evidence",)


def run(ctx):
    with guest_in_a_story(ctx) as guest:
        guest.falls()
        expect_knocked_down(ctx, "guest")
        guest.gets_up()
        expect_knocked_down(ctx)
