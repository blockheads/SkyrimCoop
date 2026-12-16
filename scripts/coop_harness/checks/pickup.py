"""A placed stack, its shared record and the two native bags."""
from . import Missing
from .inventory import equals, integer

PLAYERS = ("host", "guest")


def bag(row, who):
    problems = equals(row.get("held"), False, f"{who} held")
    for key in ("carried", "carried_base", "expected", "expected_base"):
        integer(row.get(key), f"{who} {key}")
    problems += equals(row["carried"], row["expected"], f"{who} stack count")
    problems += equals(row["carried_base"], row["expected_base"], f"{who} base count")
    if not 0 <= row["carried"] <= row["carried_base"]:
        problems.append(f"{who} stack {row['carried']} outside base total 0..{row['carried_base']}")
    return problems


def stack(row, who, base, quantity):
    if row.get("known") is False:
        return [f"{who} has no shared record"]
    return (equals(row.get("known"), True, f"{who} known")
            + equals(row.get("item"), base, f"{who} shared base")
            + equals(row.get("quantity"), quantity, f"{who} shared quantity"))


def view(rows, who):
    row = rows.get(who)
    if not isinstance(row, dict):
        raise Missing(f"{who} reading missing")
    return row


def available_problems(rows, quantity):
    base = integer(view(rows, "host").get("native_item"), "host native base")
    problems = [] if 0 < base < 0xFF000000 else [f"invalid placed base {base:X}"]
    for who in PLAYERS:
        row = view(rows, who)
        problems += bag(row, who)
        problems += equals(row.get("native_present"), True, f"{who} native presence")
        problems += equals(row.get("native_item"), base, f"{who} native base")
        problems += equals(row.get("native_quantity"), quantity, f"{who} native quantity")
        # The first activation can be the host's first sight of the reference.
        if row.get("known") is not False:
            problems += stack(row, who, base, quantity)
            problems += equals(row.get("present"), True, f"{who} shared presence")
    return problems


def taken_problems(before, after, taker, quantity):
    problems = []
    for who in PLAYERS:
        old, row = view(before, who), view(after, who)
        problems += stack(row, who, integer(old.get("native_item"), f"{who} original base"), quantity)
        # With neither a native stack nor a shared record the RPC cannot provide counts.
        if row.get("known") is False and "expected" not in row:
            continue
        problems += bag(row, who)
        problems += equals(row.get("native_present"), False, f"{who} native presence")
        if row.get("known"):
            problems += equals(row.get("present"), False, f"{who} shared presence")
        # Theft or auto-equip can move the gain to a different stack of the same base.
        gain = quantity if who == taker else 0
        base_gain = row["carried_base"] - integer(old.get("carried_base"), f"{who} original total")
        stack_gain = row["carried"] - integer(old.get("carried"), f"{who} original stack")
        problems += equals(base_gain, gain, f"{who} base gain")
        if not 0 <= stack_gain <= gain:
            problems.append(f"{who} stack gain {stack_gain}, expected 0..{gain}")
    return problems


def session_problems(row, port=None):
    problems = []
    for who in PLAYERS:
        game = view(row, who)
        if not game["loaded"]:
            problems.append(f"[{who}] load both local games first (duo --load-only --keep-running)")
        if port is not None:
            if not game["playing"] or game["port"] != port:
                problems.append(f"[{who}] expected a live local session on port {port}, got {game}")
        elif game["state"] not in ("idle", "disconnected", "failed", "ready"):
            problems.append(f"[{who}] session already in progress: {game['state']}")
        elif not (game["playing"] if game["state"] == "ready" else game["solo"]):
            problems.append(f"[{who}] inconsistent session and connection: {game}")
    if row["guest"]["state"] == "ready" and row["host"]["state"] != "ready":
        problems.append("The guest is already connected to another host")
    return problems


def port_problems(port):
    return [] if 0 < integer(port, "host port") <= 65535 else [f"Invalid host port: {port}"]


# Other scenarios still poll these predicates directly, including native physics.
def matches(problems, *args):
    try:
        return not problems(*args)
    except Missing:
        return False


def readable(row):
    return matches(bag, row, "player")


def matches_stack(row, base, quantity):
    return matches(stack, row, "player", base, quantity)


def available(rows, quantity):
    return matches(available_problems, rows, quantity)


def taken(before, after, taker, quantity):
    return matches(taken_problems, before, after, taker, quantity)
