"""Read and judge the state requested by one MCP or recorded expect step."""
import math
import re
import time

from .inventory import bags
from ..checks import Missing, recorded
from ..checks.items import held
from ..common import INSTANCE
from ..comparisons import describe_world_differences
from ..errors import Inconclusive
from ..evidence import check, sample, until
from ..pace import PACE, played

GAMES = tuple(INSTANCE.items())


def screens(game):
    if game in ("guest", "client"):
        return GAMES[1:]
    return GAMES[:1] if game else GAMES


def worlds(ctx, games):
    """Refresh copy handles and judge both actors against the same live world per screen."""
    pair = ctx.worlds(live=True)
    snapshots = dict(zip(("host", "guest"), pair))
    # A guest-only assertion still maps the guest form through the host's session id.
    for label, world in snapshots.items():
        if not isinstance(world, dict) or not isinstance(world.get("20"), dict):
            raise Missing(f"[{label}] no local player in the live snapshot")
    ctx.refresh_handles(pair)
    return {label: snapshots[label] for label, _ in games}


def actor(ctx, world, name, label):
    if name in ctx.handles() and label not in ctx.handles()[name]:
        return None
    return world.get(str(ctx.resolve(name, label)))


def places(ctx, name, games):
    rows = worlds(ctx, games)
    ids = ctx.handles().get(name)
    if not ids:
        raise Missing(f"unknown handle {name}")
    result = {}
    for label, instance in games:
        ref = ids.get(label)
        row = rows[label].get(str(ref))
        if ref and row is None:
            row = ctx.world_state(instance, [ref]).get(ref)
        if row is None:
            result[label] = None
            continue
        point = row.get("placement", row).get("position")
        if point is None:
            raise Missing(f"[{label}] {name} has no position reading")
        result[label] = point
    return result


def settled(ctx, description, read, problems, seconds):
    """Zero seconds means the recording asked for a single immediate check."""
    if seconds:
        return until(ctx, description, read, problems, seconds)
    try:
        row = read()
    except Missing as error:
        raise Inconclusive(f"{description}: {error}") from error
    return check(ctx, description, row, problems)


def items(ctx, name, seconds):
    def read():
        return {who: ctx.container_items(game, ctx.resolve(name, who)) for who, game in GAMES}

    def differences(rows):
        host, guest = rows["host"], rows["guest"]
        if not isinstance(host, dict) or not isinstance(guest, dict):
            raise Missing(f"unreadable contents: {rows}")
        return [] if host == guest else [ctx.item_differences(host, guest, "host", "guest")]

    rows = settled(ctx, f"{name}: holds the same in both games", read, differences, seconds)
    return {"items": len(rows["host"])}


def object_graph(ctx, name, field, value, seconds):
    def graphs():
        rows = {}
        for who, game in GAMES:
            ref = ctx.resolve(name, game)
            rows[who] = (ctx.world_state(game, [ref]).get(ref) or {}).get("graph")
        return rows

    row = until(ctx, f"{name}: its graph agrees", graphs, lambda rows: recorded.graphs(rows, field, value), seconds or 5)
    return {"graph": row["host"]}


def trespass(ctx, value, seconds):
    def read():
        return {who: ctx.crime_command(game, "trespass_state", actor=0x14) for who, game in GAMES}

    def differences(rows):
        return recorded.values({who: row.get("trespass") for who, row in rows.items()}, value, "trespass")

    rows = until(ctx, "both games agree on trespass", read, differences, seconds or 5)
    return {"trespass": rows["host"]["trespass"]}


def bounty(ctx, name, minimum, seconds):
    faction = f"{int(name, 16):X}"

    def read():
        both = ctx.party_bounty()
        return {who: sum(both[who].get(faction, [0, 0])) for who, _ in GAMES}

    rows = until(ctx, f"{name}: the party's bounty", read, lambda r: recorded.bounty(r, minimum), seconds or 5)
    return {"bounty": rows}


def stacks(ctx, game, **needed):
    reply = ctx.game(game).rpc({"cmd": "item_stacks", "object": 0x14})
    rows = reply.get("stacks") if isinstance(reply, dict) and reply.get("ok") else None
    fields = {"item": int, "count": int, **needed}
    if not isinstance(rows, list) or any(
            not isinstance(row, dict) or any(type(row.get(key)) is not kind for key, kind in fields.items())
            for row in rows):
        raise Missing(f"[{game or 'host'}] incomplete stack list")
    return rows


def stolen(ctx, name, game, of, minimum, seconds):
    instance = "client" if game in ("guest", "client") else ""
    item, owner = int(name, 16), int(of, 16)

    def count():
        return sum(s["count"] for s in stacks(ctx, instance, owner=int) if s["item"] == item and s["owner"] == owner)

    n = until(ctx, f"[{game or 'host'}] the player's {name} is {of}'s", count,
              lambda n: [] if n >= minimum else [f"holds {n}, expected at least {minimum}"], seconds or 5)
    return {"stolen": n}


def party_tag(ctx, name, seconds):
    item = int(name, 16)

    def names():
        rows = {}
        for who, game in GAMES:
            held = [s for s in stacks(ctx, game, name=str) if s["item"] == item]
            total = ctx.item_count(game, 0x14, item)
            count = sum(s["count"] for s in held)
            if type(total) is not int or count > total:
                raise Missing(f"[{who}] read {total} items but {count} in stacks")
            # Items outside the extra data lists have the plain base name.
            rows[who] = [s["name"] for s in held] + ([""] if count < total else [])
        return rows

    rows = until(ctx, f"{name}: every player carries it as a party item", names, recorded.party_names, seconds or 5)
    return {"party_tag": rows}


def party_carry(ctx, name, expected, seconds):
    item = int(name, 16)
    rows = until(ctx, f"{name}: both bags and the guest record show {expected}", lambda: bags(ctx, item),
                 lambda row: held(row, host=expected, guest=expected), seconds or 5)
    return {"party_carry": rows}


def wears(ctx, name, of, value, seconds):
    def worn(who):
        game = "client" if who in ("guest", "client") else ""
        return {s["item"] for s in stacks(ctx, game, worn=bool, worn_left=bool) if s["worn"] or s["worn_left"]}

    try:
        wanted = {int(v, 16) if isinstance(v, str) else int(v) for v in value} if value else worn(of)
    except Missing as error:
        raise Inconclusive(str(error)) from error
    if not wanted:
        raise Inconclusive(f"{of} has no equipment to compare")
    until(ctx, f"[{name}] matching equipment", lambda: worn(name),
          lambda seen: [f"missing {item:X}" for item in sorted(wanted - seen)], seconds or 5)
    return {"wears": sorted(f"{item:X}" for item in wanted)}


def eye(ctx, name, value, seconds):
    def differences(rows):
        return recorded.values({who: row.get("shows") for who, row in rows.items()}, value, "stealth eye")

    return {"eye": until(ctx, f"{name}: one eye in both games", lambda: ctx.eyes(name), differences, seconds or 2)}


def stage(ctx, name, expected, seconds):
    numeric = name[:1].isdigit() and re.fullmatch(r"(?:0x)?[0-9a-f]{1,8}", name, re.I)

    def read(game):
        if numeric:
            return ctx.quest_stage(game, int(name, 16))
        printed = " ".join(ctx.console_on(game, f"getstage {name}") or [])
        found = re.search(r">>\s*(-?[\d.]+)", printed)
        return float(found.group(1)) if found else None

    label = f"{name} at stage {expected:g} in both games"
    def differences(rows):
        issues = recorded.values(rows, expected, "stage")
        return [f"{issue} (observed {rows})" for issue in issues]

    rows = settled(ctx, label, lambda: {who: read(game) for who, game in GAMES}, differences, seconds)
    return {"stages": rows}


def agreement(ctx, name):
    refs = tuple(ctx.handles().get(name, {}).values())
    if name != "all" and not refs:
        raise Inconclusive(f"{name}: no reference to compare")
    issues = ctx.check_desync(known=getattr(ctx, "SCENE_KNOWN", ()))
    actor = [issue for issue in issues if name == "all" or any(f"{ref:08X}" in issue for ref in refs)]

    def named(label):
        # A created reference has its id in brackets. A placed one starts with the id.
        return name == "all" or any(label.startswith(f"{ref:X} ") or f"({ref:X} on " in label for ref in refs)

    notes = []
    differences = ctx.check_world(getattr(ctx, "SCENE_KNOWN_WORLD", set()), notes=notes)
    world = {label: fields for label, fields in differences.items() if named(label)}
    problems = actor + describe_world_differences(world, 8)
    sample(ctx, f"{name}: actor and world", dict(refs=refs, actors=actor, world=world), problems)
    if problems:
        raise ctx.failure(f"{name}: the games disagree: " + " | ".join(problems[:8]))
    return {"agree": True, "notes": notes}


def rest(ctx, name, game, other, within, seconds):
    point = getattr(ctx, "REPRO_RESTS", {}).get((name, other))
    if point is None:
        raise Inconclusive(f"{name}: no rest seen in the {other}'s game (wait_rest first)")
    end = played() + seconds
    while True:
        body = ctx.body_of("client" if game == "guest" else "", ctx.resolve(name, game))
        place = body and body.get("position")
        check(ctx, f"{name}: the {game}'s stays where the {other}'s rested", place,
              lambda row: recorded.position(row, point, within))
        if played() >= end:
            return {"off": round(math.dist(place, point), 2)}
        PACE.watch(ctx.games)
        time.sleep(0.1)


def weather_fade(ctx, game, value, seconds):
    instance = "" if game in ("host", "") else "client"
    changes, cuts, before, unheld = 0, [], ctx.sky(instance), 0
    given = {before["override"], before["weather"]} - {0}  # a guest's: what the host gave it
    # Fades shorter than a read at a high time scale: cuts are judged at a normal one only.
    judge_cuts = ctx.calendar("").get("scale", 20) <= 100
    end = played() + (seconds or 20)
    want = (value or [1])[0]
    while played() < end and (not want or changes < want):  # value [0]: watched all through
        now = ctx.sky(instance)
        given.add(now["override"])
        # A guest's held weather lapsed: gone on consecutive reads (mid-fade the engine may drop it for a frame,
        # held again the next by GuestEngine::HoldWeather; no change starts mid-fade, 26231)
        unheld = unheld + 1 if instance and not now["override"] else 0
        if unheld >= 3:
            cuts.append(f"its held weather lapsed (showing {now['weather']:X})")
            break
        if now["weather"] != before["weather"]:
            changes += 1
            if judge_cuts and now["last"] != before["weather"]:
                cuts.append(f"{before['weather']:X} -> {now['weather']:X} (fading out {now['last']:X}, at {now['pct']:.2f})")
            # A guest shows only weathers the host gave it: never its own game's roll (an expired override)
            if instance and now["weather"] not in given:
                cuts.append(f"{before['weather']:X} -> {now['weather']:X}, its own roll: given {sorted(given)}")
        before = now
        PACE.watch(ctx.games)
        time.sleep(0.05)
    sample(ctx, f"[{game or 'host'}] weather changes", dict(changes=changes, held=sorted(given), sky=before), cuts)
    if cuts:
        raise ctx.failure(f"[{game or 'host'}] weather cut, not faded: {'; '.join(cuts)}")
    if changes < (value or [1])[0]:
        raise ctx.failure(f"[{game or 'host'}] its weather changed {changes} times in {seconds or 20} s, not {(value or [1])[0]}")
    return {"changes": changes, "sky": before}


def graph(ctx, name, within, field, value, seconds):
    owner, seconds = ctx.resolve(name, "host"), seconds or 60.0
    watch = ctx.graph_watch_start(0.25, within, {owner}, field, strict=True)
    try:
        watch["stop"].wait(seconds)
    finally:
        watch["stop"].set()
        watch["thread"].join(10)
    if watch["thread"].is_alive():
        raise Inconclusive(f"{name}: graph observer did not stop")
    if error := watch["state"]["error"]:
        raise ctx.failure(f"{name}: the graph watch stopped: {error}")
    first, last, reads = watch["seen"].get(owner, (0.0, 0.0, 0))
    failed = watch["failed"].get(owner, 0)
    gap = watch["gaps"].get(owner, 0.0)
    changed, entered = watch["changes"].get(owner, 0), watch["entered"].get(owner, 0)
    runs = watch["apart"].finish(time.time())
    sample(ctx, f"{name}: graph watch", dict(seconds=seconds, first=first, last=last, reads=reads, failed=failed,
                                           changes=changed, entered=entered, gap=gap, apart=runs))
    # Read through the interval (a second's slack), once a second at least: a pair lost early is no pass.
    if reads < max(1.0, seconds) or last - first < seconds - 1.0:
        raise ctx.failure(f"{name}: owner and copy both read {reads} times over {last - first:.1f} of {seconds:g} s "
                          f"({failed} failed)")
    if gap >= within:
        raise ctx.failure(f"{name}: {gap:.1f} s without a reading of both graphs ({failed} failed): a run apart could hide there")
    if field and entered < int(value or 1):
        raise ctx.failure(f"{name}: the owner entered {field} {entered} times, fewer than {int(value or 1)}: nothing to follow")
    if not field and value and changed < int(value):
        raise ctx.failure(f"{name}: the owner's graph changed {changed} times, fewer than {int(value)}: nothing to follow")
    if runs:
        raise ctx.failure(f"{name}: owner and copy graphs apart for {within:g} s or more: " + " | ".join(
            f"{run['seconds']:.1f} s, owner {run.get('owner_only')}, copy {run.get('copy_only')}" for run in runs[:3]))
    return {"samples": watch["apart"].samples, "owner_changes": changed, **({"entered": entered} if field else {}), "failed": failed}
