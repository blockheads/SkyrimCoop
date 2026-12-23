"""Both players ride one horse across the Whiterun plains. The host drives first, then the guest drives over a cell
border, and both games show the same riders, horse and steering.

Every frame is checked as they get on, ride and get off: nobody jumps, floats or stops animating.
"""
# hand-written: observe the actual single slot, each native installation and the copy's rendered gait.
from ...actions.native_mounts import PAST_THE_ROCK, PLAINS, plains_horse, riverbank_horse
from ...registry import Round


# recorded: 20261117-175049-party-shares-a-horse.jsonl, 32 calls (scripts/check_scenarios.py)
NAME = "native-mounts"
TAGS = ("cells", "gate", "mounts", "movement", "ownership", "spawn")
FIXTURE = "loaded"
CELL = PLAINS
REQUIREMENTS = ("features/mounts:R1", "features/mounts:R2", "features/mounts:R3", "general/same-on-every-game:R4", "general/close-enough:R6", "general/close-enough:R2")
TESTS = ("test_native_mounts", "test_ride_evidence")


def run(ctx):
    with plains_horse(ctx) as ride:
        host_drives_the_guest(ride)
        both_get_on(ride, driver="guest", passenger="host")

        ride.face_border("guest")
        with ride.driving("guest"):
            ride.drive_across_border("guest")
            ride.expect_stopped("guest")
        ride.expect_border_crossed()
        ride.expect_same_horse()

        guest_gets_off_with_the_host_aboard(ride)


def bank(ctx):
    """Both players drive the horse over a rock and down the riverbank at Riverwood. The horse climbs and stands at the
    same height on both games."""
    with riverbank_horse(ctx) as ride:
        host_drives_the_guest(ride)
        both_get_on(ride, driver="guest", passenger="host")
        ride.face("guest", PAST_THE_ROCK)
        ride_straight(ride, "guest")


def host_drives_the_guest(ride):
    ride.expect_free()
    both_get_on(ride, driver="host", passenger="guest")
    ride_straight(ride, "host")

    with ride.getting_off("guest"):
        ride.press_activate("guest")
        ride.expect_passenger_off("guest")
    ride.walk_clear("guest")
    ride.expect_clear("guest")

    with ride.getting_off("host"):
        ride.press_activate("host")
        ride.expect_everyone_off()
        ride.expect_horse_animates()
    ride.expect_returned_to_host()


def both_get_on(ride, *, driver, passenger):
    with ride.getting_on(driver):
        ride.press_activate(driver)
        ride.expect_driver(driver)
    ride.expect_games_agree(driver)

    with ride.getting_on(passenger):
        ride.press_activate(passenger)
        ride.expect_passenger(passenger)


def ride_straight(ride, driver):
    with ride.driving(driver):
        ride.drive(driver)
        ride.expect_stopped(driver)
    ride.expect_same_horse()


def guest_gets_off_with_the_host_aboard(ride):
    with ride.getting_off("guest"):
        ride.press_activate("guest")
        ride.turn_to_saddle("guest")
        ride.expect_everyone_off()
        ride.look_at_host()
        ride.expect_horse_animates()
    ride.expect_returned_to_host()

    ride.walk_clear("host")
    ride.expect_clear("host")
    ride.look_at_host()
    ride.expect_both_clear()


ROUNDS = (Round("native-mounts-bank", bank, "loaded", cell="Riverwood"),)
