"""Cancel a visit from the player's keyboard while the host can't save."""
import html

from . import population, visit_exit
from ..actions.join import _begin_join, _observe_join, _pick_visible
from ..common import ESCAPE_KEY, INN, TAB_KEY
from ..game import between_visits, player_loaded
from ..utilities import log


def waiting(panel, prompt):
    """The acceptance wait looks similar and can end before input reaches the game."""
    return (panel.get("state") == "receiving_world" and panel.get("visible") is True
            and prompt.get("shown") is True and "Waiting for the host's game to save. Press Esc to cancel."
            in html.unescape(prompt.get("text", "")))


def cancelled(status, request):
    # LocalSession records an interrupted admission as a failed request. A refusal leaves its panel open.
    session, panel = status["session"], status.get("game", {}).get("join", {})
    return (session["request"] == request and session["state"] == "failed"
            and session["error"] == "join cancelled or refused" and panel.get("visible") is False
            and not session["world"] and not session["transfer"] and player_loaded(status) and between_visits(status))


def run(ctx):
    """Talk to Orgnar, bring the guest's character, try Tab during the wait and cancel with Esc."""
    population.fresh(ctx, INN)
    before = ctx.player_command("guest", {"cmd": "character"})
    ctx.start_session("", _game=ctx.host)
    ctx.activate_on("host", population.ORGNAR)
    ctx.wait_for("the host is in dialogue with Orgnar", lambda: ctx.talking_to("host", population.ORGNAR), 12)
    attempt = _begin_join(ctx, choose=True)

    def panel():
        return _observe_join(ctx, attempt)[1]

    picked, _ = _pick_visible(ctx, "bring the solo character", panel, "bring")
    last = {}

    def shown():
        last.update(join=panel(), prompt=ctx.ui_element("guest", "join-message"))
        return waiting(last["join"], last["prompt"])

    ctx.wait_for("waiting for a save with a visible cancel prompt", shown, 15, explain=lambda: str(last))
    log(f"Picked {picked}, guest sees {last['prompt']['text']}")
    ctx.tap_key("guest", TAB_KEY)
    ctx.held_a_frame("guest")
    menus = ctx.menus("guest")
    if "TweenMenu" in menus or not shown() or not ctx.talking_to("host", population.ORGNAR):
        raise ctx.failure(f"Expected the join wait to survive Tab during dialogue. Guest menus {menus}, panel {last}")

    ctx.tap_key("guest", ESCAPE_KEY)
    visit_exit.wait_status(ctx, "guest", "back in solo play after Escape",
                           lambda status: cancelled(status, attempt[0]))
    after = ctx.player_command("guest", {"cmd": "character"})
    for key in ("level", "gold"):
        if after[key] != before[key]:
            raise ctx.failure(f"Cancel changed {key} from {before[key]} to {after[key]}")
    ctx.tap_key("guest", TAB_KEY)
    ctx.wait_for("Tab opens the solo character menu again", lambda: "TweenMenu" in ctx.menus("guest"), 5)
    log(f"Tab worked after cancellation. Guest still has level {after['level']} and {after['gold']} gold.")
