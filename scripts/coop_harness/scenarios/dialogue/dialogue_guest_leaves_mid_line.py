"""The guest leaves in the middle of an NPC's answer, and the NPC finishes it without a second voice over the first.

It leaves the session while Andurs speaks, alone with him and then with the host there too. With Lucan it only
leaves the conversation, twice, and can still return the golden claw.
"""
from ...actions.claw_talk import lucan_awaits_claw
from ...actions.party_dialogue import ANDURS, LONG_ANSWER, conversation


# recorded: 20261124-000014-dialogue-guest-leaves-mid-line.jsonl, 20 calls (scripts/check_scenarios.py); edited: the
# second leave's failed join dropped (the host cannot save with its menu open), the party joined again after its menu closes
NAME = "dialogue-guest-leaves-mid-line"
TAGS = ("dialogue", "dialogue-stress", "join", "quests")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R4", "features/dialogue:R5", "general/once:R2", "general/once:R4", "features/dialogue:R1", "party/the-partys:R1")
TESTS = ("test_native_followers", "test_dialogue_drives", "test_dialogue_evidence")


def run(ctx):
    with conversation(ctx, ANDURS, host_gap=200) as andurs:
        guest_leaves_session_alone(andurs)
        guest_leaves_session_with_host_talking(andurs)
    with lucan_awaits_claw(ctx) as lucan:
        guest_interrupts_lucan_twice(lucan)


def guest_leaves_session_alone(andurs):
    andurs.enter("guest")
    andurs.move_highlight("guest", LONG_ANSWER)
    andurs.pick("guest")
    andurs.guest_leaves_session_mid_line()
    andurs.guest_rejoins()
    andurs.expect_no_overlapping_lines()


def guest_leaves_session_with_host_talking(andurs):
    andurs.enter("host")
    andurs.guest_returns_to_speaker()
    andurs.enter("guest")
    andurs.move_highlight("host", LONG_ANSWER)
    andurs.pick("host")
    andurs.guest_leaves_session_mid_line()
    andurs.expect_no_overlapping_lines()
    andurs.leave("host")
    andurs.guest_rejoins()


def guest_interrupts_lucan_twice(lucan):
    lucan.guest.talks()
    lucan.host.talks()
    lucan.guest_asks_about_trouble()
    lucan.guest_leaves_and_returns()
    lucan.guest_leaves_and_returns()
    lucan.expect_lines_voiced_once()
    lucan.guest_returns_claw()
    lucan.expect_claw_handed_in()
    lucan.expect_quest_advanced()
