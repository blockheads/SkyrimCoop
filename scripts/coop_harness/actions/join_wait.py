"""A guest waits to join while the host talks, when its game cannot save."""
import html
from contextlib import contextmanager

from . import population, visit_exit
from .join import _begin_join, _observe_join, _pick_visible
from ..checks import visits
from ..common import ESCAPE_KEY, INN, TAB_KEY
from ..errors import cleanup
from ..evidence import check, until
from ..utilities import log


@contextmanager
def host_in_conversation(ctx):
    """The host hosts in the inn and talks to Orgnar until the end."""
    population.fresh(ctx, INN)
    visit_exit.finishes_startup(ctx, "guest")
    solo = ctx.player_command("guest", {"cmd": "character"})
    ctx.start_session("", _game=ctx.host)
    ctx.activate_on("host", population.ORGNAR)
    until(ctx, "the host is in dialogue with Orgnar", lambda: ctx.talking_to("host", population.ORGNAR),
          lambda talking: [] if talking else ["no dialogue with Orgnar"], 12, setup=True)
    try:
        yield WaitingGuest(ctx, solo)
    finally:
        with cleanup(ctx):
            ctx.leave_dialogue("host")


class WaitingGuest:
    def __init__(self, ctx, solo):
        self.ctx, self.solo = ctx, solo

    def joins_with_own_character(self):
        self.attempt = _begin_join(self.ctx, choose=True)
        _pick_visible(self.ctx, "bring the solo character", lambda: _observe_join(self.ctx, self.attempt)[1], "bring")

    def _panel(self):
        status, panel = _observe_join(self.ctx, self.attempt)
        if not status:
            return None
        prompt = self.ctx.ui_element("guest", "join-message")
        if isinstance(prompt, dict) and isinstance(prompt.get("text"), str):
            prompt = dict(prompt, text=html.unescape(prompt["text"]))
        return dict(join=panel, prompt=prompt, menus=status.get("menus"))

    def expect_told_why(self):
        shown = until(self.ctx, "waiting for a save with a visible cancel prompt", self._panel,
                      visits.prompt_problems, 15)
        log(f"Guest sees {shown['prompt']['text']}")

    def presses_tab(self):
        self.ctx.tap_key("guest", TAB_KEY)
        self.ctx.held_a_frame("guest")

    def expect_still_waiting(self):
        """No character menu opens, and the host is still in the same conversation."""
        row = self._panel()
        if row:
            row["talking"] = self.ctx.talking_to("host", population.ORGNAR)
        check(self.ctx, "join wait survives Tab during dialogue", row, visits.tab_problems)

    def cancels(self):
        self.ctx.tap_key("guest", ESCAPE_KEY)

    def expect_back_in_own_game(self):
        visit_exit.wait_status(self.ctx, "guest", "back in solo play after Escape",
                               lambda status: visits.cancellation_problems(status, self.attempt[0]))
        visit_exit.same_character(self.ctx, "guest", self.solo, installed=False)

    def expect_character_menu_open(self):
        until(self.ctx, "Tab opens the solo character menu again", lambda: sorted(self.ctx.menus("guest")),
              lambda menus: [] if "TweenMenu" in menus else [f"open menus {menus}"], 5)
