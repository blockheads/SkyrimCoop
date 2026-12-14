"""Real keyboard input and the other player's view."""
from ..actions.magic import status
from ..checks import interface
from ..checks.inventory import equals
from ..common import WEAPON_DRAWN, WEAPON_SHEATHED
from ..errors import Inconclusive
from ..evidence import check, until


def scenario_input_keyboard_draw(ctx):
    """The host presses R to draw and again to sheathe. Follow the same copy on the guest."""
    ctx.give_sword("")
    copy = _press_r(ctx, WEAPON_DRAWN, "draws")
    _press_r(ctx, WEAPON_SHEATHED, "sheathes", copy)


def _press_r(ctx, state, verb, original=None):
    def hands():
        player = ctx.local_player("")
        return {key: player.get(key) for key in ("equipping", "unequipping")}

    def copy():
        actors = status(ctx, "client").get("actors")
        if not isinstance(actors, dict):
            raise Inconclusive("guest actor list unavailable")
        form = ctx.other_player(actors)
        row = dict(copy=form, drawn=actors[str(form)].get("weapon_drawn") if form else None)
        if form and original and form != original:
            check(ctx, "guest kept the host's copy", row, result)
        return row

    def result(row):
        return interface.drawn(row, state == WEAPON_DRAWN, original)

    until(ctx, "[host] the last draw or sheathe has played out", hands, interface.hands, 5, setup=original is None)
    ctx.key_on("", "r")
    until(ctx, f"[host] the R key {verb} the sword", lambda: ctx.weapon_state(""),
          lambda value: equals(value, state, "weapon state"), 3)
    return until(ctx, f"[guest] host's character {verb} the sword", copy, result, 5)["copy"]
