"""Cancel a visit from the player's keyboard while the host can't save."""
import html

from . import population, visit_exit
from ..actions.join import _begin_join, _observe_join, _pick_visible
from ..checks import Missing, visits
from ..checks.session import differences, field
from ..common import ESCAPE_KEY, INN, TAB_KEY
from ..evidence import check, until
from ..utilities import log


def _prompt(panel, prompt):
    if isinstance(prompt, dict) and isinstance(prompt.get("text"), str):
        prompt = dict(prompt, text=html.unescape(prompt["text"]))
    return dict(join=panel, prompt=prompt)


def waiting(panel, prompt):
    """The acceptance wait looks similar and can end before input reaches the game."""
    try:
        return not visits.prompt_problems(_prompt(panel, prompt))
    except Missing:
        return False


def cancelled(status, request):
    try:
        return not visits.cancellation_problems(status, request)
    except Missing:
        return False


def run(ctx):
    """Talk to Orgnar, bring the guest's character, try Tab during the wait and cancel with Esc."""
    population.fresh(ctx, INN)
    before = ctx.player_command("guest", {"cmd": "character"})
    ctx.start_session("", _game=ctx.host)
    ctx.activate_on("host", population.ORGNAR)
    until(ctx, "the host is in dialogue with Orgnar", lambda: ctx.talking_to("host", population.ORGNAR),
          lambda talking: [] if talking else ["no dialogue with Orgnar"], 12, setup=True)
    attempt = _begin_join(ctx, choose=True)
    _try_tab(ctx, attempt)
    ctx.tap_key("guest", ESCAPE_KEY)
    visit_exit.wait_status(ctx, "guest", "back in solo play after Escape",
                           lambda status: visits.cancellation_problems(status, attempt[0]))
    after = check(ctx, "cancel preserves the guest's level and gold", ctx.player_command("guest", {"cmd": "character"}),
                  lambda row: differences(row, {k: field(before, k, int) for k in ("level", "gold")}))
    ctx.tap_key("guest", TAB_KEY)
    until(ctx, "Tab opens the solo character menu again", lambda: sorted(ctx.menus("guest")),
          lambda menus: [] if "TweenMenu" in menus else [f"open menus {menus}"], 5)
    log(f"Tab worked after cancellation. Guest still has level {after['level']} and {after['gold']} gold.")


def _try_tab(ctx, attempt):
    def read():
        status, panel = _observe_join(ctx, attempt)
        if not status:
            return None
        return dict(_prompt(panel, ctx.ui_element("guest", "join-message")), menus=status.get("menus"))

    picked, _ = _pick_visible(ctx, "bring the solo character", lambda: _observe_join(ctx, attempt)[1], "bring")
    shown = until(ctx, "waiting for a save with a visible cancel prompt", read, visits.prompt_problems, 15)
    log(f"Picked {picked}, guest sees {shown['prompt']['text']}")
    ctx.tap_key("guest", TAB_KEY)
    ctx.held_a_frame("guest")
    row = read()
    if row:
        row["talking"] = ctx.talking_to("host", population.ORGNAR)
    check(ctx, "join wait survives Tab during dialogue", row, visits.tab_problems)
