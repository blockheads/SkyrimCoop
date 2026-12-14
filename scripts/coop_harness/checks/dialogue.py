"""Replay the two dialogue managers, their movies and the effects of a choice."""
import math

from . import Missing
from .barter import difference
from .inventory import balances, number, point as coordinates


def field(row, key, kind=int):
    value = row.get(key) if isinstance(row, dict) else None
    if type(value) is not kind:
        raise Missing(f"unreadable {key} ({value!r})")
    return value


def expect(label, value, wanted):
    if type(wanted) in (float, int):
        number(value, label)
    elif type(value) is not type(wanted):
        raise Missing(f"unreadable {label} ({value!r})")
    return difference(label, value, wanted)


def position(point):
    return coordinates(point, "position")


def options(state):
    rows = field(state, "options", list)
    for option in rows:
        field(option, "topic")
        field(option, "info")
        field(option, "text", str)
    return rows


def lines(state):
    return [(o["topic"], o["info"], o["text"]) for o in options(state)]


def shared_list(rows):
    host, guest = lines(rows["host"]), lines(rows["guest"])
    problems = [] if host else ["host has no options"]
    return problems + difference("guest options in order", guest, host)


def offered(state, topic, *, info=None, present=True):
    shown = [o["info"] for o in options(state) if o["topic"] == topic]
    if (info in shown if info is not None else bool(shown)) == present:
        return []
    want = f"INFO {info:X}" if info is not None else "an option" if present else "no option"
    return [f"topic {topic:X} expected {want}, listed INFOs {shown}"]


def talking(state, speaker, *, menu=True, listed=False):
    problems = difference("speaker", field(state, "speaker"), speaker)
    if menu is not None:
        problems += difference("dialogue menu", field(state, "menu", bool), menu)
    if listed and not options(state):
        problems.append("no dialogue options")
    return problems


def movie(state, *, progress=True):
    swf = field(state, "swf", dict)
    problems = difference("movie state", field(swf, "state"), 1)
    if progress:
        problems += difference("allow progress", field(swf, "allow_progress"), 1)
    return problems


def pick_ready(state):
    return movie(state) + difference("speaker talking", field(state, "speaker_talking", bool), False)


def cursor(state):
    return field(field(state, "swf", dict), "cursor_index")


def selection(state):
    if not field(state, "menu", bool):
        return ["dialogue menu closed before selection"]
    index, shown = cursor(state), options(state)
    if not 0 <= index < len(shown):
        return [f"cursor {index} outside {len(shown)} options"]
    return [] if shown[index]["info"] else [f"selected row {index} has no INFO"]


def ended(rows, *, released=False):
    problems = []
    for who in ("host", "guest"):
        row = field(rows, who, dict)
        problems += difference(f"{who} speaker", field(row, "speaker"), 0)
        problems += difference(f"{who} menu", field(row, "menu", bool), False)
        if released:
            problems += difference(f"{who} conversation", field(field(row, "shared", dict), "id"), 0)
    return problems


def followed(rows, npc, copy):
    """A goodbye clears both managers. Otherwise compare every field of the next list."""
    host, guest = rows["host"], rows["guest"]
    if not field(host, "speaker"):
        return ended(rows)
    problems = talking(host, npc, menu=None, listed=True)
    problems += talking(guest, copy)
    for who, row in rows.items():
        if who == "guest" or field(row, "menu", bool):
            problems += [f"{who} {p}" for p in movie(row)]
    return problems + difference("guest next options", options(guest), options(host))


def guest_turn(turn):
    field(turn, "id")
    field(turn, "step")
    visitor = field(turn, "target")
    problems = [] if visitor > 1 else [f"expected a guest target, got {visitor}"]
    return problems + difference("participants", field(turn, "participants", list), [visitor])


def current_turn(turn):
    field(turn, "step")
    field(turn, "list")
    return [] if field(turn, "id") else ["no current conversation"]


def turn_problems(current, before, steps=1):
    problems = difference("conversation", field(current, "id"), field(before, "id"))
    if not before["id"]:
        problems.append("no original conversation")
    problems += difference("step", field(current, "step"), field(before, "step") + steps)
    if not steps:
        problems += difference("list", field(current, "list"), field(before, "list"))
    return problems


def guest_line(host, turn, npc, visitor, info):
    shared = field(host, "shared", dict)
    return (talking(host, npc, menu=False) + difference("spoken INFO", field(host, "current_info"), info)
            + turn_problems(shared, turn) + difference("picker", field(shared, "target"), visitor))


def recruitment(rows, npc, copy, visitor, topic):
    host, guest = rows["host"], rows["guest"]
    turn = field(guest, "shared", dict)
    problems = talking(host, npc, menu=False) + difference("host manager open", field(host, "open", bool), True)
    problems += talking(guest, copy) + pick_ready(guest)
    if not field(turn, "id"):
        problems.append("no shared conversation")
    problems += difference("guest turn", turn, field(host, "shared", dict))
    problems += difference("participants", field(turn, "participants", list), [visitor])
    choices = [(i, o["info"]) for i, o in enumerate(options(guest))
               if o["topic"] == topic and o["info"] and o["text"]]
    if len(choices) != 1:
        problems.append(f"expected one guest recruitment line, found {choices}")
    return problems, choices


def recruited(rows, npc):
    problems = []
    host, guest = rows["host"], rows["guest"]
    for who, row in rows.items():
        if not field(row, "ready", bool):
            problems.append(f"{who} follower unavailable")
            continue
        problems += difference(f"{who} member", field(row, "member", bool), True)
        if who == "host":
            problems += difference("host follower", field(host, "human"), npc)
            problems += difference("host teammate", field(host, "teammate", bool), True)
        if guest.get("ready") is True:
            problems += difference(f"{who} leader", field(row, "leader"), field(guest, "player"))
    return problems


def switched(rows, npc, copy, previous):
    host, guest = rows["host"], rows["guest"]
    problems = difference("host journal open", field(rows, "journal", bool), False)
    for who, speaker in (("host", npc), ("guest", copy)):
        problems += [f"{who} {p}" for p in talking(rows[who], speaker) + movie(rows[who], progress=False)]
    turn = field(host, "shared", dict)
    if field(turn, "id") in (0, previous):
        problems.append(f"conversation {turn['id']} did not replace {previous}")
    problems += difference("forced greeting", field(turn, "forced", bool), True)
    problems += difference("participant count", len(field(turn, "participants", list)), 2)
    return problems + difference("guest turn", field(guest, "shared", dict), turn)


def overshot(state, before, steps):
    """A replacement conversation or an extra answer cannot settle back to the requested turn."""
    turn = field(state, "shared", dict)
    if field(turn, "id") not in (0, field(before, "id")):
        return True
    return field(turn, "step") > field(before, "step") + steps


def winning(host, before, requested):
    turn = field(host, "shared", dict)
    problems = turn_problems(turn, before)
    picker, text = field(turn, "target"), field(turn, "picked", str)
    choice = requested.get(picker, requested.get(str(picker)))
    if not choice:
        return problems + [f"no request by player {picker}"]
    problems += difference("spoken INFO", field(host, "current_info"), choice["info"])
    if not text or (choice["text"] != text and not choice["text"].startswith(text + " [")):
        problems.append(f"spoken text {text!r}, requested {choice['text']!r}")
    return problems


def restored(rows, before, steps):
    problems = []
    for who in ("host", "guest"):
        state = field(rows, who, dict)
        issues = difference("menu", field(state, "menu", bool), True) + pick_ready(state)
        issues += turn_problems(field(state, "shared", dict), before, steps)
        problems += [f"{who} {p}" for p in issues]
    host, guest = (field(rows[who], "options", list) for who in ("host", "guest"))
    if not host:
        problems.append("host has no options")
    for option in host + guest:
        field(option, "info")
    return problems + difference("guest options", guest, host)


def rendered(rows, text):
    return [p for who, shown in rows.items() for p in expect(f"{who} rendered choice", shown, text)]


def highlights(rows, expected):
    return [p for who, index in expected.items()
            for p in difference(f"{who} highlight", cursor(rows.get(who)), index)]


def after_frames(frame, start, frames):
    return [] if number(frame, "frame") > start + frames else [f"advanced {frame - start} frames, need > {frames}"]


def walk(row, start, limit, *, returning=False):
    moved = math.dist(position(row["position"])[:2], position(start)[:2])
    if (moved < limit if returning else moved > limit):
        return []
    return [f"distance {moved:.1f}, expected {'<' if returning else '>'} {limit}"]


def stayed(rows):
    problems = []
    for who, pair in rows.items():
        moved = math.dist(position(pair["before"])[:2], position(pair["after"])[:2])
        if moved > 5:
            problems.append(f"{who} moved {moved:.1f} units, limit 5")
    return problems


def bearing(player, speaker):
    return math.atan2(speaker[0] - player[0], speaker[1] - player[1])


def gap(viewer):
    return math.dist(position(viewer.get("position"))[:2], position(viewer.get("speaker"))[:2])


def angle(view, yaw):
    return abs(math.remainder(number(view.get("yaw"), "yaw") - yaw, math.tau))


def faced(view, heading):
    return [] if angle(view, heading) < 0.1 else [f"yaw {view['yaw']} outside 0.1 of {heading}"]


def stationary(before, after):
    moved = math.dist(position(before.get("position")), position(after.get("position")))
    problems = [] if moved <= 5 else [f"host moved {moved:.1f}, limit 5"]
    if angle(after, before["yaw"]) > 0.1:
        problems.append(f"host turned from {before['yaw']} to {after['yaw']}")
    return problems


def same_step(turn, before):
    return turn_problems(turn, before, 0) + [
        p for k in ("speaker", "life") for p in difference(k, field(turn, k), field(before, k))]


def together(rows, npc, copy, subject, visitor, joined):
    host, guest = rows["host"], rows["guest"]
    problems = talking(host, npc, menu=joined) + difference("host open", field(host, "open", bool), True)
    problems += talking(guest, copy, listed=True)
    shared = field(host, "shared", dict)
    if not field(shared, "id"):
        problems.append("no shared conversation")
    for key in ("life", "step", "list"):
        field(shared, key)
    problems += difference("guest turn", field(guest, "shared", dict), shared)
    problems += difference("speaker subject", field(shared, "speaker"), subject)
    problems += difference("participants", sorted(field(shared, "participants", list)),
                           sorted([1, visitor] if joined else [visitor]))
    for who, row in rows.items():
        limited = who == "guest" or joined
        if limited:
            problems += [f"{who} {p}" for p in movie(row, progress=False)]
        problems += difference(f"{who} look limited", field(field(row, "viewer", dict), "look_limited", bool), limited)
    return problems


def free_look(host, turn):
    problems = difference("host menu", field(host, "menu", bool), False)
    problems += difference("conversation", field(field(host, "shared", dict), "id"), turn["id"])
    if problems:
        return problems
    return difference("host look limited", field(field(host, "viewer", dict), "look_limited", bool), False)


def turned(view, start):
    facing = bearing(position(view.get("position")), position(view.get("speaker")))
    problems = []
    for label, yaw, limit in (("Lydia", facing, 2.65), ("start", start["yaw"], 2.62)):
        if (change := angle(view, yaw)) <= limit:
            problems.append(f"{change:.2f} radians from {label}, need > {limit}")
    return problems


def walked_clear(view, start):
    limit = max(250, gap(start) + 150)
    distance = gap(view)
    return [] if distance >= limit else [f"host {distance:.1f} units away, need {limit:.1f}"]


def voice(line, *, playing):
    callback = field(line, "callback")
    seconds = number(line.get("seconds"), "voice timer")
    if playing:
        return difference("voice callback", callback, -1) + ([] if seconds > 0 else [f"voice timer {seconds} <= 0"])
    problems = [] if seconds <= 0 else [f"voice has {seconds:g}s left"]
    if callback == 3 and field(line, "sound") != -1:
        problems.append(f"sound {line['sound']} queued")
    return problems


def voice_starts(rows):
    host, guest = field(rows, "host", dict), field(rows, "guest", dict)
    problems = [] if host else ["host voiced no lines after the mark"]
    for name in sorted(host.keys() | guest.keys()):
        problems += difference(f"guest starts of {name}", guest.get(name, 0), host.get(name, 0))
    return problems


def claw_lines(rows, holder, found, absent):
    problems = []
    for who in ("host", "guest"):
        row = field(rows, who, dict)
        problems += difference(f"{who} claws", field(row, "count"), int(who == holder))
        wanted = found if who == holder else {absent}
        if field(row, "info") not in wanted:
            problems.append(f"{who} INFO {row['info']:X}, expected one of {sorted(wanted)}")
    return problems


def claw_conditions(rows, holder):
    problems = []
    for who in ("host", "guest"):
        counts = [field(r, "true", bool) for r in field(rows, who, list) if field(r, "function") == 47]
        problems += difference(f"{who} GetItemCount conditions", counts, [who != holder])
    return problems


def claw_offers(state, topic, found, absent=None):
    infos = [o["info"] for o in options(state) if o["topic"] == topic]
    problems = [] if any(info in found for info in infos) else [f"no turn-in line among {infos}"]
    if absent is not None and absent not in infos:
        problems.append(f"no empty-handed line {absent:X} among {infos}")
    return problems


def stages(row):
    host, guest = field(row, "host"), field(row, "guest")
    return difference("guest MS13 stage", guest, host) + ([] if host > 60 else [f"host stage {host}, need > 60"])


def responses(rows):
    host, guest = rows["host"], rows["guest"]
    data = field(host, "data_info")
    texts = field(host, "texts", list)
    problems = [] if data else ["host has no response INFO"]
    if not any(texts):
        problems.append("host has no response text")
    return (problems + difference("guest response INFO", field(guest, "data_info"), data)
            + difference("guest response text", field(guest, "texts", list), texts))


def unsaid(rows, topic, choices, said):
    problems = []
    offered = {}
    for who, state in rows.items():
        offered[who] = next((o["info"] for o in options(state) if o["topic"] == topic), None)
        if offered[who] not in set(choices) - {said}:
            problems.append(f"{who} offered {offered[who]} after {said:X}, expected the other line")
    return problems + difference("guest INFO", offered["guest"], offered["host"])


def refusal(row, answer):
    host = field(row, "host", list)
    problems = []
    if not host or not host[-1].endswith(", you don't know how to say that."):
        problems.append(f"wrong host refusal {host[-1:]}")
    if field(row, "guest", list):
        problems.append(f"guest also saw refusal {row['guest']}")
    if field(row, "current_info") == answer:
        problems.append(f"host said private answer {answer:X}")
    return problems


def skill(pair):
    if not isinstance(pair, (tuple, list)) or len(pair) != 2:
        raise Missing(f"unreadable skill {pair!r}")
    return (number(pair[0], "skill level"), number(pair[1], "skill experience"))


def gained(pair, before):
    return [] if skill(pair) > skill(before) else [f"Speech {before} -> {pair}, expected a gain"]


def persuasions(counts, before, picker):
    return [p for who, count in before.items()
            for p in expect(f"{who} Persuasions", counts.get(who), count + (who == picker))]


def training(row, before, party):
    problems = difference("host One-handed", skill(row.get("host")), skill(before[""]))
    if number(row.get("left"), "guest gold") >= party:
        problems.append(f"training cost nothing, {party} -> {row['left']}")
    return problems


def package(row, idle):
    kind = field(row, "package_type")
    if kind == idle:
        return []
    problems = [] if kind != -1 else ["copy has no package"]
    return problems + difference("copy package", field(row, "copy"), field(row, "owner"))


def stored_pair(runtime):
    return [p for k in ("extra_package", "extra_package_data")
            for p in difference(k, field(runtime, k, bool), True)]


def held(place, before=None):
    if place.get("deleted") is True:
        return ["copy deleted"]
    problems = [p for k in ("copy", "persistent") for p in difference(k, field(place, k, bool), True)]
    cell = field(place, "cell")
    if before is None:
        return problems + difference("cell still attached", field(place, "cell_attached", bool), False)
    problems += difference("copy cell", cell, field(before, "cell"))
    if field(place, "extra_package_data", bool) and not field(place, "extra_package", bool):
        problems.append("ExtraPackageData without ExtraPackage")
    return problems


def native_reach(rows, expected):
    problems = []
    if not expected:
        raise Missing("empty native table")
    for klass, natives in sorted(expected.items()):
        actual = field(rows, klass, dict)
        for name, reaches in sorted(natives.items()):
            label = f"{klass}.{name}"
            if name not in actual:
                problems.append(f"{label} missing from VM")
            else:
                problems += difference(f"{label} reaches player", field(actual, name, bool), reaches)
    return problems


def input_problems(row):
    problems = []
    for k, value in (("world_ready", True), ("has_3d", True), ("kill_camera", False)):
        problems += difference(k, field(row, k, bool), value)
    if field(row, "player_id") < 0:
        problems.append(f"invalid player {row['player_id']}")
    if extra := set(field(row, "menus", list)) - {"HUD Menu", "LoadWaitSpinner"}:
        problems.append(f"menus blocking input {sorted(extra)}")
    return problems


def input_both(rows):
    return [f"{who} {p}" for who in ("host", "guest") for p in input_problems(rows[who])]


def quest(row, running):
    return difference("quest running", bool(field(row, "flags") & 1), running)


def topic_prefix(row, topics):
    return difference("guest topics", [o["topic"] for o in options(row)][:len(topics)], topics)


def talking_or_closed(row, npc):
    return pick_ready(row) if not talking(row, npc) else []


def past_greeting(state):
    if field(state, "menu", bool) and field(field(state, "swf", dict), "state") <= 0:
        return ["still greeting"]
    return []


def menu_closed(row):
    return difference("dialogue menu", field(row, "menu", bool), False)


def closed_during_exit(row):
    return (ended(row) + [f"guest {p}" for p in input_problems(row["input"])])


def step_back(row, start, frame):
    if not field(row, "menu", bool):
        return []
    moved = math.dist(position(row["position"]), position(start))
    if moved > 150 or field(row, "frame") > frame + 90:
        return []
    return [f"guest moved {moved:.1f} of >150 units in {row['frame'] - frame} of >90 frames"]


def restored_world(rows, cell, hour):
    problems = input_both(rows)
    for who, row in rows.items():
        problems += difference(f"{who} cell", field(row, "cell"), cell)
        problems += difference(f"{who} online", field(row, "online", bool), True)
        if not field(row, "others", list):
            problems.append(f"{who} cannot see the other player")
        if abs(number(row.get("hour"), "hour") - hour) >= 0.1:
            problems.append(f"{who} hour {row['hour']}, expected within 0.1 of {hour}")
    return problems


def spoken(lines, name, text):
    if not isinstance(lines, list):
        raise Missing("missing chat lines")
    for line in lines:
        if (not field(line, "system", bool) and not field(line, "perished", bool)
                and field(line, "speaker", str) == f"{name}:" and field(line, "text", str) == text):
            return []
    return [f"missing chat from {name} saying {text!r}"]


def no_other_player(actors):
    if not isinstance(actors, dict):
        raise Missing("missing player copies")
    return [f"guest copy {form} still present" for form, a in actors.items()
            if field(a, "other_player", bool) and field(a, "has_3d", bool)]


def refusal_lines(row):
    return [field(line, "text", str) for line in field(row, "lines", list)
            if field(line, "system", bool) and field(line, "text", str).startswith("I'm sorry ")]


def refused_start(rows, fighting):
    problems = [f"guest {p}" for p in menu_closed(rows["guest"])]
    if fighting:
        problems += difference("host speaker", field(rows["host"], "speaker"), 0)
    return problems


def achievement_calls(lines):
    return [line for line in lines if "Guest VM completed Game.AddAchievement(28)" in field(line, "text", str)]


def training_return(row, copy):
    return talking(row, copy) + pick_ready(row)


def returned_input(row):
    return difference("host speaker", field(row, "speaker"), 0) + input_problems(row["input"])


def playing_or_done(row):
    return [] if not field(row, "menu", bool) else pick_ready(row)


def elapsed_frames(frame, start, frames):
    if number(frame, "host frame") >= start + frames:
        return []
    return [f"host advanced {frame - start} frames, need at least {frames}"]


def held_frames(rows, start, frames):
    return [f"{who} {p}" for who, first in start.items()
            for p in after_frames(field(rows[who], "frame"), first, frames)]


def walked_after_exit(end, start):
    moved = math.dist(position(end), position(start))
    return [] if moved > 25 else [f"moved {moved:.1f} units, expected >25"]


def both_ready(rows):
    return [f"{who} {p}" for who, row in rows.items() for p in pick_ready(row)]


def hours(rows, expected):
    return [f"{who} hour {hour}, expected within 0.1 of {expected}" for who, hour in rows.items()
            if abs(number(hour, "hour") - expected) >= 0.1]


def request_options(rows, coin, competing):
    problems = offered(rows, coin)
    if competing and not any(o["topic"] != coin for o in options(rows)):
        problems.append("no competing option")
    return problems


def recovered(row, before, paid):
    return restored(row, before, 1) + balances(field(row, "purses", dict), paid)


def voices_ended(rows):
    return [f"{who} {p}" for who in ("host", "guest") for p in voice(rows[who], playing=False)]


def checkpoint(row):
    number(row.get("hour"), "hour")
    return [] if field(row, "cell") else ["no starting cell"]


def procedure(lines):
    if not isinstance(lines, list) or any(type(line) is not str for line in lines):
        raise Missing("no console response")
    return [] if any("Procedure >>" in line for line in lines) else [f"no procedure in {lines}"]


def picked_package(kind, idle):
    return [f"package type {kind} after release"] if kind in (-1, idle) else []


def answer_or_closed(row, speaker):
    return [] if talking(row["dialogue"], speaker) else voice(row["voice"], playing=True)


def same_world(row, before):
    return [p for k in ("world", "port") for p in difference(k, field(row, k), field(before, k))]


def graph_progress(row, previous):
    if not row:
        return [f"owner graph {previous['actor']} disappeared"]
    problems = difference("owner graph", row["actor"], previous["actor"])
    if field(row, "last") <= previous["last"]:
        problems.append(f"owner graph stopped at {row['last']}, previously {previous['last']}")
    return problems


def counter_pair(host, guest, npc, after=None):
    owner = next((row for row in host if row["role"] == "owner" and row["form"] == npc), None)
    if not owner or not owner["on_stream"] or (after and owner["actor"] != after["actor"]):
        return None
    floor = after["last"] if after else 0
    copies = [row for row in guest if row["role"] == "copy" and row["actor"] == owner["actor"]]
    if len(copies) == 1 and copies[0]["on_stream"] and min(owner["last"], copies[0]["last"]) > floor:
        return owner, copies[0]


def kept_idle(entries, who, talking, asked):
    actions = [e for e in entries if e["game"] == "" and e["who"] == who and e["kind"] == "action"]
    return next((e for i, e in enumerate(actions) if is_clip_action(e, talking) and e["time"] < asked - 0.2
                 and not any(0 <= later["time"] - e["time"] < 0.2 for later in actions[i + 1:])), None)


CLIP_DELAY = 1.0  # seconds a copy's clip may start after its owner's: 99% of saved starts were within 0.85
BLENDED_CLIPS = ("MT_Walk", "MT_Run", "MT_Turn", "Sneak_")  # a blender's children: variables weigh them, none is started


def clip_coverage(entries, actors):
    seen = {(e["game"], e["who"]) for e in entries if e["kind"] == "clips"}
    return [f"{game or 'host'} missing clips for {who}" for game, forms in actors.items()
            for who in forms.values() if (game, who) not in seen]


def clip_starts(entries, game, who):
    """(time, clip) for each clip that actor's graph started: one new in the list, or one whose start moved on (time less
    local time), which a loop's does by whole lengths. Whatever was playing when the trace began started earlier."""
    starts, before = [], None
    for entry in entries:
        if entry["kind"] != "clips" or entry["game"] != game or entry["who"] != who:
            continue
        detail = field(entry, "detail", dict)
        now = {clip: entry["time"] - number(detail.get(clip, {}).get("local_time"), f"{clip} local time")
               for clip in field(entry, "clips", list)}
        if before is not None:
            for clip, began in now.items():
                local = number(detail.get(clip, {}).get("local_time"), f"{clip} local time")
                length = number(detail.get(clip, {}).get("duration"), f"{clip} duration")
                moved = began - before.get(clip, began)
                # A loop's start moves on by whole lengths, less what its blends slowed it (the same in both games).
                loops = length > 0 and abs(moved - round(moved / length) * length) < max(0.25, 0.05 * moved)
                if clip not in before or (moved > 0.3 and local < 0.5 and not loops):
                    starts.append((entry["time"], clip))
        before = now
    return starts


def clip_mismatches(entries, delay=CLIP_DELAY, since=0.0):
    """([each clip only one game started], blended clip starts left out) for the actors both games traced, from `since`."""
    different, blended = [], 0
    for who in sorted({e["who"] for e in entries if e["kind"] == "clips"}):
        owner, copy = clip_starts(entries, "", who), clip_starts(entries, "client", who)
        owner_clips = [e["time"] for e in entries if e["kind"] == "clips" and e["game"] == "" and e["who"] == who]
        copy_clips = [e["time"] for e in entries if e["kind"] == "clips" and e["game"] == "client" and e["who"] == who]
        if not owner_clips or not copy_clips:
            continue
        # Clips are recorded when they change: how long each game was watched is in everything it recorded.
        first = max(owner_clips[0], copy_clips[0], since)
        owner_end = max(e["time"] for e in entries if e["game"] == "" and e.get("who") == who)
        copy_end = max(e["time"] for e in entries if e["game"] == "client" and e.get("who") == who)
        blended += sum(s[1].startswith(BLENDED_CLIPS) for s in owner + copy)
        owner = [s for s in owner if not s[1].startswith(BLENDED_CLIPS)]
        copy = [s for s in copy if not s[1].startswith(BLENDED_CLIPS)]
        taken = set()
        for at, clip in owner:
            match = next((i for i, (when, name) in enumerate(copy) if i not in taken and name == clip and at - 0.2 <= when <= at + delay), None)
            if match is not None:
                taken.add(match)
            elif first <= at <= copy_end - delay:
                different.append(f"{who} host {clip} at {at - first:.1f}s")
        different += [f"{who} guest {clip} at {at - first:.1f}s" for i, (at, clip) in enumerate(copy)
                      if i not in taken and first + delay <= at <= owner_end]
    return different, blended


def is_clip_action(entry, since):
    """An action that starts an idle or a gesture, after `since` (a move or a stop starts none of its own)."""
    event = entry.get("event", "")
    return (entry["kind"] == "action" and entry["time"] >= since and event.startswith(("Idle", "Dialogue", "MotionDriven"))
            and not event.startswith("IdleStop"))


def skipped_clips(entries):
    """Every clip a game started without its file: it reads as over at once (the engine's 0.01333 s), and the graph runs on."""
    return [f"[{e['game'] or 'host'}] {e['who']}: {clip}" for e in entries if e["kind"] == "clips"
            for clip, state in field(e, "detail", dict).items()
            if not field(state, "loaded", bool) and field(state, "at_end", bool)]
