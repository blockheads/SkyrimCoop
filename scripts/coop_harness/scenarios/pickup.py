"""One placed reference in two independently loaded games."""
from ..utilities import log


PLAYERS = ("host", "guest")


def connect(ctx):
    games = {who: ctx.game(who).read_status() or {} for who in PLAYERS}
    for who, status in games.items():
        session = status.get("session", {})
        if session.get("world_ready") is not True or type(status.get("player")) is not int:
            raise ctx.failure(f"[{who}] load both local games first (duo --load-only --keep-running)")
        if session.get("state") not in ("idle", "disconnected", "failed", "ready"):
            raise ctx.failure(f"[{who}] session already in progress: {session}")
        ready = session["state"] == "ready"
        if status.get("line", {}).get("online") is not ready:
            raise ctx.failure(f"[{who}] inconsistent session and connection: {status}")

    # A running pair can take another fresh reference. Never replace an existing session.
    host = games["host"]["session"]
    if host["state"] != "ready":
        if games["guest"]["session"]["state"] == "ready":
            raise ctx.failure("The guest is already connected to another host")
        host = ctx.start_session("", _game=ctx.host)
    port = host.get("port")
    if type(port) is not int or not 0 < port <= 65535:
        raise ctx.failure(f"Invalid host port: {port}")
    if games["guest"]["session"]["state"] != "ready":
        ctx.start_session(f"join {port}", _game=ctx.guest)

    for who in PLAYERS:
        status = ctx.game(who).read_status() or {}
        session, line = status.get("session", {}), status.get("line", {})
        player = status.get("player")
        assigned = type(player) is int and (player == 1 if who == "host" else player > 1)
        if (session.get("state") != "ready" or session.get("port") != port or session.get("world_ready") is not True
                or line.get("online") is not True or not assigned):
            raise ctx.failure(f"[{who}] expected a live local session on port {port}, got {status}")
        log(f"[{who}] player {player} on port {port}, sent {line.get('sent')}, received {line.get('received')}")


def readable(row):
    # An item menu can block both native counts. Zero is a valid count.
    return (row.get("held") is False
            and all(type(row.get(key)) is int for key in ("expected", "expected_base", "carried", "carried_base"))
            and row["expected"] == row["carried"] and row["expected_base"] == row["carried_base"]
            and 0 <= row["carried"] <= row["carried_base"])


def matches_stack(row, base, quantity):
    return (row.get("known") is True and type(row.get("item")) is int and row["item"] == base
            and type(row.get("quantity")) is int and row["quantity"] == quantity)


def available(rows, quantity):
    base = rows.get("host", {}).get("native_item")
    if type(base) is not int or not 0 < base < 0xFF000000:
        return False
    for who in PLAYERS:
        row = rows.get(who, {})
        if (not readable(row) or row.get("native_present") is not True
                or type(row.get("native_quantity")) is not int or row["native_quantity"] != quantity
                or type(row.get("native_item")) is not int or row["native_item"] != base):
            return False
        # The first activation can be the host's first sight of the reference.
        if row.get("known") is False:
            continue
        if row.get("present") is not True or not matches_stack(row, base, quantity):
            return False
    return True


def taken(before, after, taker, quantity):
    for who in PLAYERS:
        old, row = before[who], after.get(who, {})
        if (not readable(row) or row.get("present") is not False or row.get("native_present") is not False
                or not matches_stack(row, old["native_item"], quantity)):
            return False
        # Theft or auto-equip can move the new items to a different stack of the same base.
        gain = quantity if who == taker else 0
        if row["carried_base"] - old["carried_base"] != gain or not 0 <= row["carried"] - old["carried"] <= gain:
            return False
    return True


def run(ctx, *, ref=None, taker="guest", quantity=1):
    """Activate one placed stack. Both games lose the reference and only the taker gains its full count."""
    if type(ref) is not int or not 0 < ref < 0xFF000000:
        raise ctx.failure("Specify --object with a nonzero, placed reference form ID in hex")
    if type(quantity) is not int or not 0 < quantity <= 0x7FFFFFFF:
        raise ctx.failure("--quantity must be a positive stack count")
    connect(ctx)

    def observe(step, check):
        rows = {}

        def matches():
            for who in PLAYERS:
                rows[who] = ctx.player_command(who, {"cmd": "pickup_status", "object": ref})
            return check(rows)

        ctx.wait_for(f"[both] {ref:08X} {step}", matches, 10, explain=lambda: f"last observations {rows}")
        log(f"{step}: {rows}")
        return rows

    before = observe("is present, unheld and countable", lambda rows: available(rows, quantity))
    ctx.activate_on(taker, ref)
    observe(f"is gone and only the {taker} gained {quantity}", lambda rows: taken(before, rows, taker, quantity))
