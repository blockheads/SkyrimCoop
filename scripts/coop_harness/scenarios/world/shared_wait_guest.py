"""The guest waits four hours past midnight. Both games count down together, reach the same morning and age each
player's blessing by those hours once."""
from ...actions.blessings import blessed_players
from ...actions.rest import party_rest


# hand-written: follow both menus, calendars and blessing timers through one real wait
NAME = "shared-wait-guest"
TAGS = ("gate", "wait", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/time:R1", "general/once:R1", "general/same-on-every-game:R4")
TESTS = ("test_world_evidence", "test_actor_clock")


def run(ctx):
    with blessed_players(ctx) as blessings, party_rest(ctx) as rest:
        blessings.start_timing()
        blessings.guest_walks()
        blessings.expect_aged_with_play()

        rest.hurt("guest")
        rest.set_evening()
        blessings.start_timing()
        rest.begin_wait("guest", hours=4)
        blessings.expect_still_between_hours()
        rest.expect_over()
        rest.expect_next_morning()
        blessings.expect_aged_by_wait(hours=4)
        rest.expect_healed("guest")
