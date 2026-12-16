"""The guest refuses a guard's arrest while the host watches from farther off. The guard turns on the whole party and
goes for the guest first, the nearest player. Nobody is sent to jail.
"""
from ...actions.theft import guards_chest, unhurt_party


# hand-written: the guard must see both players, with the guest nearer, before the choice
NAME = "guest-guard-arrest-resist"
TAGS = ("crime", "items", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("party/who-the-player-is:R5", "features/dialogue:R8", "features/crime:R1", "party/the-partys:R6", "party/the-partys:R7", "party/which-player:R1")
TESTS = ("test_crime_evidence",)


def run(ctx):
    with unhurt_party(ctx), guards_chest(ctx, host_in_sight=True) as guard:
        guard.stock()
        guard.guest_steps_into_view()
        guard.host_watches_from(400)
        guard.guest_takes_all()
        guard.expect_party_charged()

        guard.expect_dialogue_on_both()
        guard.expect_guest_nearest()
        guard.guest_picks("resist")
        guard.expect_guard_fights_guest_first()
        guard.expect_guard_against_both()
        guard.expect_no_sentence()
