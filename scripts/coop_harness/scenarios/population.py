"""Native NPCs before, during and after a local session."""
import math
from contextlib import ExitStack, contextmanager
from time import monotonic

from . import pickup
from .. import probes
from ..common import BANNERED_MARE, CREATED_ID, INN
from ..errors import Inconclusive
from ..game import player_loaded, playing_as
from ..utilities import log

ORGNAR = 0x13486
CHICKEN = 0xFA6D9  # Also used by scenario_guest_joins_elsewhere in join.py.
MARKET = "WhiterunOrigin"


def one(actors, field, value):
    found = [actor for actor in actors if actor[field] == value]
    return found[0] if len(found) == 1 else None


def rendered(actor, mode):
    return (actor and actor["mode"] == mode and actor["model"] and actor["root"] is not None
            and not actor["dead"])


def representative(host, guest, owner):
    if (not rendered(owner, "local") or not owner["base"] or not owner["subject"]
            or one(host, "subject", owner["subject"]) != owner):
        return None
    copy = one(guest, "subject", owner["subject"])
    if (rendered(copy, "copy") and copy["ready"] and copy["registration"] and copy["base"] == owner["base"]
            and one(guest, "form", copy["form"]) == copy):
        return copy


def follows(owner, copy):
    return (copy and math.dist(copy["position"], owner["position"]) < 8
            and math.dist(copy["root"], owner["root"]) < 12)


def inn(host, guest, guest_only):
    """Keep the guest's original chicken hidden even after the host creates one of the same base."""
    hidden = one(guest, "form", guest_only)
    if (not hidden or hidden["base"] != CHICKEN or hidden["mode"] != "hidden" or hidden["subject"]
            or hidden["model"] or hidden["root"] is not None):
        return None
    chicken = one(host, "base", CHICKEN)
    bird = representative(host, guest, chicken)
    visible = [a for a in guest if a["base"] == CHICKEN and (a["model"] or a["mode"] == "copy")]
    if not follows(chicken, bird) or visible != [bird] or min(chicken["form"], bird["form"]) < CREATED_ID:
        return None
    owner = one(host, "form", ORGNAR)
    copy = representative(host, guest, owner)
    if (follows(owner, copy) and copy["form"] == ORGNAR and not copy.get("model_changed") and copy["graph_tick"] > 0 and copy["sit"] == owner["sit"]
            and abs(math.remainder(copy["yaw"] - owner["yaw"], math.tau)) < 0.1
            and all(one(actors, "base", owner["base"]) for actors in (host, guest))):
        return copy


def playing(first, copy, seconds=0):
    return (copy and copy["subject"] == first["subject"] and copy["registration"] == first["registration"]
            and copy["graph_tick"] > first["graph_tick"] + seconds * 1000)


def moved(first, copy, target):
    return (playing(first, copy) and abs(copy["position"][0] - target) < 8
            and copy["root"][0] - first["root"][0] > 64)


def player_ready(actors, number):
    # PlayerSubject keeps players above placed references and below created subjects.
    copy = one(actors, "subject", (1 << 32) | number)
    return (rendered(copy, "copy") and copy["ready"] and copy["registration"] and copy["graph_tick"] > 0
            and all(copy.get(field) for field in ("looks", "outfit", "hands", "state", "process")))


def innkeeper(host, guest):
    actor = representative(host, guest, one(host, "form", ORGNAR))
    if actor and actor["form"] == ORGNAR and actor["graph_tick"] > 0:
        return actor


def residents(actors):
    return {a["form"] for a in actors if a["form"] < CREATED_ID and rendered(a, "local")}


def adopted(host, guest):
    """A placed reference keeps its form. Distant actors can have a model without a running graph."""
    return {a["form"] for a in host if a["form"] < CREATED_ID
            and (copy := representative(host, guest, a)) and copy["form"] == a["form"]}


def restored(guest, original, guest_only, temporary):
    if any(a["mode"] != "local" or a["subject"] or a["registration"] or a["form"] in temporary for a in guest):
        return False
    for base, form in ((original["base"], ORGNAR), (CHICKEN, guest_only)):
        actor = one(guest, "base", base)
        if not rendered(actor, "local") or actor["form"] != form:
            return False
    return True


def describe(rows):
    parts = []
    for who, row in rows.items():
        actors = row["actors"]
        hidden = sum(a["mode"] == "hidden" for a in actors)
        ready = sum(a["mode"] == "copy" and a["ready"] for a in actors)
        parts.append(f"{who} actors={len(actors)} ready_copies={ready} hidden={hidden} "
                     f"changed_models={row['changed_models']} clips={row['pending_clips']} "
                     + (", ".join(f"{a['form']:08X}/{a['base']:08X} {a['mode']}" for a in actors)
                        if len(actors) <= 6 else ""))
        focus = [a for a in actors if a["form"] == ORGNAR or a["subject"] >> 32 == 1]
        focus += [a for a in actors if a["base"] == CHICKEN][:3]
        for a in focus:
            root = a["root"]
            parts.append(f"{a['form']:08X} {a['mode']} reg={a['registration']} ready={a['ready']} "
                         f"state={a.get('state')} x={a['position'][0]:.1f} root_x={round(root[0], 1) if root else None} "
                         f"sit={a['sit']} tick={a['graph_tick']}")
            for field, value in a.get("observed", {}).items():
                if value != a["expected"][field]:
                    parts.append(f"{field}={value} expected {a['expected'][field]}")
    return " | ".join(parts)


def observe(ctx, label, check, *, after=0, timeout=10):
    last = {}

    def sample():
        # Leave both games free of measurement RPCs between samples.
        if monotonic() < after:
            return False
        for who in pickup.PLAYERS:
            last[who] = ctx.player_command(who, {"cmd": "population"})
        return check(last["host"]["actors"], last["guest"]["actors"])

    ctx.wait_for(label, sample, timeout, explain=lambda: describe(last))
    return last


def fresh(ctx, cell):
    for who in pickup.PLAYERS:
        status = ctx.player_command(who, {"cmd": "status"})
        if (not player_loaded(status) or status["player_id"] != 0 or status["session"]["state"] != "idle"
                or status["boot"]["command"].lower() != f"coc {cell}".lower()):
            raise Inconclusive(f"[{who}] start fresh games with duo --load-only --keep-running --cell {cell}")


def report(rows, originals):
    host, guest = (rows[who]["actors"] for who in pickup.PLAYERS)
    shared = residents(host) & originals
    copies = adopted(host, guest)
    hidden = sum(a["mode"] == "hidden" for a in guest)
    log(f"[guest] adopted={len(copies & shared)}/{len(shared)} placed={len(copies)} hidden={hidden} "
        f"changed_models={rows['guest']['changed_models']} clips(host/guest)="
        f"{rows['host']['pending_clips']}/{rows['guest']['pending_clips']}")


def interval(first, last, elapsed, frames, *, totals=False):
    """Count only encoded payloads. ENet's wire totals also include headers and retransmits."""
    payloads, callbacks = [], []
    for name, total in last["sent"].items():
        size = total - first["sent"].get(name, 0)
        if size:
            payloads.append(f"{name}={size if totals else size / elapsed:.0f}")
    for name, total in last["actor_calls"].items():
        calls = total["calls"] - first["actor_calls"][name]["calls"]
        ns = total["ns"] - first["actor_calls"][name]["ns"]
        callbacks.append(f"{name}={calls}")
        if calls:
            callbacks[-1] += f" ({calls / frames:.1f}/frame {ns / calls:.0f}ns/call {ns / frames / 1000:.2f}us/frame)"
    if not last["actor_calls"]:
        callbacks.append("actor timings and perf unavailable (profiler disabled)")
    return f"payload {'B' if totals else 'B/s'} {' '.join(payloads)} | {' '.join(callbacks)}"


@contextmanager
def timings(ctx):
    with ExitStack() as cleanup:
        for who in pickup.PLAYERS:
            cleanup.callback(ctx.player_command, who, {"cmd": "actor_timings", "enabled": False})
            ctx.player_command(who, {"cmd": "actor_timings", "enabled": True})
        yield


def sample(ctx, rows, *, market=False, solo=False):
    """Only sample at the boundaries. The profiler and other consumers share cumulative counters."""
    for who, row in rows.items():
        status = ctx.player_command(who, {"cmd": "status"})
        if solo:
            if status["session"]["state"] != "idle" or status["player_id"]:
                raise ctx.failure(f"[{who}] expected a solo market sample")
        elif not playing_as(status, guest=who == "guest"):
            raise ctx.failure(f"[{who}] lost the session during measurement")
        row.update(player_id=status["player_id"], heartbeat_ms=status["heartbeat_ms"], wire=status["line"]["sent"],
                   world=status["session"]["world"], viewers=status["game"].get("body_traffic", []))
        if market:
            if who == "host" and not {"cell_loads", "sleeping_cell_reads"} <= row.keys():
                raise ctx.failure("[host] rebuild with the population cell-read counters")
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
        raise ctx.failure(f"[{who}] invalid performance window")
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
        raise ctx.failure(f"[{who}] session pump counters stopped or reset")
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
        if first["player_id"] and (first["player_id"] != last["player_id"] or first["world"] != last["world"]):
            raise ctx.failure(f"[{who}] session changed during measurement")
        elapsed = (last["heartbeat_ms"] - first["heartbeat_ms"]) / 1000
        sent = last["wire"] - first["wire"]
        frames = last["frames"] - first["frames"]
        ms = last["frame_ms"] - first["frame_ms"]
        if elapsed <= 0 or frames <= 0 or ms <= 0 or sent < 0:
            raise ctx.failure(f"[{who}] invalid interval {elapsed}s {sent} bytes {frames} frames {ms} ms")
        log(f"[{who}] {frames} frames, mean {ms / frames:.2f} ms, {sent} bytes over {elapsed:.3f}s "
            f"({sent / elapsed:.0f} B/s)")
        log(f"[{who}] {interval(first, last, ms / 1000, frames, totals=not standing)}")
        if "profile" in last:
            market_cost(ctx, who, first, last, standing)


def intervals(ctx, originals, start, check, *, market=False):
    changes = [f"{a['form']:08X}({a['before_base']:08X}->{a['base']:08X})"
               for a in start["guest"]["actors"] if a.get("model_changed")]
    if changes:
        log(f"[guest] changed model roots and base forms {' '.join(changes)}")
    for seconds in (5, 10, 15):
        def ready(host, guest, seconds=seconds):
            return (player_ready(host, start["guest"]["player_id"]) and player_ready(guest, start["host"]["player_id"])
                    and check(host, guest, seconds))

        end = observe(ctx, f"{seconds}s with both player copies and the NPCs ready", ready, after=monotonic() + 5)
        report(end, originals)
        sample(ctx, end, market=market)
        costs(ctx, f"Joined sample ending at {seconds}s", start, end)
        start = end
    return start


def released(sample, quick):
    return (not sample["remaining"] and (not quick or (sample["first_copy"] >= CREATED_ID
            and 0 < sample["left_frame"] <= sample["frames"] - 60
            and sample["left_frame"] < sample["collected_frame"] <= sample["left_frame"] + 2)))


def verify_retirement(ctx, copies=None):
    # A disabled actor can disappear from both process lists while still in Skyrim's form table.
    last = {}
    quick = copies is None

    def sample():
        for who, forms in (copies or {"guest": []}).items():
            request = {"cmd": "retirement", "forms": sorted(forms)}
            if isinstance(forms, dict):
                request["handles"] = {str(form): handle for form, handle in forms.items()}
            last[who] = ctx.player_command(who, request)
        return all(released(row, quick) for row in last.values())

    ctx.wait_for("spawned actors leave the form table", sample, 8, explain=lambda: str(last))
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
    """Orgnar follows the host. Leaving restores the guest's own innkeeper and hidden chicken."""
    fresh(ctx, INN)

    def before_join(host, guest):
        bird = one(guest, "base", CHICKEN)
        if (rendered(bird, "local") and bird["form"] >= CREATED_ID and not any(a["base"] == CHICKEN for a in host)
                and all(rendered(one(rows, "form", ORGNAR), "local") for rows in (host, guest))):
            return bird["form"]

    ctx.console_on("guest", f"player.placeatme {CHICKEN:08X} 1")
    before = observe(ctx, "both games have Orgnar and only the guest has a chicken", before_join)
    originals = residents(before["guest"]["actors"])
    original = one(before["guest"]["actors"], "form", ORGNAR)
    guest_only = one(before["guest"]["actors"], "base", CHICKEN)["form"]
    log(f"[guest] local Orgnar {ORGNAR:08X} and chicken {guest_only:08X}")
    pickup.connect(ctx)
    ctx.console_on("host", f"player.placeatme {CHICKEN:08X} 1")
    joined = observe(ctx, "one placed innkeeper, one hidden chicken and one created copy",
                     lambda h, g: inn(h, g, guest_only))
    report(joined, originals)
    first = one(joined["guest"]["actors"], "form", ORGNAR)
    target = round(one(joined["host"]["actors"], "form", ORGNAR)["position"][0]) + 96
    ctx.console_on("host", f"{ORGNAR:X}.setpos x {target}")
    moved_rows = observe(ctx, f"the same guest model follows Orgnar to x={target} and plays his graph",
                         lambda h, g: moved(first, inn(h, g, guest_only), target))
    actor = one(moved_rows["guest"]["actors"], "form", ORGNAR)
    log(f"[guest] Orgnar reg={actor['registration']} root x={first['root'][0]:.1f} to {actor['root'][0]:.1f} "
        f"sit={actor['sit']} tick={first['graph_tick']} to {actor['graph_tick']}")
    with timings(ctx):
        last = intervals(ctx, originals, sample(ctx, moved_rows),
                         lambda h, g, seconds: playing(first, inn(h, g, guest_only), seconds))

    copies = {who: {a["form"] for a in row["actors"] if a["mode"] == "copy" and a["form"] >= CREATED_ID}
              for who, row in last.items()}
    ctx.player_command("guest", {"cmd": "disconnect"})
    observe(ctx, "the guest's original Orgnar and chicken are local and rendered again",
            lambda h, g: restored(g, original, guest_only, copies["guest"]))
    verify_retirement(ctx, copies)
    status = ctx.player_command("guest", {"cmd": "status"})
    if (not player_loaded(status) or status["player_id"] != 0 or status["line"]["online"] is not False
            or status["session"]["state"] != "disconnected"):
        raise ctx.failure(f"[guest] expected a disconnected game still in the inn, got {status}")


def exterior(ctx):
    """Profile the same midday market solo and together, then load an interior and return."""
    fresh(ctx, MARKET)
    for who in pickup.PLAYERS:
        ctx.console_on(who, "set gamehour to 12")

    def busy(host, guest):
        return len(residents(host) & residents(guest)) >= 20

    with timings(ctx):
        before = observe(ctx, "twenty shared placed NPCs in Whiterun before joining", busy, timeout=20)
        sample(ctx, before, market=True, solo=True)
        solo = observe(ctx, "five seconds in the busy market solo", busy, after=monotonic() + 5)
        sample(ctx, solo, market=True, solo=True)
        costs(ctx, "Solo market", before, solo)
        originals = residents(solo["guest"]["actors"])
        pickup.connect(ctx)

        def crowded(host, guest, seconds=0):
            return (all(a["mode"] == "copy" or not a["model"] for a in guest)
                    and len(originals & adopted(host, guest)) >= 20)

        joined = observe(ctx, "the guest adopts twenty placed NPCs without duplicates", crowded, timeout=20)
        report(joined, originals)
        sample(ctx, joined, market=True)
        costs(ctx, "Join through adoption", solo, joined, standing=False)
        last = intervals(ctx, originals, joined, crowded, market=True)

        # Only interior attachments reach LoadedCell. Give delayed probes a turn before the final sample.
        ctx.both_go(BANNERED_MARE)
        ctx.both_go(MARKET)

        def ready(host, guest):
            return (crowded(host, guest) and player_ready(host, last["guest"]["player_id"])
                    and player_ready(guest, last["host"]["player_id"]))

        returned = observe(ctx, "both players and twenty market copies after the Bannered Mare", ready,
                           after=monotonic() + 5, timeout=20)
        report(returned, originals)
        sample(ctx, returned, market=True)
        costs(ctx, "Bannered Mare and return to the market", last, returned, standing=False)
        if returned["host"]["cell_loads"] <= last["host"]["cell_loads"]:
            raise ctx.failure("[host] no interior load observed during the Bannered Mare trip")
