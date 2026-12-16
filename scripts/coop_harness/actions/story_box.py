"""The Standing Stones' question, shown to the party by a quest script."""
from .pickup import PLAYERS
from .story import wait_for_answer
from ..checks import inventory, story
from ..common import STONE_CANCEL, STONE_MESSAGE
from ..evidence import check, until


def stone_question(ctx):
    """No question is open on either game, and the host's player can answer one."""
    question = StoneQuestion(ctx)
    question.expect_closed(setup=True)
    return question


class StoneQuestion:
    def __init__(self, ctx):
        self.ctx, self.call = ctx, None
        self.chooser = check(ctx, "the host can answer", ctx.player_command("host", {"cmd": "status"}).get("player_id"),
                             lambda player: inventory.equals(player, 1, "host player id"), setup=True)

    def boxes(self):
        return {who: self.ctx.player_command(who, {"cmd": "question"}) for who in PLAYERS}

    def story_asks(self):
        # Nine numbers fill the message's text, as the stone's own script passes them.
        self.call = self.ctx.player_command("host", {
            "cmd": "papyrus_call", "class": "Message", "function": "Show", "self": STONE_MESSAGE,
            "args": [0.0] * 9}).get("id")

    def expect_both_read_it(self):
        until(self.ctx, "both games show the stone's question awaiting the host", self.boxes,
              lambda row: story.stone_question(row, self.chooser, STONE_CANCEL), 10)

    def host_cancels(self):
        self.ctx.presses_box_button("host", STONE_CANCEL)

    def expect_closed(self, *, setup=False):
        until(self.ctx, "no question is open on either game", self.boxes, story.questions_clear, 10, setup=setup)

    def expect_story_hears_cancel(self):
        answer = wait_for_answer(self.ctx, "host", self.call, "the stone's question")
        check(self.ctx, "the script received Cancel", answer, lambda value: story.answer(value, STONE_CANCEL))
