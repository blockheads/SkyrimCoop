"""The guest talks to Lydia while the host looks around, walks off, joins her and leaves again.

The host is never moved, turned or held for it. The guest leaves by itself, from the list and in the middle of an
answer, and recruits her while the host stands by.
"""
from ...actions.dialogue_witness import lydia_in_riverwood
from ...actions.native_followers import FOLLOW, RECRUIT, WAIT


# hand-written: a turn by mouse, read on every frame sample, shows a host held in place. A recording keeps only its end
NAME = "dialogue-witness"
TAGS = ("dialogue", "movement", "spawn")
FIXTURE = "loaded"
CELL = "Riverwood"
REQUIREMENTS = ("features/dialogue:R1", "features/dialogue:R5", "features/followers:R2", "general/own-game-first:R2")
TESTS = ("test_dialogue_evidence", "test_dialogue_drives")


def run(ctx):
    with lydia_in_riverwood(ctx) as lydia:
        host_walks_off_while_the_guest_talks(lydia)
        host_joins_and_leaves_at_the_same_step(lydia)
        guest_leaves_from_the_list(lydia)
        guest_recruits_her(lydia)
        guest_leaves_during_an_answer(lydia)


def host_walks_off_while_the_guest_talks(lydia):
    lydia.host_faces_her()
    lydia.guest.activates()
    lydia.expect_started_by_guest_alone()
    lydia.host_turns_away()
    lydia.host_walks_away()
    lydia.expect_waits_for_guest()


def host_joins_and_leaves_at_the_same_step(lydia):
    lydia.host.activates()
    lydia.expect_both_talking()
    lydia.host.presses_tab()
    lydia.expect_only_guest_talking()


def guest_leaves_from_the_list(lydia):
    lydia.guest.presses_tab()
    lydia.expect_guest_out()


def guest_recruits_her(lydia):
    lydia.host.stands_beside()
    lydia.guest.talks()
    lydia.guest_picks(RECRUIT)
    lydia.expect_heard_by_both()
    lydia.expect_over()
    lydia.expect_follows_guest()


def guest_leaves_during_an_answer(lydia):
    lydia.guest.activates()
    lydia.guest_picks(WAIT)
    lydia.expect_heard_by_both()
    # Both of her Wait lines are goodbyes (flag 0x1): Advance (35285) shuts the menu after one.
    lydia.expect_over()
    lydia.expect_waits()

    lydia.guest.activates()
    lydia.guest_picks(FOLLOW)
    lydia.expect_heard_by_both()
    lydia.guest.leaves()
    lydia.expect_guest_out()
    lydia.expect_follows_again()
