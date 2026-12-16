"""Loose things move as they do in Skyrim alone, whichever player walks into them, carries one through them or drops one
on them, and both games leave each in the same place.
"""
from ...actions.vanilla_physics import vanilla_lane


# recorded: 20261115-110013-guest-push-mixed-like-vanilla.jsonl, 2 calls (scripts/check_scenarios.py)
# recorded: 20261122-151458-guest_drops_on_bottles_like_vanilla.jsonl, 2 calls (scripts/check_scenarios.py)
# recorded: 20261122-151101-guest_drops_wheel_on_wheels_like_vanilla.jsonl, 2 calls (scripts/check_scenarios.py)
# recorded: 20261116-203600-guest_pile_release_falls.jsonl, 2 calls (scripts/check_scenarios.py)
# recorded: 20261115-110030-host-push-mixed-like-vanilla.jsonl, 2 calls (scripts/check_scenarios.py)
# recorded: 20261115-111022-guest-carries-into-pile-like-vanilla.jsonl, 2 calls (scripts/check_scenarios.py)
# recorded: 20261115-105909-guest-tavern-like-vanilla.jsonl, 2 calls (scripts/check_scenarios.py)
# recorded: 20261122-151149-guest_drops_on_pile_like_vanilla.jsonl, 2 calls (scripts/check_scenarios.py)
# recorded: 20261115-111057-host-carries-into-pile-like-vanilla.jsonl, 2 calls (scripts/check_scenarios.py)
# recorded: 20261115-105945-host-tavern-like-vanilla.jsonl, 2 calls (scripts/check_scenarios.py)
NAME = "guest-push-mixed-like-vanilla"
TAGS = ("matrix", "mover", "physics")
FIXTURE = "baseline"
REQUIREMENTS = ("features/physics:E5", "general/own-game-first:R3", "general/close-enough:R1", "general/close-enough:R2", "general/same-on-every-game:R1", "features/physics:E1", "general/own-game-first:R5")
TESTS = ("test_collision_evidence",)

MOVES = ("walks into a line", "walks through a tavern floor", "carries a bucket into a pile", "drops a bucket on a pile",
         "drops a cabbage on bottles", "drops a wheel on wheels", "lets a wheel go over its stack")


def run(ctx):
    with vanilla_lane(ctx) as lane:
        for move in MOVES:
            for player in ("guest", "host"):
                lane.expect_like_vanilla(player, move)
