"""Wilhelm goes from the host's game and comes back. The guest's copy of him wears one of two equal outfit pieces, and
neither game frees the list behind them twice, which once crashed the guest."""
from ...actions.held_copies import (
    expect_nothing_freed_twice,
    heap_watched,
    host_brings_him_back,
    host_takes_him_away,
    party_visits_vilemyr_inn,
    wilhelm_is_forced_into_his_outfit,
)


# recorded: 20261122-130050-held-copy-shown-again-frees-no-list-twice.jsonl, 10 calls (scripts/check_scenarios.py)
# hand-written: the disable and enable. The recorded host load no longer enables a held copy.
NAME = "held_copy_shown_again_frees_no_list_twice"
TAGS = ("copies", "equipment", "matrix")
FIXTURE = "baseline"
REQUIREMENTS = ("features/items:E10",)
TESTS = ("test_v1_evidence",)


def run(ctx):
    with heap_watched(ctx):
        party_visits_vilemyr_inn(ctx)
        wilhelm_is_forced_into_his_outfit(ctx)
        host_takes_him_away(ctx)
        host_brings_him_back(ctx)
        expect_nothing_freed_twice(ctx)
