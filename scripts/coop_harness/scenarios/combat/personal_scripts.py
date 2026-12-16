"""Vampirism is the guest's own. It turns while the host stays mortal, leaves, starts its game again and comes back as the
same vampire with its hunger still counting. Falion's cure makes it mortal again."""
from ...actions.personal_scripts import falion_cures, mortal_guest


# hand-written: the disease and its hunger timer are Skyrim's own scripts, followed through a real leave,
# restart and rejoin
NAME = "personal-scripts"
TAGS = ("dragonborn", "join", "magic", "save", "scripts", "session")
FIXTURE = "loaded"
CELL = "RiverwoodSleepingGiantInn"
REQUIREMENTS = ("party/each-players-own:R6", "party/each-players-own:R9", "party/the-partys:R2", "features/session:R2", "features/session:R4")
TESTS = ("test_story_evidence", "test_vampire_lord")


def run(ctx):
    guest = mortal_guest(ctx)
    guest.first_visit()
    guest.expect_host_sees_mortal()
    guest_turns_and_host_stays_mortal(guest)
    guest_returns_as_the_same_vampire(guest)

    falion_cures(ctx)
    guest.expect_cured()
    guest.expect_saved_at_stage(0)
    guest.expect_host_sees_mortal()
    guest.expect_host_still_mortal()


def guest_turns_and_host_stays_mortal(guest):
    guest.catches_disease()
    guest.turns_vampire()
    guest.expect_host_sees_vampire()
    guest.expect_saved_at_stage(1)
    guest.expect_host_still_mortal()


def guest_returns_as_the_same_vampire(guest):
    guest.leaves()
    guest.starts_game_again()
    guest.returns_as_kept_character()
    guest.expect_same_vampire()
    guest.expect_host_sees_vampire()
    guest.expect_host_still_mortal()
    guest.goes_hungry()
    guest.expect_saved_at_stage(2)
