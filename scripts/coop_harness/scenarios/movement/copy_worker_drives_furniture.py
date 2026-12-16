"""Hod works Riverwood's sawmill on the host. On the guest's screen his copy drives the mill, and the log moves along
with the host's."""
from ...actions.furniture import riverwood_sawmill


# recorded: 20261122-114600-copy-worker-drives-furniture.jsonl, 5 calls (scripts/check_scenarios.py)
NAME = "copy-worker-drives-furniture"
TAGS = ("copies", "furniture", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("general/same-on-every-game:R1", "features/animation:E10")
TESTS = ("test_movement_evidence",)


def run(ctx):
    with riverwood_sawmill(ctx) as mill:
        mill.expect_hod_works()
        mill.expect_log_moves_on_both()
        mill.expect_logs_stay_together()
