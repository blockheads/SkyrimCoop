"""The guest punches Lydia until she fights back. She goes for the guest, and she is the enemy of the host standing far
away too. Both players are in the fight."""
from ...actions.party_aggro import expect_party_in_combat, lydia_beside_guest


# recorded: 20261117-081523-guest-angers-ally.jsonl, 11 calls (scripts/check_scenarios.py)
# hand-written: her combat target is the guest's character, from client-angers-host-ally (merged here)
NAME = "guest-angers-ally-party-enemy"
TAGS = ("combat", "party-aggro")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R7", "features/combat:R1")
TESTS = ("test_magic_evidence",)


def run(ctx):
    with lydia_beside_guest(ctx) as lydia:
        lydia.struck_by("guest", swings=6)
        lydia.expect_targets("guest")
        lydia.expect_enemy_of("guest")
        lydia.expect_enemy_of("host")
        expect_party_in_combat(ctx)
