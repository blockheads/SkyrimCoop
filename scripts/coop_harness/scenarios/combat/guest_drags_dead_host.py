"""A player drags a dead body and it ends in the same pose on both games. The guest pulls a wolf's, then each player
pulls the other's, who stays down while the party still fights."""
from ...actions.corpses import slain_player, slain_wolf


# recorded: 20261127-171830-guest-drags-dead-host.jsonl, 5 calls (scripts/check_scenarios.py)
# recorded: 20261121-192314-guest-drags-host-corpse.jsonl, 19 calls (scripts/check_scenarios.py)
# recorded: 20261127-171214-host-drags-dead-guest.jsonl, 5 calls (scripts/check_scenarios.py)
NAME = "guest-drags-dead-host"
TAGS = ("death", "physics")
FIXTURE = "baseline"
REQUIREMENTS = ("party/between-players:R6", "features/physics:R1", "general/close-enough:R1", "general/same-on-every-game:R4", "features/death:R1", "general/own-game-first:R3")
TESTS = ("test_magic_evidence",)


def run(ctx):
    with slain_wolf(ctx) as wolf:
        wolf.expect_lies_the_same()
        wolf.drag_back()
        wolf.expect_lies_the_same()
        wolf.expect_owner_body_moved()
    for victim, dragger in (("host", "guest"), ("guest", "host")):
        with slain_player(ctx, victim=victim, killer=dragger) as body:
            body.drag_back_and_compare()
            body.expect_stays_down()
