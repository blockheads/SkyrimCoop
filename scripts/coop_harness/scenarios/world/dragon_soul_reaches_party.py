"""The host and then the guest kill a dragon. Both players see its soul absorbed each time and each gains one."""
from ...actions.dragon_souls import grounded_dragon


# hand-written: the streams of light last moments and have to be collected while the souls arrive
NAME = "dragon-soul-reaches-party"
TAGS = ("dragonborn", "scripts", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R3", "party/who-the-player-is:R2", "general/once:R1", "general/same-on-every-game:R2")
TESTS = ("test_story_evidence",)


def run(ctx):
    for killer in ("host", "guest"):
        with grounded_dragon(ctx, killer) as beast:
            beast.is_killed()
            beast.expect_soul_for_both()
