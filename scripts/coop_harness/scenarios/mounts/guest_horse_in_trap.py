"""The guest rides onto a bear trap the host laid ahead. The trap bites the horse once and both games show the wound."""
from ...actions.horse_trap import host_lays_bear_trap_ahead
from ...actions.horseback import party_horse


# recorded: 20261129-144642-guest-horse-in-trap.jsonl, 7 calls (scripts/check_scenarios.py)
# hand-written: a ray-checked path, so the horse always meets the trap
NAME = "guest-horse-in-trap"
TAGS = ("mounts", "scene", "traps")
FIXTURE = "scene"
REQUIREMENTS = ("general/own-game-first:R3", "general/once:R1", "general/same-on-every-game:R1")
TESTS = ("test_ride_evidence",)


def run(ctx):
    with party_horse(ctx) as horse:
        horse.board("guest")
        trap = host_lays_bear_trap_ahead(horse)
        trap.guest_rides_over()
        trap.expect_horse_hit_once()
        trap.expect_guest_shows_hit()
