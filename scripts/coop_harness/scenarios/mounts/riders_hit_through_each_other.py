"""The host swings its sword from a horse it shares with the guest. The blows land on the wolf beside them.

The guest takes no damage, never flinches on either screen and is in no kill move, even at 3 health."""
from ...actions.horseback import party_horse
from ...actions.saddle_fight import wolf_beside_riders


# recorded: 20261128-011026-riders-hit-through-each-other.jsonl, 35 calls (scripts/check_scenarios.py)
# hand-written: follow the passenger's health and both of its graphs through every swing
NAME = "riders-hit-through-each-other"
TAGS = ("combat", "mounts", "scene")
FIXTURE = "scene"
REQUIREMENTS = ("party/between-players:R2",)
TESTS = ("test_ride_evidence",)


def run(ctx):
    with party_horse(ctx) as horse:
        horse.board("host")
        horse.board("guest")
        with wolf_beside_riders(horse) as fight:
            with fight.guest_untouched():
                fight.host_swings(4)
            fight.expect_wolf_hurt()

            fight.leave_guest_nearly_dead()
            with fight.guest_untouched():
                fight.host_swings(3)
            fight.expect_guest_alive()
