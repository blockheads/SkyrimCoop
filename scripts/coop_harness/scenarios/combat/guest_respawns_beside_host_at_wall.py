"""The host stands right beside an outer wall of the inn. The guest dies and comes back on the host's side of that wall,
on the floor."""
from ...actions.fallen import falling_player
from ...actions.inn_wall import expect_guest_on_hosts_side, expect_guest_stays_on_floor, host_stands_by_outer_wall


# hand-written: the spot is found by measuring the room, which no recorded step can repeat
NAME = "guest-respawns-beside-host-at-wall"
TAGS = ("combat", "death")
FIXTURE = "baseline"
REQUIREMENTS = ("features/respawn:R2",)
TESTS = ("test_combat_evidence",)


def run(ctx):
    host_stands_by_outer_wall(ctx)
    with falling_player(ctx, "guest") as guest:
        guest.is_killed()
        guest.expect_back()
        expect_guest_on_hosts_side(ctx)
        expect_guest_stays_on_floor(ctx)
