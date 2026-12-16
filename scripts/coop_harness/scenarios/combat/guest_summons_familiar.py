"""The guest conjures a familiar. Both games show the same spectral wolf under the guest's command, and the host runs it.
The host then saves and loads with it out: the summon ends and the guest's hand is free again."""
from ...actions.familiar import conjured_familiar


# recorded: 20261121-011548-guest-summons-familiar.jsonl, 6 calls, the commander's check and the players' names added (PR #88 review) (scripts/check_scenarios.py)
# hand-written: the save has to hold a guest record from after the cast
NAME = "guest-summons-familiar"
TAGS = ("join", "magic", "save", "session", "summon")
FIXTURE = "baseline"
REQUIREMENTS = ("features/magic:R2", "party/each-players-own:R7", "general/same-on-every-game:R1", "general/same-on-every-game:R3", "features/session:R3")
TESTS = ("test_join_evidence",)


def run(ctx):
    with conjured_familiar(ctx) as familiar:
        familiar.guest_casts()
        familiar.expect_same_on_both_games()
        familiar.expect_guest_commands_it()
        familiar.expect_only_host_runs_it()

        familiar.host_saves_and_loads()
        familiar.expect_ended()
