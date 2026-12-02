"""Scenarios input for the co-op harness."""
from ..common import (
    WEAPON_DRAWN,
    WEAPON_SHEATHED,
)


def scenario_input_keyboard_draw(ctx):
    """The host presses R to ready a sword, then again to sheathe it: the game reacts to the key,
    and the client's copy of the host follows."""
    ctx.give_sword("")
    for state, verb in ((WEAPON_DRAWN, "draws"), (WEAPON_SHEATHED, "sheathes")):
        # The game ignores Ready Weapon while a draw or sheathe still plays, a player's key as well.
        ctx.wait_for("[host] the last draw or sheathe has played out", lambda: ctx.hands_settled(""), 5)
        ctx.key_on("", "r")
        ctx.wait_for(f"[host] the R key {verb} the sword", lambda: ctx.weapon_state("") == state, 3)
        ctx.wait_on("client", f"host's character {verb} the sword", ctx.copy_drawn(state == WEAPON_DRAWN), 5)

