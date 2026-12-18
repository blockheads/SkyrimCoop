"""The actors each game shows before, during and after a local session."""
from time import monotonic

from . import pickup
from ..checks import compare_each, population as rules
from ..checks.population import (
    CHICKEN as CHICKEN, CREATED_ID as CREATED_ID, DELPHINE as DELPHINE, ORGNAR, describe, follows as follows, innkeeper as innkeeper, one,
    rendered as rendered, representative as representative,
)
from ..checks.session import differences, field
from ..evidence import check as judge, observing, until
from ..game import player_loaded, playing_as
from ..utilities import log


def census(ctx, label, problems, *, after=0, timeout=10, setup=False, first=None):
    current = {}

    def read():
        # Leave both games free of measurement RPCs between samples.
        if monotonic() < after:
            return None
        with observing(label):
            for who in pickup.PLAYERS:
                current[who] = ctx.player_command(who, {"cmd": "population"})
            rows = {who: rules.census(row) for who, row in current.items()}
        if first:
            # Replacement permanently invalidates this playback sample.
            keeper = one(rows["guest"]["actors"], "form", ORGNAR)
            if rules.replaced(first, keeper):
                judge(ctx, label, dict(first=first, current=keeper),
                      lambda pair: rules.replaced(pair["first"], pair["current"]))
        return rows

    def compare(rows):
        return problems(rows["host"]["actors"], rows["guest"]["actors"])

    until(ctx, label, read, compare, timeout, setup=setup)
    return current


def observe(ctx, label, check, *, after=0, timeout=10):
    """Other stories select a matching population with a predicate."""
    def problems(host, guest):
        if check(host, guest):
            return []
        return [describe({"host": dict(actors=host), "guest": dict(actors=guest)})]

    return census(ctx, label, problems, after=after, timeout=timeout)


def solo_status(ctx, who):
    with observing(f"[{who}] solo status"):
        status = ctx.player_command(who, {"cmd": "status"})
    return dict(loaded=player_loaded(status), player_id=status.get("player_id"),
                state=(status.get("session") or {}).get("state"), command=(status.get("boot") or {}).get("command"),
                online=(status.get("line") or {}).get("online"), active=(status.get("session") or {}).get("active"))


def fresh(ctx, cell):
    for who in pickup.PLAYERS:
        judge(ctx, f"[{who}] start fresh games with duo --load-only --keep-running --cell {cell}",
              solo_status(ctx, who), lambda row: rules.solo_state(row, cell=cell), setup=True)


def sample_interval(ctx, rows, previous=None, *, solo=False):
    """Sample only at boundaries so the measurement leaves Skyrim free to run."""
    current = {}
    with observing("session during population sample"):
        for who, row in rows.items():
            status = ctx.player_command(who, {"cmd": "status"})
            session = field(status, "session", dict)
            current[who] = dict(player_id=status.get("player_id"), state=session.get("state"), world=session.get("world"),
                                playing=playing_as(status, guest=who == "guest"), heartbeat_ms=status.get("heartbeat_ms"),
                                frames=row.get("frames"), frame_ms=row.get("frame_ms"), wire=(status.get("line") or {}).get("sent"))

    def compare(who):
        expected = dict(player_id=0, state="idle") if solo else dict(playing=True)
        problems = differences(current[who], expected, f"[{who}] ")
        if previous:
            problems += [f"[{who}] {p}" for p in rules.interval_problems(previous[who], current[who])]
        return problems

    judge(ctx, "session during population sample", dict(before=previous, after=current),
          lambda row: compare_each(row["after"], compare))
    return current


def verify_retirement(ctx, copies=None):
    # Check Skyrim's form table even when a disabled actor has left both process lists.
    requests = {}
    for who, forms in (copies or {"guest": []}).items():
        requests[who] = {"cmd": "retirement", "forms": sorted(forms)}
        if isinstance(forms, dict):
            requests[who]["handles"] = {str(form): handle for form, handle in forms.items()}

    quick = copies is None

    def read():
        with observing("retired actor forms"):
            return {who: ctx.player_command(who, request) for who, request in requests.items()}

    def problems(rows):
        return compare_each(rows, lambda who: [f"[{who}] {p}" for p in rules.retirement(rows[who], quick)])

    last = until(ctx, "spawned actors leave the form table", read, problems, 8)

    for who, row in last.items():
        forms = [row["first_copy"]] if quick else sorted(copies[who])
        log(f"[{who}] retired {', '.join(f'{form:08X}' for form in forms)} "
            f"leave_frame={row['left_frame']} collected_frame={row.get('collected_frame', 0)} "
            f"confirmed_frame={row['frames']} reused={row.get('reused', [])}")
