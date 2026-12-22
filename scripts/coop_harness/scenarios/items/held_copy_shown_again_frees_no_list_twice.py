"""The party leaves Wilhelm's inn and the host loads a save. Wilhelm wears one of two equal outfit pieces, and neither
game frees the list behind them twice, which once crashed the guest."""
from ...actions.held_copies import (
    expect_nothing_freed_twice,
    heap_watched,
    host_loads_the_party,
    party_leaves_him_behind,
    party_visits_vilemyr_inn,
    wilhelm_is_forced_into_his_outfit,
)


# recorded: 20261122-130050-held-copy-shown-again-frees-no-list-twice.jsonl, 10 calls (scripts/check_scenarios.py)
NAME = "held_copy_shown_again_frees_no_list_twice"
TAGS = ("copies", "equipment", "matrix", "session")
FIXTURE = "baseline"
REQUIREMENTS = ("features/items:E10",)
TESTS = ("test_v1_evidence",)


def run(ctx):
    with heap_watched(ctx):
        party_visits_vilemyr_inn(ctx)
        wilhelm_is_forced_into_his_outfit(ctx)
        party_leaves_him_behind(ctx)
        host_loads_the_party(ctx)
        expect_nothing_freed_twice(ctx)
