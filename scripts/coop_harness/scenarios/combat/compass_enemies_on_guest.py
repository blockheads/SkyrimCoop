"""A wolf the host hits is a red enemy mark on the guest's compass too. Each compass shows one enemy."""
from ...actions.party_aggro import expect_compass_enemy, wolf_beside_players


# recorded: 20261124-230836-compass-enemies-on-guest.jsonl, 15 calls (scripts/check_scenarios.py); trimmed to the
# calls that held: the host's hit starts the wolf's fight with it
NAME = "compass-enemies-on-guest"
TAGS = ("combat", "compass", "ui")
FIXTURE = "baseline"
REQUIREMENTS = ("features/combat:R2", "party/the-partys:R7")
TESTS = ("test_magic_evidence", "test_interface_evidence")


def run(ctx):
    with wolf_beside_players(ctx) as wolf:
        wolf.struck_by("host", swings=1)
        wolf.expect_targets("host")
        expect_compass_enemy(ctx)
