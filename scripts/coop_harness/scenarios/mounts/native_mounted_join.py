"""The host is already on a horse when it starts a session. The guest joins, finds the host in the saddle and rides
along. Then each gets off."""
# hand-written: follow a solo seat through the guest's transfer.
from ...actions.native_mounts import solo_horse


NAME = "native-mounted-join"
TAGS = ("join", "mounts")
FIXTURE = "loaded"
CELL = "Riverwood"
REQUIREMENTS = ("general/arriving-later:R2", "features/mounts:R1", "features/mounts:R2", "features/mounts:R3")
TESTS = ("test_native_mounts", "test_ride_evidence")


def run(ctx):
    horse = solo_horse(ctx)
    horse.board()
    horse.expect_seated()

    with horse.guest_joins() as ride:
        ride.expect_driver("host")
        with ride.getting_on("guest"):
            ride.press_activate("guest")
            ride.expect_passenger("guest")

        with ride.driving("host"):
            ride.drive("host")
            ride.expect_stopped("host")

        with ride.getting_off("guest"):
            ride.press_activate("guest")
            ride.expect_passenger_off("guest")
        with ride.getting_off("host"):
            ride.press_activate("host")
            ride.expect_everyone_off()
            ride.expect_horse_animates()
