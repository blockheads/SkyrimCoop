"""The guest leaves Lucan's shop and comes back while he leans at his counter. His copy joins in where he is, and both
games then show him cross his arms twice with the same animations."""
from ...actions.lucan_counter import lucans_shop


# hand-written: the guest has to return during an idle that only Lucan starts, so the films decide when
NAME = "npc-counter-copy-falls-back-in"
TAGS = ("animation", "npc")
FIXTURE = "baseline"
REQUIREMENTS = ("general/arriving-later:R2", "features/animation:R3", "general/same-on-every-game:R1")
TESTS = ("test_actor_evidence",)


def run(ctx):
    with lucans_shop(ctx) as lucan:
        lucan.expect_at_counter_on_both_games()
        lucan.guest_leaves()
        lucan.expect_arms_crossed_while_alone()
        lucan.guest_rejoins()
        lucan.expect_copy_plays()

        with lucan.watched_from_the_front():
            lucan.expect_every_update_matches(seconds=5)
            lucan.expect_arms_crossed_twice()
            lucan.expect_same_clips_between_crossings()
