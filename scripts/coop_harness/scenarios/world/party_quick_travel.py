"""The guest walks out of the inn and straight back in while the host's game hangs. The party ends together in the inn
and stays there."""
from ...actions.routes import party_trip
from ...common import INN


# hand-written: the host's process has to stop while the guest goes through both doors
NAME = "party-quick-travel"
TAGS = ("cells", "objects", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("features/travel:R1",)
TESTS = ("test_travel_evidence",)


def run(ctx):
    with party_trip(ctx, start=INN) as trip:
        with trip.host_stalled():
            trip.guest_goes_out_and_back_in()
        trip.expect_together_in_inn()
        trip.expect_party_stays(seconds=5)
