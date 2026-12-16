"""Either player can point at Lucan while he leans on his counter."""
from ...actions.crosshairs import lucans_counter


# recorded: 20261108-224227-guest-crosshair-skips-leaning-npc.jsonl, 11 calls (scripts/check_scenarios.py)
NAME = "guest-crosshair-finds-leaning-npc"
TAGS = ("copies", "dialogue", "scene")
FIXTURE = "scene"
REQUIREMENTS = ("features/dialogue:R1", "general/same-on-every-game:R1")
TESTS = ("test_native_followers", "test_recorded_checks")


def run(ctx):
    with lucans_counter(ctx) as players:
        players.expect_lucan_leans()
        players.expect_finds_lucan("host")
        players.expect_finds_lucan("guest")
