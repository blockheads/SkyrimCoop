"""A quest asks the party a question. Both players read it, and the host's one answer closes it for everyone."""
from ...actions.story_box import stone_question


# hand-written: the script's own return value shows which button it received
NAME = "story-box-host-answers"
TAGS = ("scripts",)
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R10", "party/who-the-player-is:R7")
TESTS = ("test_story_evidence", "test_dialogue_drives")


def run(ctx):
    question = stone_question(ctx)
    question.story_asks()
    question.expect_both_read_it()
    question.host_cancels()
    question.expect_closed()
    question.expect_story_hears_cancel()
