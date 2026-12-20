"""A Companions job points at a place in a mine nobody has visited. Both games load it, and the host can load it again
after the job let it go. Both journals name the pelt to collect and the count, also after the party loads."""
from ...actions.quest_references import companions_job


# hand-written: the engine has to forget the reference while its saved note of the job remains
NAME = "stale-alias-reference-loads"
TAGS = ("matrix", "quest", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/world:E11", "party/the-partys:R1", "general/same-on-every-game:R2")
TESTS = ("test_story_evidence",)


def run(ctx):
    with companions_job(ctx) as target:
        target.job_takes_it()
        target.expect_loaded_on_both()

        target.job_drops_it()
        target.job_takes_it()
        target.expect_loaded_on_both()

        target.host_takes_a_pelt()
        target.host_loads_the_party()
