"""Whoever kills it, a body falls and comes to rest the same on both games, bone by bone: a wolf, a bandit, the other
player. Lydia, pushed over from the front and from behind, goes down and gets up the same.
"""
from ...actions.ragdolls import bandit, bandit_on_slope, companions_aside, lydia, other_player, wolf
from ...registry import Round


# recorded: 20261123-211025-frozen-npc-dies-as-host.jsonl, 11 calls (scripts/check_scenarios.py)
NAME = "ragdoll-lies-as-host"
TAGS = ("death", "gate", "harness", "matrix", "physics")
FIXTURE = "baseline"
REQUIREMENTS = ("features/physics:R1", "general/close-enough:R1", "general/same-on-every-game:R1", "general/same-on-every-game:R4", "features/physics:E8", "general/close-enough:R2")
TESTS = ("test_body_evidence",)


def run(ctx):
    for killer in ("host", "guest"):
        for wounded in (wolf, bandit, other_player):
            with wounded(ctx, killer) as victim:
                dies_the_same(victim)
    with lydia(ctx) as npc:
        for side in ("front", "back", "front"):
            goes_down_and_gets_up_the_same(npc, side)


def hillside(ctx):
    """A bandit dies on a slope outside Helgen. It falls, and lies the same on both games."""
    with companions_aside(ctx):
        for killer in ("host", "guest"):
            with bandit_on_slope(ctx, killer) as victim:
                dies_the_same(victim)


def dies_the_same(victim):
    with victim.recorded():
        victim.struck_down()
        victim.expect_dead_on_both_games()
        victim.expect_lies_the_same()
    victim.expect_fell_the_same()


def goes_down_and_gets_up_the_same(npc, side):
    npc.turn_to_host(side)
    with npc.recorded():
        npc.host_pushes()
        npc.expect_goes_down_and_gets_up()
    npc.expect_fell_and_rose_the_same()


ROUNDS = (Round("ragdoll-lies-as-host-hillside", hillside, "saved-story", save="LateOutsideHelgen"),)
