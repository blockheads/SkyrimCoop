"""Native NPCs before, during and after a local session."""
from contextlib import contextmanager
from time import monotonic

from . import pickup
from .. import probes
from ..checks import population as rules
from ..checks.population import (
    CHICKEN, CREATED_ID, ORGNAR, adopted, describe, follows as follows, inn as inn, innkeeper as innkeeper,
    interval, moved as moved, one, player_ready as player_ready, playing as playing, released as released,
    rendered as rendered, representative as representative, residents, restored as restored,
)
from ..checks.session import field
from ..common import BANNERED_MARE, INN
from ..errors import Inconclusive, cleanup
from ..evidence import check as judge, observing, until
from ..game import player_loaded, playing_as
from ..utilities import log

MARKET = "WhiterunOrigin"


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


def report(rows, originals):
    host, guest = (rows[who]["actors"] for who in pickup.PLAYERS)
    shared = residents(host) & originals
    copies = adopted(host, guest)
    hidden = sum(a["mode"] == "hidden" for a in guest)
    log(f"[guest] adopted={len(copies & shared)}/{len(shared)} placed={len(copies)} hidden={hidden} "
        f"changed_models={rows['guest']['changed_models']} clips(host/guest)="
        f"{rows['host']['pending_clips']}/{rows['guest']['pending_clips']}")


@contextmanager
def timings(ctx):
    enabled = []
    try:
        for who in pickup.PLAYERS:
            enabled.append(who)
            ctx.player_command(who, {"cmd": "actor_timings", "enabled": True})
        yield
    finally:
        for who in reversed(enabled):
            with cleanup(ctx):
                ctx.player_command(who, {"cmd": "actor_timings", "enabled": False})


def sample(ctx, rows, *, market=False, solo=False):
    """Only sample at the boundaries. The profiler and other consumers share cumulative counters."""
    with observing("session during measurement"):
        statuses = {who: ctx.player_command(who, {"cmd": "status"}) for who in rows}
    states = {who: dict(player_id=s.get("player_id"), state=(s.get("session") or {}).get("state"),
                        playing=playing_as(s, guest=who == "guest")) for who, s in statuses.items()}
    judge(ctx, "solo market" if solo else "session during measurement", states,
          lambda r: rules.sample_problems(r, solo))
    for who, row in rows.items():
        status = statuses[who]
        row.update(player_id=status["player_id"], heartbeat_ms=status.get("heartbeat_ms"),
                   wire=(status.get("line") or {}).get("sent"), world=status["session"].get("world"),
                   viewers=(status.get("game") or {}).get("body_traffic", []))
        if market:
            if who == "host" and not {"cell_loads", "sleeping_cell_reads"} <= row.keys():
                raise Inconclusive("[host] missing population cell-read counters")

            # Timings() and the perf command are built with the same profiler option.
            row["profile"] = (ctx.perf_sample(ctx.game(who), window_ms=5000) if row["actor_calls"]
                              else probes.read(ctx, who))
    return rows


def frame_cost(ctx, who, before, after):
    perf = after["perf"]
    ms = perf["frame_ms"]
    elapsed = after["time"] - before["time"]
    calls = {name: total - before["perf"]["calls"].get(name, 0) for name, total in perf["calls"].items()}
    if elapsed <= 0 or not perf["frames"] or any(n < 0 for n in calls.values()):
        raise Inconclusive(f"[{who}] invalid performance window")
    top = sorted(calls, key=calls.get, reverse=True)[:5]
    log(f"[{who}] last {perf['window_s']:.2f}s frame ms p50={ms['p50']:.2f} p95={ms['p95']:.2f} "
        f"p99={ms['p99']:.2f} update p95={perf['update_ms']['p95']:.2f} "
        f"stalls=+{after['stalls'] - before['stalls']} CPU={(after['cpu'] - before['cpu']) / elapsed:.2f} cores "
        f"RSS={after['memory']['rss_bytes'] >> 20} MiB")
    log(f"[{who}] recorded calls/s {sum(calls.values()) / elapsed:.0f} "
        + " ".join(f"{name}={calls[name] / elapsed:.0f}" for name in top if calls[name]))


def market_cost(ctx, who, first, last, standing):
    before, after = first["profile"], last["profile"]
    old, new = before["counters"], after["counters"]
    pump = "session pump us"
    frames = new[pump]["count"] - old[pump]["count"]
    micros = new[pump]["sum"] - old[pump]["sum"]
    if frames <= 0 or micros < 0:
        raise Inconclusive(f"[{who}] session pump counters stopped or reset")
    log(f"[{who}] session pump {micros / frames:.1f} us/frame")
    if standing and "perf" in after:
        frame_cost(ctx, who, before, after)
    if not last["player_id"]:
        return
    messages = []
    for name in ("RequestObjectUse", "NotifyObjectState"):
        key = f"sent {name} bytes"
        count = new.get(key, {}).get("count", 0) - old.get(key, {}).get("count", 0)
        messages.append(f"{name}={count}")
    seconds = (last["frame_ms"] - first["frame_ms"]) / 1000
    motion = last["sent_motion"]
    waits = last["copy_waits"]
    # RequestObjectUse includes refreshes as well as any other use in this interval.
    log(f"[{who}] {' '.join(messages)} packages={last['package_changes'] - first['package_changes']} "
        f"package_only={last['package_only'] - first['package_only']} "
        f"motion={(motion['samples'] - first['sent_motion']['samples']) / seconds:.1f} samples/s "
        f"{(motion['bytes'] - first['sent_motion']['bytes']) / seconds:.0f} B/s "
        f"held={waits['count']} oldest_ms={waits['oldest_ms']} timeouts={waits['timeouts']} "
        f"draw_corrections={waits['draw_corrections'] - first['copy_waits']['draw_corrections']}")
    if who == "host":
        log(f"[host] interior loads={last['cell_loads'] - first['cell_loads']} "
            f"sleeping reads={last['sleeping_cell_reads'] - first['sleeping_cell_reads']}")
        viewers = {r["viewer"]: r for r in first["viewers"]}
        for row in last["viewers"]:
            prior = viewers.get(row["viewer"], {})
            withheld = row["withheld"]["samples"] - prior.get("withheld", {}).get("samples", 0)
            sizes = (f"{kind}={row[kind]['bytes'] - prior.get(kind, {}).get('bytes', 0)}"
                     for kind in ("budgeted", "withheld", "sent"))
            log(f"[host] body bytes to {row['viewer']} {' '.join(sizes)} withheld_samples={withheld}")


def costs(ctx, label, start, end, *, standing=True):
    log(label)
    for who, first in start.items():
        last = end[who]
        keys = ("player_id", "world", "heartbeat_ms", "wire", "frames", "frame_ms")
        bounds = [{key: row.get(key) for key in keys} for row in (first, last)]
        judge(ctx, f"[{who}] {label}", bounds, lambda pair: rules.interval_problems(*pair))

        elapsed = (last["heartbeat_ms"] - first["heartbeat_ms"]) / 1000
        sent = last["wire"] - first["wire"]
        frames = last["frames"] - first["frames"]
        ms = last["frame_ms"] - first["frame_ms"]

        log(f"[{who}] {frames} frames, mean {ms / frames:.2f} ms, {sent} bytes over {elapsed:.3f}s "
            f"({sent / elapsed:.0f} B/s)")
        with observing(f"[{who}] market counters"):
            log(f"[{who}] {interval(first, last, ms / 1000, frames, totals=not standing)}")
            if "profile" in last:
                market_cost(ctx, who, first, last, standing)


def inn_model(ctx, rows, first=None):
    # Population's model_changed compares with the solo world. GaitWatch identifies the current model.
    with observing("[guest] Orgnar's model"):
        registration = field(one(rows["guest"]["actors"], "form", ORGNAR), "registration", int)
        gait = ctx.player_command("guest", {"cmd": "gait"})
        row = field(gait, "actors", dict).get(str(ORGNAR))
    return judge(ctx, "[guest] Orgnar's model in the joined inn", row,
                 lambda r: rules.inn_model(r, registration, first))["model"]


def intervals(ctx, originals, start, check, *, market=False, model=None):
    changes = [f"{a['form']:08X}({a['before_base']:08X}->{a['base']:08X})"
               for a in start["guest"]["actors"] if a.get("model_changed")]
    if changes:
        log(f"[guest] changed model roots and base forms {' '.join(changes)}")
    for seconds in (5, 10, 15):
        def ready(host, guest, seconds=seconds):
            return (rules.players(host, guest, start["host"]["player_id"], start["guest"]["player_id"])
                    + check(host, guest, seconds))

        first = None if market else one(start["guest"]["actors"], "form", ORGNAR)
        end = census(ctx, f"{seconds}s with both player copies and the NPCs ready", ready,
                     after=monotonic() + 5, first=first)
        if model is not None:
            inn_model(ctx, end, model)
        report(end, originals)
        sample(ctx, end, market=market)
        costs(ctx, f"Joined sample ending at {seconds}s", start, end)
        start = end
    return start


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
        return [f"[{who}] {p}" for who, row in rows.items() for p in rules.retirement(row, quick)]

    last = until(ctx, "spawned actors leave the form table", read, problems, 8)

    for who, row in last.items():
        forms = [row["first_copy"]] if quick else sorted(copies[who])
        log(f"[{who}] retired {', '.join(f'{form:08X}' for form in forms)} "
            f"leave_frame={row['left_frame']} collected_frame={row.get('collected_frame', 0)} "
            f"confirmed_frame={row['frames']} reused={row.get('reused', [])}")


def quick_leave(ctx):
    """Close on the first remote player registration while its model may still be loading."""
    fresh(ctx, INN)
    host = ctx.start_session("", _game=ctx.host)
    ctx.player_command("guest", {"cmd": "leave_on_copy"})
    ctx.start_session(f"join {host['port']}", _game=ctx.guest, until="disconnected")
    verify_retirement(ctx)


def run(ctx):
    """Follow Orgnar in the host's inn, then recover the guest's own innkeeper and chicken."""
    fresh(ctx, INN)

    ctx.console_on("guest", f"player.placeatme {CHICKEN:08X} 1")
    before = census(ctx, "both games have Orgnar and only the guest has a chicken", rules.before_join, setup=True)

    original = one(before["guest"]["actors"], "form", ORGNAR)
    guest_only = one(before["guest"]["actors"], "base", CHICKEN)["form"]
    log(f"[guest] local Orgnar {ORGNAR:08X} and chicken {guest_only:08X}")
    pickup.connect(ctx)
    ctx.console_on("host", f"player.placeatme {CHICKEN:08X} 1")
    joined = census(ctx, "the installed inn shows Orgnar and only the host's chicken", rules.inn_problems)
    originals = residents(joined["host"]["actors"])
    report(joined, originals)
    first = one(joined["guest"]["actors"], "form", ORGNAR)
    model = inn_model(ctx, joined)
    target = round(one(joined["host"]["actors"], "form", ORGNAR)["position"][0]) + 96
    ctx.console_on("host", f"{ORGNAR:X}.setpos x {target}")
    moved_rows = census(ctx, f"the same guest model follows Orgnar to x={target} and plays his graph",
                         lambda h, g: rules.inn_problems(h, g, first=first, target=target), first=first)
    inn_model(ctx, moved_rows, model)
    actor = one(moved_rows["guest"]["actors"], "form", ORGNAR)
    log(f"[guest] Orgnar reg={actor['registration']} root x={first['root'][0]:.1f} to {actor['root'][0]:.1f} "
        f"sit={actor['sit']} tick={first['graph_tick']} to {actor['graph_tick']}")
    with timings(ctx):
        last = intervals(ctx, originals, sample(ctx, moved_rows),
                         lambda h, g, seconds: rules.inn_problems(h, g, first=first, seconds=seconds), model=model)

    with observing("temporary copy handles before leaving"):
        copies = {who: {a["form"]: field(a, "handle", int) for a in row["actors"]
                        if a["mode"] == "copy" and a["form"] >= CREATED_ID} for who, row in last.items()}
    ctx.player_command("guest", {"cmd": "disconnect"})
    until(ctx, "[guest] back in solo play", lambda: solo_status(ctx, "guest"), rules.solo_state, 195)
    census(ctx, "the guest's original Orgnar and chicken are local and rendered again",
           lambda h, g: rules.restoration(g, original, guest_only, copies["guest"]))
    verify_retirement(ctx, copies)


def exterior(ctx):
    """Profile the same midday market solo and together, then load an interior and return."""
    fresh(ctx, MARKET)
    for who in pickup.PLAYERS:
        ctx.console_on(who, "set gamehour to 12")

    with timings(ctx):
        before = census(ctx, "twenty shared placed NPCs in Whiterun before joining", rules.busy, timeout=20, setup=True)
        sample(ctx, before, market=True, solo=True)
        solo = census(ctx, "five seconds in the busy market solo", rules.busy, after=monotonic() + 5, setup=True)

        sample(ctx, solo, market=True, solo=True)
        costs(ctx, "Solo market", before, solo)
        originals = residents(solo["guest"]["actors"])
        pickup.connect(ctx)

        def crowded(host, guest, seconds=0):
            return rules.market(host, guest, originals)

        joined = census(ctx, "the guest adopts twenty placed NPCs without duplicates", crowded, timeout=20)

        report(joined, originals)
        sample(ctx, joined, market=True)
        costs(ctx, "Join through adoption", solo, joined, standing=False)
        last = intervals(ctx, originals, joined, crowded, market=True)

        # Only interior attachments reach LoadedCell. Give delayed probes a turn before the final sample.
        ctx.both_go(BANNERED_MARE)
        ctx.both_go(MARKET)

        def ready(host, guest):
            return crowded(host, guest) + rules.players(host, guest, last["host"]["player_id"], last["guest"]["player_id"])

        returned = census(ctx, "both players and twenty market copies after the Bannered Mare", ready,
                          after=monotonic() + 5, timeout=20)

        report(returned, originals)
        sample(ctx, returned, market=True)
        costs(ctx, "Bannered Mare and return to the market", last, returned, standing=False)
        judge(ctx, "[host] Bannered Mare cell loads",
              dict(before=last["host"]["cell_loads"], after=returned["host"]["cell_loads"]), rules.interior)
