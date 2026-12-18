"""Arrivals, water, clock intervals and the party's longer journeys."""
import math

from . import Missing, compare_each, difference
from .chest import item_counts
from .dialogue import voice
from .inventory import balances, equals, equipped, integer, number, point
from .session import differences, field

PLAYERS = ("host", "guest")
BLESSING = 0xFB99A
DISPELLED = 0x40000


def cell(value, label="cell"):
    if integer(value, label) <= 0:
        raise Missing(f"{label} has no loaded cell")
    return value


def leaving(row, before):
    """A door's load has begun: its loading screen is up, or the next cell is already there."""
    return [] if "Loading Menu" in row["menus"] or row["cell"] not in (None, before) else ["still in the first cell"]


def changed(current, before):
    return [f"still in cell {before}"] if cell(current) == cell(before, "starting cell") else []


SHOWN_WITHIN_MS = 1000  # the copy deadline (general/arriving-later R6)
SHOWN_AT = 16.0  # units between a copy when shown and its player where its own game arrived


def shown_on_arrival(events, start):
    """events: each game's arrival journal since the departure; start: each player's cell before it. Each game
    first shows the other player after that player's own game arrived (`arrived`: a new cell, 3D, no loading
    screen), within SHOWN_WITHIN_MS of both being there, and where that player stands."""
    arrived, shown = {}, {}
    for who in PLAYERS:
        journal = [e for e in events[who] if isinstance(e, dict)]
        arrived[who] = next((e for e in journal if e.get("kind") == "arrived" and e.get("cell") != start[who]), None)
        shown[who] = next((e for e in journal if e.get("kind") == "copy_shown"), None)
    problems = [f"[{who}] has not arrived" for who in PLAYERS if not arrived[who]]
    problems += [f"[{who}] does not show the other player" for who in PLAYERS if not shown[who]]
    if problems:
        return problems
    for who, other in zip(PLAYERS, reversed(PLAYERS)):
        at = field(shown[who], "ms", int)
        early = field(arrived[other], "ms", int) - at
        if early > 0:
            problems.append(f"[{who}] showed the {other} {early} ms before the {other}'s own game arrived")
        late = at - max(field(arrived[who], "ms", int), field(arrived[other], "ms", int))
        if late > SHOWN_WITHIN_MS:
            problems.append(f"[{who}] showed the {other} {late} ms after both arrived, limit {SHOWN_WITHIN_MS}")
        apart = math.dist(point(shown[who].get("position"), "copy")[:2], point(arrived[other].get("position"), who)[:2])
        if apart > SHOWN_AT:
            problems.append(f"[{who}] showed the {other} {apart:.0f} units from where it stands, limit {SHOWN_AT:.0f}")
    return problems


def together(pair, *, same_cell=True):
    problems = []
    if same_cell:
        host, guest = (cell(pair[who].get("cell"), who) for who in PLAYERS)
        if host != guest:
            problems.append(f"host in cell {host:X}, guest in {guest:X}")
    for who in PLAYERS:
        if not field(pair[who], "others", list):
            problems.append(f"[{who}] no visible copy of the other player")
    return problems


def same_view(pair):
    a, b = pair["host"], pair["guest"]
    problems = difference("guest camera mode", field(b, "state", int), field(a, "state", int))
    yaw = abs((field(a, "yaw", int, float) - field(b, "yaw", int, float) + 180) % 360 - 180)
    pitch = abs(field(a, "pitch", int, float) - field(b, "pitch", int, float))
    gap = math.dist(point(a.get("position"), "host camera"), point(b.get("position"), "guest camera"))
    for key, delta, limit in (("yaw", yaw, 2), ("pitch", pitch, 2), ("position", gap, 15)):
        if delta >= limit:
            problems.append(f"camera {key} differs by {delta:.2f}, expected under {limit}")
    return problems


def nearby(row, limit):
    gap = math.dist(point(row.get("position"), "player"), point(row.get("target"), "destination"))
    return [] if gap <= limit else [f"arrived {gap:.1f} units from destination, expected at most {limit}"]


def at_door(pair, limit):
    return [f"[{who}] {p}" for who in PLAYERS for p in nearby(pair[who], limit)]


def floor(ray):
    if not field(ray, "hit", bool):
        return ["ray did not reach the floor"]
    point(ray.get("point"), "floor hit")
    return []


def watched(players, sampled):
    if not isinstance(players, list):
        raise Missing("no jitter observations")
    for actor in players:
        field(actor, "cell_changes", int)
        field(actor, "cell_frames", int)
    if any(a["cell_changes"] and a["cell_frames"] >= sampled for a in players):
        return []
    return [f"no player copy watched for {sampled} frames after changing cells: {players}"]


def races(found, frames):
    problems = []
    for game, actors in found.items():
        for actor in actors:
            if field(actor, "copy", bool) and field(actor, "sweep", int) > frames:
                problems.append(f"[{game}] copy {actor['id']} raced {actor['sweep']} frames, limit {frames}, "
                                f"{actor['warps']} warps: {actor['race']}")
    return problems


def _lines(lines, current):
    """Count a sound once it plays. The handle can outlive playback and its duration can arrive later."""
    if field(current, "seconds", int, float) <= 0 or field(current, "sound", int) == -1:
        return lines
    sound, duration = current["sound"], field(current, "duration_ms", int)
    found = {line["sound"]: line["duration_ms"] for line in lines}
    found[sound] = max(found.get(sound, 0), duration)
    return [dict(sound=s, duration_ms=d) for s, d in found.items()]


def dive_sample(before, row):
    """Return a new summary so later polls cannot change the saved earlier observation."""
    package = field(row["copy"], "package", int)
    health = round(field(row["copy"], "health", int, float))
    return dict(lines={who: _lines(before["lines"][who], field(row[who], "voice", dict))
                       for who in ("owner", "copy")},
                packages=sorted(set(before["packages"]) | {package}),
                healths=sorted(set(before["healths"]) | {health}))


def submerged(row, seconds):
    elapsed = field(row["owner"]["water"], "seconds_under", int, float)
    return [] if elapsed >= seconds else [f"head under for {elapsed:.2f}s, expected at least {seconds}s"]


def surfaced(row):
    problems = differences(row["owner"]["water"], {"head_under": False}, "owner ")
    if not row["seen"]["lines"]["owner"]:
        problems.append("owner has not gasped")
    return problems


def lines_over(row):
    problems = differences(row["copy"]["water"], {"head_under": False}, "copy ")
    for who in ("copy", "owner"):
        problems += [f"{who} {issue}" for issue in voice(row[who]["voice"], playing=False)]
    return problems


def dive(row, idle, surface):
    seen = row["seen"]
    owner, copy = (seen["lines"][who] for who in ("owner", "copy"))
    problems = []
    if len(owner) != 1:
        problems.append(f"owner's lines {owner}, expected one gasp")
    if len(copy) != 1 or not owner or copy[0]["duration_ms"] != owner[0]["duration_ms"]:
        problems.append(f"copy's lines {copy}, expected just the owner's gasp {owner}")
    if seen["packages"] != [idle]:
        problems.append(f"copy's packages {seen['packages']}, expected only {idle} (Surface is {surface})")
    health = row["owner"].get("health")
    try:
        problems += difference("copy health readings", seen["healths"], [round(number(health, "owner health"))])
        if any(line["duration_ms"] <= 0 for line in owner + copy):
            raise Missing("no measured gasp duration")
    except Missing as error:
        if not problems:
            raise
        problems.append(str(error))
    return problems


def hours(clock):
    return 24 * field(clock, "raw_days", int, float) + field(clock, "hour", int, float)


def hour_agreement(rows):
    host, guest = (field(rows[who], "hour", int, float) for who in PLAYERS)
    return [] if abs(host - guest) <= 0.1 else [f"guest hour {guest:g}, expected {host:g} ± 0.1"]


def clock(value):
    hours(value)
    return []


def advanced(after, before):
    elapsed = hours(after) - hours(before)
    return [] if elapsed >= 0.5 else [f"fast travel passed only {elapsed:.2f} h"]


def equal_trips(trips):
    """A trip takes at least half an hour, so counting one twice is far outside ordinary play time."""
    host, guest = (hours(trips[who]["after"]) - hours(trips[who]["before"]) for who in PLAYERS)
    return [] if abs(host - guest) <= 0.25 else [f"host's trip took {host:.2f} h, guest's {guest:.2f} h"]


def blessing(effects):
    active = []
    for effect in effects:
        if field(effect, "spell", int) != BLESSING or field(effect, "flags", int) & DISPELLED:
            continue
        if 0 <= field(effect, "elapsed", int, float) < field(effect, "duration", int, float):
            field(effect, "effect", int)
            active.append(effect)
    return max(active, key=lambda e: (e["duration"], e["effect"]), default=None)


def timer(status):
    """Read the blessing and the process clock from the same native frame."""
    game = field(status, "game", dict)
    clock = field(game, "time", dict)
    seconds, scale = field(game, "process_seconds", float, int), field(clock, "scale", float, int)
    if seconds < 0 or scale <= 0:
        raise Missing(f"invalid process_seconds {seconds} or time scale {scale}")
    player = field(field(status, "world", dict), "20", dict)
    effect = blessing(field(player, "effects", list))
    if not effect:
        return None
    return dict(process=seconds, effect=effect["effect"], duration=effect["duration"],
                elapsed=effect["elapsed"], scale=scale, hour=hours(clock),
                paused=game.get("pauses"), remaining=game.get("sleep_seconds"))


def blessing_active(row, active=True):
    return [f"[{who}] blessing {BLESSING:X} {'missing or expired' if active else 'still active'}"
            for who, timer in row.items() if (timer is not None) != active]


def walking(row):
    start, now = point(row["start"], "starting position"), point(row["position"], "guest position")
    moved = math.dist(start[:2], now[:2])
    problems = [] if moved >= 64 else [f"guest walked {moved:.1f} units, expected at least 64"]
    for who in PLAYERS:
        elapsed = row["now"][who]["process"] - row["before"][who]["process"]
        if elapsed < 1.5:
            problems.append(f"[{who}] clock advanced {elapsed:.2f}s, expected at least 1.5s")
    return problems


def countdown(pair):
    return [f"[{who}] not paused between wait steps" for who in PLAYERS
            if not field(pair[who], "paused", int) or not field(pair[who], "remaining", int, float)]


def paused(row):
    problems = []
    for who in PLAYERS:
        before, after = row["before"][who], row["after"][who]
        for key in ("process", "elapsed", "effect", "duration"):
            if before[key] != after[key]:
                problems.append(f"[{who}] {key} changed while paused: {before[key]} -> {after[key]}")
    return problems


def still(row):
    """Long enough within one step of the wait for a running clock to show."""
    if row["elapsed"] < 0.2:
        return countdown(row["after"]) or ["need 0.2 seconds within one countdown step"]
    return []


def timer_deltas(before, after, wall, *, wait_hours=0, leader=None):
    """40485 includes rest in 41337. Only 40445's leader gets extra time outside the clock."""
    scale = field(before["host"], "scale", float, int)
    if scale <= 0:
        raise Missing("invalid host time scale")
    for pair in (before, after):
        for who in PLAYERS:
            for key in ("process", "elapsed", "effect", "duration", "scale"):
                field(pair[who], key, int, float)
    process = {who: after[who]["process"] - before[who]["process"] for who in PLAYERS}
    effects = {who: after[who]["elapsed"] - before[who]["elapsed"] for who in PLAYERS}
    calendar = (field(after["host"], "hour", int, float) - field(before["host"], "hour", int, float)) * 3600 / scale
    trip = calendar - process["host"] if leader else 0
    estimate = process["host"] + (trip if leader == "guest" else 0)
    summary = (f"wall {wall:.2f}s, scale {scale:g}, calendar/scale {calendar:.2f}s, trip {trip:.2f}s, "
               f"host clock/effect {process['host']:.2f}/{effects['host']:.2f}s, "
               f"guest clock/effect {process['guest']:.2f}/{effects['guest']:.2f}s, "
               f"host estimate for guest {estimate:.2f}s (error {estimate - effects['guest']:+.2f}s)")
    problems = []
    if leader and trip * scale < 1800:
        problems.append("less than half an hour skipped on the trip")
    if wait_hours and not math.isclose(calendar, process["host"], abs_tol=1):
        problems.append("wait advanced the calendar and host clock differently")
    waited = wait_hours * 3600 / scale
    for who in PLAYERS:
        start, end = before[who], after[who]
        if start["scale"] != scale:
            problems.append(f"[{who}] starting scale {start['scale']}, host {scale}")
        for key in ("scale", "effect", "duration"):
            if start[key] != end[key]:
                problems.append(f"[{who}] {key} changed from {start[key]} to {end[key]}")
        # Wall time bounds ordinary play. Loads can stop each clock for different lengths.
        if not max(0, waited - 0.05) <= process[who] <= waited + wall + 1:
            problems.append(f"[{who}] unexpected process clock advance {process[who]:.2f}s")
        if not wait_hours and not leader and min(process[who], effects[who]) < 0.5:
            problems.append(f"[{who}] no sustained ordinary play")
        expected = process[who] + (trip if who == leader else 0)
        if effects[who] < 0 or not math.isclose(effects[who], expected, abs_tol=0.5):
            problems.append(f"[{who}] expected {expected:.2f}s on the blessing, got {effects[who]:.2f}s")
    return summary, problems


def kept(row, key, *, name=None, items=None, spells=(), race=None):
    """The host's record of one character. An omitted entry in a readable item list means zero. Its spells are what
    the character itself knows (added and its saved base's); its race brings the race's own."""
    if not row:
        return [f"host has no kept character {key}"]

    def fact(part):
        kind, form = part
        if kind == "name":
            return equals(row.get("name"), name, "kept name")
        if kind == "race":
            return equals(field(row, "race", str), f"0:{race:X}", "kept race")
        if kind == "spell":
            return [] if f"0:{form:X}" in field(row, "spells", list) else [f"kept character lacks spell {form:X}"]
        return equals(field(row, "items", dict).get(f"0:{form:X}", 0), items[form], f"kept {form:X}")

    return compare_each([*([("name", None)] if name else []), *([("race", None)] if race else []),
                         *(("item", item) for item in items or ()),
                         *(("spell", spell) for spell in spells)], fact)


def dressed(row, clothes):
    """Each game's own reading of what the guest has on."""
    return compare_each([(who, item) for who in ("guest", "host") for item in clothes],
                        lambda part: [f"{part[0]} {p}" for p in equipped(row.get(part[0]), part[1], True)])


def killer(value):
    return [] if integer(value, "killer") else ["no killer recorded"]


def action_finished(row, hand):
    if field(row, "missing", list):
        raise Missing(f"unreadable graph variables {row['missing']}")
    if hand is None:
        return differences(row.get("values"), dict(IsAttacking=False, bIsSynced=False))
    states = field(row, "casters", list)
    if len(states) <= hand:
        raise Missing("no right-hand caster state")
    return (equals(states[hand], 0, "right-hand caster") +
            differences(row.get("values"), dict(IsCastingRight=False)))


def guest_paid(row, before):
    problems = balances(row)
    now = row["guest"]
    if now >= before:
        problems.append(f"guest gold {before} -> {now}, expected a decrease")
    return problems


def funded(row, amount):
    return balances(row) + [f"{who} carries {row[who]} gold, expected at least {amount}" for who in PLAYERS if row[who] < amount]


def purchased(row, gold):
    before = item_counts(row.get("before"), "guest before barter")
    after = item_counts(row.get("after"), "guest after barter")
    return {item: count for item, count in after.items() if item != gold and count > before.get(item, 0)}


def reload_timing(row, previous=None, *, joined=False):
    world = field(row, "world", int)
    if previous is None:
        if not world:
            raise Missing("no starting guest world")
        return []
    problems = ["unchanged guest join timings"] if row == previous else []
    if joined:
        if world == previous["world"] or not world:
            problems.append(f"expected a new guest world after {previous['world']}, got {world}")
        problems += differences(row, dict(from_store=True, outcome="joined"))
    return problems


def separation(row):
    return math.dist(point(row.get("player"), "local position")[:2], point(row.get("other"), "copy position")[:2])


def stacked(row):
    gap = separation(row)
    return [] if gap < 30 else [f"players {gap:.2f} units apart, expected under 30 on arrival"]


def clear(row, limit):
    gap = separation(row)
    return [] if gap > limit else [f"players {gap:.2f} units apart, expected over {limit}"]


def walk_back(row):
    if row["closest"] >= 80:
        return [f"never approached the other player, closest {row['closest']:.2f}"]
    if row["gap"] <= 120 and row["still"] < 0.5:
        return [f"still moving {row['gap']:.2f} units from the other player"]
    return []


def collision(row):
    return [] if row["closest"] >= 30 else [f"walked through the other player, closest {row['closest']:.2f} units"]


def gait(row, distance, ratio):
    problems = {}
    walked = 0
    for form, actor in row.items():
        units = field(actor, "travelled", int, float)
        feet = field(actor, "feet", int, float)
        if units < distance:
            continue
        if feet >= ratio * units:
            walked = max(walked, units)
        else:
            problems[form] = (f"{actor['role']} {int(form):08X} {actor['name']} moved {units:.0f} units in 2s, "
                              f"its feet {feet:.0f} (drawn steps {actor['frames']}, culled {actor['hidden_frames']}, "
                              f"process level {actor['process_level']}, package {actor['package_type']})")
    return walked, problems
