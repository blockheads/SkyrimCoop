"""The guest steps onto the platform at Solitude's execution and walks off again. The guard the story sets on the guest
goes for the host beside him."""
from ...actions.party_aggro import (
    expect_party_in_combat, guest_steps_onto_platform, guest_walks_off_to_beirand, solitude_execution,
)


# recorded: 20261117-072435-solitude-platform-guard.jsonl, 17 calls (scripts/check_scenarios.py)
NAME = "guest-trips-platform-guard"
TAGS = ("combat", "scene")
FIXTURE = "scene"
REQUIREMENTS = ("party/who-the-player-is:R1", "party/the-partys:R7", "features/combat:R1")
TESTS = ("test_magic_evidence",)


def run(ctx):
    with solitude_execution(ctx) as guard:
        guard.approached_by("guest")
        guard.approached_by("host")
        guest_steps_onto_platform(ctx)
        guest_walks_off_to_beirand(ctx)
        guard.expect_targets("host", seconds=15)
        expect_party_in_combat(ctx)
