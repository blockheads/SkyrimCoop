"""The guest kills one of the host's wolves with a sword. Its first hit shows on both games and on its own HUD, the host
credits the guest with the kill, and only the guest's One-Handed improves."""
from ...actions.fights import OneHanded, wolf_facing_guest


# hand-written: the first hit, the kill and both players' skill are read around the same swings
NAME = "client-melee-kill-credit"
TAGS = ("combat",)
FIXTURE = "baseline"
REQUIREMENTS = ("general/own-game-first:R3", "features/combat:R2", "party/each-players-own:R5", "general/same-on-every-game:R1")
TESTS = ("test_combat_evidence",)


def run(ctx):
    with wolf_facing_guest(ctx) as wolf:
        skill = OneHanded(ctx)
        wolf.guest_strikes()
        wolf.expect_hit_shown()

        wolf.guest_fights_to_the_end()
        wolf.expect_killed_by_guest()
        wolf.expect_same_resting_place()
        skill.expect_only_guest_learns()
