"""Both menus list a line only one player can say, and only that player can pick it, by keys or by mouse.

Another player's pick says nothing and tells that player why. Both lists stay usable, and the right player then picks.
"""
from ...actions.claw_talk import lucan_awaits_claw
from ...actions.spoken_lines import onmund_and_a_breton_guest
from ...common import LUCAN_TROUBLE_TOPIC, ONMUND_FEW_NORDS, ONMUND_NOT_A_NORD


# hand-written: the players' races and bags decide whose line it is, and both are set before the conversation
NAME = "dialogue-question-answered-by-who-can"
TAGS = ("dialogue", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("features/dialogue:R4", "features/dialogue:R3", "general/own-game-first:R2", "general/own-game-first:R5", "features/dialogue:R5")
TESTS = ("test_dialogue_evidence", "test_dialogue_drives")


def run(ctx):
    only_the_breton_answers_onmund(ctx)
    only_the_claw_holder_answers_lucan(ctx)


def only_the_breton_answers_onmund(ctx):
    with onmund_and_a_breton_guest(ctx) as onmund:
        onmund.guest.talks()
        onmund.host.talks()
        onmund.guest.picks(ONMUND_FEW_NORDS)
        answer = onmund.expect_answer_named_for_guest()

        with onmund.expect_refused(onmund.host):
            onmund.host.picks(ONMUND_NOT_A_NORD)

        onmund.guest.picks(ONMUND_NOT_A_NORD)
        onmund.expect_says(answer)
        onmund.expect_still_talking()


def only_the_claw_holder_answers_lucan(ctx):
    with lucan_awaits_claw(ctx) as lucan:
        lucan.guest.talks()
        lucan.host.talks()
        lucan.guest.picks(LUCAN_TROUBLE_TOPIC)
        found, empty_handed = lucan.expect_both_answers()

        with lucan.expect_refused(lucan.guest):
            lucan.guest.clicks(empty_handed)
        lucan.expect_guest_keeps_claw()

        step = lucan.step()
        lucan.guest.sweeps_mouse(last=empty_handed)
        lucan.guest.clicks_and_says(found)
        lucan.expect_says_for_guest(found, step)
        lucan.expect_claw_handed_in()
        lucan.expect_line_ends()
