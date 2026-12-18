"""The host talks to Lydia and the guest hears and reads the same greeting from her copy, to its end on both games.
The copy says only its owner's lines, each replayed, and runs no AI of its own.
"""
from ...actions.talks import speaker
from ...common import LYDIA


# hand-written: the copy's voice and subtitle are read while the line plays
NAME = "copy-ends-voice-line"
TAGS = ("ai", "dialogue")
FIXTURE = "baseline"
REQUIREMENTS = ("general/same-on-every-game:R1", "general/once:R2")
TESTS = ("test_dialogue_evidence", "test_dialogue_drives")


def run(ctx):
    with speaker(ctx, LYDIA) as lydia:
        lydia.mark_voices()
        lydia.host.stands_beside()
        lydia.host.activates()
        lydia.expect_heard_by_both()
        lydia.expect_same_subtitle()
        lydia.expect_line_ends()
        lydia.expect_copy_says_only_owner_lines()
