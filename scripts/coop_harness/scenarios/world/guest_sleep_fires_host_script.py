"""A wait rests nobody. A sleep by either player lasts until the same morning on both games, heals the sleeper and
leaves both players rested."""
from ...actions.rest import rested_bonuses, riverwood_inn


# hand-written: compare a wait with a real bed and read each player's own rested bonus
NAME = "guest-sleep-fires-host-script"
TAGS = ("quests", "scripts", "wait", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("party/who-the-player-is:R1", "features/time:R1", "features/time:E2", "general/once:R1", "general/same-on-every-game:R4")
TESTS = ("test_world_evidence",)


def run(ctx):
    with rested_bonuses(ctx) as bonuses, riverwood_inn(ctx) as rest:
        rest.begin_wait("guest", hours=1)
        rest.expect_over(seconds=15)
        bonuses.expect_none()

        sleeps_past_midnight(rest, bonuses, sleeper="guest")
        bonuses.clear()
        sleeps_past_midnight(rest, bonuses, sleeper="host")


def sleeps_past_midnight(rest, bonuses, *, sleeper):
    rest.hurt(sleeper)
    rest.set_evening()
    rest.begin_sleep(sleeper, hours=4)
    rest.expect_over()
    rest.expect_next_morning()
    rest.expect_healed(sleeper)
    bonuses.expect_both_rested()
