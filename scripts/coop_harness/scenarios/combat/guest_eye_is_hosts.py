"""The guest punches Andurs while the host stands far behind him. The guest's stealth eye opens fully, as the host's
people see the guest, and the host works out the same."""
from ...actions.party_aggro import andurs_beside_guest, expect_guest_eye_open


# recorded: 20261121-121143-guest-eye-is-hosts.jsonl, 9 calls (scripts/check_scenarios.py)
NAME = "guest-eye-is-hosts"
TAGS = ("combat", "stealth")
FIXTURE = "baseline"
REQUIREMENTS = ("features/stealth:R2",)
TESTS = ("test_magic_evidence",)


def run(ctx):
    with andurs_beside_guest(ctx) as andurs:
        andurs.struck_by("guest", swings=3)
        expect_guest_eye_open(ctx)
