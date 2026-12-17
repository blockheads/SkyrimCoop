"""Each player fast travels from Chillfurrow Farm to Riverwood once. The other arrives too, and the trip's hours pass once on
both clocks."""
from ...actions.routes import party_trip


# hand-written: compare both calendars after the same trip led by each player
NAME = "party-fast-travels"
TAGS = ("cells", "gate", "spawn", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/travel:R1", "features/time:R1", "general/once:R1", "general/same-on-every-game:R4")
TESTS = ("test_travel_evidence",)


def run(ctx):
    with party_trip(ctx) as trip:
        for leader in ("host", "guest"):
            # No predators live here: the map refuses the whole party's trip while one player fights.
            trip.go_to("Chillfurrow Farm", "cow Tamriel 6 -3")
            trip.fast_travel_to_riverwood(leader)
            trip.expect_shown_on_arrival(leader)
            trip.expect_hours_pass(leader)
        trip.expect_equal_hours()
