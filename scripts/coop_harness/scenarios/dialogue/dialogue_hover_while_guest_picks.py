"""Players in one conversation share its highlight, and a mouse moves only its own player's.

Keys move the highlight for everyone, a player who joins sees it, and the picker's own row is the one answered.
At an arrest the guest's mouse chooses the fine or jail for the party.
"""
from ...actions.arrest_repro import FINE, JAIL, ivarstead_theft
from ...actions.party_dialogue import ANDURS, HULDA, conversation
from ...actions.spoken_lines import unsaid_lines
from ...common import HULDA_COLLEGE_LINES
from ...registry import Round


# recorded: 20261109-110539-dialogue-hover-while-guest-picks.jsonl, 10 calls (scripts/check_scenarios.py); edited: the scene's stale frozen stage and reads dropped; expect_said_pressed added (a hover is its own menu's since 2026-11-17)
# recorded: 20261109-132529-dialogue-joiner-keeps-party-highlight.jsonl, 12 calls (scripts/check_scenarios.py); edited: the guest's opening and Hulda's magic line (before the recording), reads made checks, the say-once lines reset
# recorded: 20261116-225033-dialogue-resting-cursor-keeps-party-highlight-v2.jsonl, 19 calls (scripts/check_scenarios.py); edited: the session's earlier stages dropped; the guest's read is a wait
NAME = "dialogue-hover-while-guest-picks"
TAGS = ("crime", "dialogue", "together", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/dialogue:R4", "features/dialogue:R5", "features/dialogue:R1", "general/arriving-later:R2", "features/dialogue:R8", "features/crime:R1", "party/the-partys:R6", "features/crime:R2", "features/travel:R1")
TESTS = ("test_native_followers", "test_dialogue_drives", "test_dialogue_evidence", "test_crime_evidence")


def run(ctx):
    with unsaid_lines(ctx, HULDA_COLLEGE_LINES), conversation(ctx, HULDA) as hulda:
        joining_host_sees_the_highlight(hulda)
    with conversation(ctx, ANDURS) as andurs:
        andurs.enter("guest")
        andurs.enter("host")
        guest_mouse_leaves_the_host_alone(andurs)
        guest_keys_win_over_a_resting_mouse(andurs)
        guest_picks_while_the_host_hovers(andurs)
        andurs.expect_lists_agreed()


def joining_host_sees_the_highlight(hulda):
    hulda.enter("guest")
    hulda.let_speaker_finish()
    hulda.move_highlight("guest", 2)
    hulda.pick("guest")
    hulda.expect_one_line_said()
    hulda.move_highlight("guest", 0)
    hulda.enter("host")
    hulda.expect_highlight(host=0, guest=0)
    hulda.leave("host")
    hulda.move_highlight("guest", 2)
    hulda.enter("host")
    hulda.expect_highlight(host=2, guest=2)


def guest_mouse_leaves_the_host_alone(andurs):
    andurs.move_highlight("host", 0)
    andurs.expect_highlight(host=0, guest=0)
    for row in (1, 0, 2, 1, 0):
        andurs.hover("guest", row)
        andurs.expect_rendered("guest", row)
        andurs.expect_highlight_stays(30, host=0, guest=row)
    andurs.press_down("host")
    andurs.expect_highlight(host=1, guest=1)
    andurs.expect_highlight_stays(60, host=1, guest=1)


def guest_keys_win_over_a_resting_mouse(andurs):
    andurs.hover("host", 2)
    andurs.move_highlight("guest", 2)
    andurs.move_highlight("guest", 0)
    andurs.expect_highlight(host=0, guest=0)
    andurs.hover("host", 1)
    andurs.expect_highlight(host=1, guest=0)
    andurs.press_down("host")
    andurs.expect_highlight(host=2, guest=2)


def guest_picks_while_the_host_hovers(andurs):
    andurs.move_highlight("guest", 0)
    andurs.expect_highlight(host=0, guest=0)
    andurs.pick_during_sweep("guest", sweeper="host")
    andurs.expect_one_line_said()
    andurs.expect_picked_row_said()


def guest_clicks_the_fine(ctx):
    """The guest runs the mouse over the guard's choices and clicks the fine. The party leaves free."""
    with ivarstead_theft(ctx) as arrest:
        arrest.guest_steals_until_arrested()
        arrest.guest_clicks(FINE, sweep=True)
        arrest.expect_party_outside_jail()
        arrest.expect_bounty_cleared()
        arrest.expect_games_keep_drawing()


def guest_clicks_jail(ctx):
    """The guest clicks jail, and both players are jailed together."""
    with ivarstead_theft(ctx) as arrest:
        arrest.guest_steals_until_arrested()
        arrest.guest_clicks(JAIL)
        arrest.expect_party_jailed()
        arrest.expect_games_keep_drawing()


ROUNDS = (Round("dialogue-mouse-picks-fine", guest_clicks_the_fine, "baseline"),
          Round("dialogue-mouse-picks-jail", guest_clicks_jail, "baseline"))
