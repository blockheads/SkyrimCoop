"""Both players press Activate on one free horse in the same frame. The host rides and the guest can walk away."""
from ...actions.horse_race import race_for_horse


# recorded: 20261117-084441-two-players-race-for-horse.jsonl, 16 calls (scripts/check_scenarios.py)
# hand-written: schedule both edges of Activate and follow the losing rider on both screens
NAME = "two-players-race-for-horse"
TAGS = ("movement", "ownership", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("general/own-game-first:R4", "general/own-game-first:E6", "features/mounts:R1")
TESTS = ("test_ride_evidence",)


def run(ctx):
    with race_for_horse(ctx) as race:
        with race.over_the_internet():
            race.both_press_activate()
            race.expect_guest_refused()
        race.expect_host_rides()
        race.expect_guest_on_its_feet()

        race.guest_backs_away()
        race.expect_host_rides()
        race.expect_horse_is_hosts()

        race.host_gets_off()
        race.expect_horse_free()
