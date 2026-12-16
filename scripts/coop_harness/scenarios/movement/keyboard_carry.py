"""The guest carries a tankard across the inn and the host sees it go along in the guest's hand. The host cannot grab it
from there by holding Activate, but a tap takes it into the host's own bag.
"""
from ...actions.carry import tankard_in_the_inn


# hand-written: the grab, the walk and the tap are real key presses, timed against the other player's
NAME = "keyboard-carry"
TAGS = ("inventory", "movement", "objects", "physics")
FIXTURE = "loaded"
CELL = "RiverwoodSleepingGiantInn"
REQUIREMENTS = ("features/physics:R1", "features/physics:R2", "general/own-game-first:R4", "general/close-enough:R6", "features/animation:R4", "general/own-game-first:R5")
TESTS = ("test_carry_evidence",)


def run(ctx):
    tankard = tankard_in_the_inn(ctx)
    tankard.guest_grabs()
    tankard.expect_guest_holds()

    tankard.guest_walks_backward()
    tankard.expect_host_sees_guest_walk()
    tankard.guest_turns()
    tankard.expect_moved_with_guest()

    tankard.host_holds_activate_on_it()
    tankard.expect_still_with_guest()
    tankard.host_taps_activate_on_it()
    tankard.expect_only_host_has_it()
