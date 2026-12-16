"""The host walks ahead outdoors, into an area the guest has not loaded, and meets a wolf. When the guest catches up it
sees the same wolf, and the two games agree on it."""
from ...actions.riverwood_wolf import outdoor_walk


# recorded: 20261122-223204-host-ahead-npcs-reach-guest-2.jsonl, 25 calls (scripts/check_scenarios.py)
# The replay omits the exploratory reads and the strict 'all' checks. Reference 847DD is elsewhere
# on the guest, as explained in party-travel.md under Soft leash.
NAME = "host-ahead-npcs-reach-guest"
TAGS = ("own-checks", "recorded", "scene")
FIXTURE = "scene"
REQUIREMENTS = ("general/arriving-later:R1", "general/arriving-later:R5")
TESTS = ("test_actor_evidence",)


def run(ctx):
    with outdoor_walk(ctx) as walk:
        walk.host_goes_ahead()
        walk.expect_only_host_sees_a_wolf()

        walk.guest_goes_part_of_the_way()
        walk.guest_catches_up()
        walk.expect_guest_sees_the_same_wolf()
        walk.expect_wolf_agrees()
