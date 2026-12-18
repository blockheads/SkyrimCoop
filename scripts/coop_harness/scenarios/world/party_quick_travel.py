"""The guest walks out of the inn and the host's game hangs as it arrives. The guest walks straight back in. The party
ends together in the inn and stays there."""
from ...actions.routes import party_trip
from ...common import INN


# hand-written: the host's process has to stop between the guest's two doors
NAME = "party-quick-travel"
TAGS = ("cells", "objects", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("features/travel:R1",)
TESTS = ("test_travel_evidence",)


def run(ctx):
    with party_trip(ctx, start=INN) as trip:
        trip.guest_takes_the_door_out()
        with trip.host_stalled():
            trip.expect_guest_outside()
        trip.guest_goes_back_in()
        trip.expect_together_in_inn()
        trip.expect_party_stays(seconds=5)
