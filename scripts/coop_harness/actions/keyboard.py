"""Real keyboard input in a player's game window."""
from ..checks import interface
from ..evidence import until


def press_r(ctx, who):
    """Ready Weapon by its key. The game ignores it until the last draw or sheathe has played out."""
    def hands():
        player = ctx.local_player(who)
        return {key: player.get(key) for key in ("equipping", "unequipping")}

    until(ctx, f"[{who}] the last draw or sheathe has played out", hands, interface.hands, 5)
    ctx.key_on(who, "r")
