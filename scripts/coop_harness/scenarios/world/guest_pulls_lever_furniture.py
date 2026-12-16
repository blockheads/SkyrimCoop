"""The guest and then the host pull the pillar lever in Bleak Falls Barrow. Both players see it move once for each pull."""
from ...actions.bleak_falls import pillar_room, pull_lever


# recorded: 20261123-100853-guest-pulls-lever-furniture.jsonl, 6 calls (a stage before the handle was named left out; the pull's exact input and end event added by hand after the review) (scripts/check_scenarios.py)
NAME = "guest-pulls-lever-furniture"
TAGS = ("cells", "objects", "scene", "scripts")
FIXTURE = "scene"
REQUIREMENTS = ("party/who-the-player-is:R1", "general/once:R1", "general/same-on-every-game:R2", "features/world:E2")
TESTS = ("test_story_evidence",)


def run(ctx):
    with pillar_room(ctx):
        pull_lever(ctx, "guest")
        pull_lever(ctx, "host")
