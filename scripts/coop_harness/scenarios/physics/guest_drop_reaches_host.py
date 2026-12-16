"""One player drops an enchanted, tempered and renamed sword and the other picks it up, both ways round.

Each world shows one sword, resting in the same place, and only the player who picks it up ends with it. A placed item
goes to its taker the same way.
"""
from ...actions.dropped_sword import enchanted_sword
from ...actions.pickup import PLACED_TANKARD, placed_stack
from ...registry import Round


# hand-written: follow one named sword through both bags, both worlds and the host's record
NAME = "guest-drop-reaches-host"
TAGS = ("gate", "inventory", "objects", "physics")
FIXTURE = "baseline"
REQUIREMENTS = ("features/items:R2", "general/same-on-every-game:R1", "general/once:R1", "general/close-enough:R1", "general/own-game-first:R3", "party/each-players-own:R3")
TESTS = ("test_item_evidence",)


def run(ctx):
    sword_changes_hands(ctx, dropper="guest", taker="host")
    sword_changes_hands(ctx, dropper="host", taker="guest")


def sword_changes_hands(ctx, *, dropper, taker):
    with enchanted_sword(ctx, carried_by=dropper) as sword:
        sword.drop()
        sword.expect_carried_by(None)
        sword.expect_one_in_each_world()
        sword.expect_rests_in_the_same_place()

        sword.pick_up(taker)
        sword.expect_carried_by(taker)
        sword.expect_gone_from_both_worlds()


def placed_pickup(ctx, *, ref=PLACED_TANKARD, taker="guest", quantity=1):
    """A placed item leaves both worlds and only the player who takes it gains it."""
    stack = placed_stack(ctx, ref, quantity)
    stack.pick_up(taker)
    stack.expect_only_gained_by(taker)


ROUNDS = (Round("placed-pickup", placed_pickup, "loaded", cell="FortGreenwall01",
                example_args="--object 000F83CC --taker guest"),)
