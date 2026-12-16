"""One placed reference in two independently loaded games."""
from ..checks import pickup
from ..checks.pickup import (
    PLAYERS as PLAYERS,
    available as available,
    matches_stack as matches_stack,
    readable as readable,
    taken as taken,
)
from ..errors import Inconclusive
from ..evidence import check, until
from ..game import player_loaded, playing_as
from ..utilities import log


PLACED_TANKARD = 0x000F83CC  # on a Fort Greenwall table


def placed_stack(ctx, ref, quantity):
    """Connect the two games with the stack still lying in both worlds."""
    connect(ctx)
    return PlacedStack(ctx, ref, quantity)


class PlacedStack:
    def __init__(self, ctx, ref, quantity):
        self.ctx, self.ref, self.quantity = ctx, ref, quantity
        self.before = until(ctx, f"[both] {ref:08X} is present, unheld and countable", self.read,
                            lambda rows: pickup.available_problems(rows, quantity), 10, setup=True)

    def read(self):
        return {who: self.ctx.player_command(who, {"cmd": "pickup_status", "object": self.ref}) for who in PLAYERS}

    def pick_up(self, taker):
        self.ctx.activate_on(taker, self.ref)

    def expect_only_gained_by(self, taker):
        """Both worlds lose the stack and only the taker's count rises, by the whole stack."""
        until(self.ctx, f"[both] {self.ref:08X} is gone and only the {taker} gained {self.quantity}", self.read,
              lambda rows: pickup.taken_problems(self.before, rows, taker, self.quantity), 10)


def sessions(ctx):
    games = {}
    for who in PLAYERS:
        status = ctx.game(who).read_status() or {}
        session, line = status.get("session"), status.get("line")
        if not isinstance(session, dict) or not isinstance(line, dict):
            raise Inconclusive(f"[{who}] session or connection unreadable")
        games[who] = dict(state=session.get("state"), port=session.get("port"), player=status.get("player_id"),
                          loaded=player_loaded(status), playing=playing_as(status, guest=who == "guest"),
                          solo=status.get("player_id") == 0 and line.get("online") is False,
                          sent=line.get("sent"), received=line.get("received"))
    return games


def connect(ctx):
    games = check(ctx, "both local games are loaded", sessions(ctx), pickup.session_problems, setup=True)
    # A running pair can take another fresh reference. Never replace an existing session.
    host = games["host"]
    if host["state"] != "ready":
        host = ctx.start_session("", _game=ctx.host)
    port = check(ctx, "host session port", host.get("port"), pickup.port_problems, setup=True)
    if games["guest"]["state"] != "ready":
        ctx.start_session(f"join {port}", _game=ctx.guest)

    live = check(ctx, "both games connected", sessions(ctx), lambda row: pickup.session_problems(row, port), setup=True)
    for who, row in live.items():
        log(f"[{who}] player {row['player']} on port {port}, sent {row['sent']}, received {row['received']}")


def validate_stack(ctx, ref, quantity):
    if type(ref) is not int or not 0 < ref < 0xFF000000:
        raise ctx.failure("Specify --object with a nonzero, placed reference form ID in hex")
    if type(quantity) is not int or not 0 < quantity <= 0x7FFFFFFF:
        raise ctx.failure("--quantity must be a positive stack count")
