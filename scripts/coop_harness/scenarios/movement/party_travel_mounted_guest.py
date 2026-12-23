"""The host fast travels while the guest is riding. The horse arrives beside the guest on both games."""
from ...actions.horseback import horse_for_guest


# hand-written: follow one horse across the trip, whether Skyrim leaves its rider mounted or on foot
NAME = "party-travel-mounted-guest"
TAGS = ("cells", "movement", "spawn", "travel")
FIXTURE = "baseline"
REQUIREMENTS = ("features/mounts:R4",)
TESTS = ("test_ride_evidence",)


def run(ctx):
    with horse_for_guest(ctx) as ride:
        ride.board()
        ride.host_fast_travels()
        ride.expect_horse_beside_rider()
        ride.dismount()
