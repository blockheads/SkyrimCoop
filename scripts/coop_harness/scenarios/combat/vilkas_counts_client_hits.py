"""The guest spars with Vilkas for the Companions' trial. He counts three of the guest's hits and passes them."""
from ...actions.vilkas_trial import sparring_match


# hand-written: each real swing has to lower his health before the trial's own script can be judged
NAME = "vilkas-counts-client-hits"
TAGS = ("combat", "inventory", "quests", "scripts")
FIXTURE = "baseline"
REQUIREMENTS = ("party/who-the-player-is:R1", "general/once:R1")
TESTS = ("test_story_evidence",)


def run(ctx):
    with sparring_match(ctx) as trial:
        for _ in range(3):
            trial.guest_hits_vilkas()
            trial.expect_hit_counted()
        trial.expect_passed()
