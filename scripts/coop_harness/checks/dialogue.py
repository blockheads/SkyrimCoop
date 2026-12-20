"""Replay the two dialogue managers, their movies and the effects of a choice."""
import collections
import math

from . import Missing, difference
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
    """The host's topics and texts in order, each by the line the party shares. The host's own menu can stay closed, and
    then holds the line Skyrim found for the host's player."""
    def texts(who):
        return [(option["topic"], option["text"]) for option in options(rows[who])]

    host, guest = texts("host"), texts("guest")
    shared = [(field(choice, "topic"), field(choice, "info")) for choice in field(rows["host"], "choices", list)]
    shown = [(topic, info) for topic, info, _ in lines(rows["guest"])]
    problems = [] if host else ["host has no options"]
    return (problems + difference("guest options in order", guest, host)
            + difference("guest lines in order", shown, shared))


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


def final_list(rows):
    """The host's line is over, so Advance (35285) has built its last list, and the guest's menu takes a pick from it."""
    host, guest = rows["host"], rows["guest"]
    problems = difference("host's line", field(host, "current_info"), 0)
    problems += difference("host's speaker talking", field(host, "speaker_talking", bool), False)
    for key in ("id", "step", "list"):
        problems += difference(f"guest's {key}", field(field(guest, "shared", dict), key), field(field(host, "shared", dict), key))
    return problems + pick_ready(guest)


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


def underway(state, speaker):
    """The host's game runs the conversation, whether or not its own menu is open."""
    problems = talking(state, speaker, menu=None)
    return problems if field(field(state, "shared", dict), "id") else problems + ["no shared conversation"]


def lists_line(rows, info):
    if not isinstance(rows, list):
        raise Missing("unreadable options")
    listed = [field(row, "info") for row in rows]
    return [] if info in listed else [f"INFO {info:X} missing from {listed}"]


def unclicked(text, wanted):
    return ["already clicked"] if text == wanted else []


def one_of(info, wanted):
    if type(info) is not int:
        raise Missing(f"unreadable spoken INFO {info!r}")
    return [] if info in wanted else [f"spoken INFO {info:X}, expected one of {sorted(wanted)}"]


def guest_number(player):
    if type(player) is not int:
        raise Missing(f"unreadable player number {player!r}")
    return [] if player > 1 else [f"player {player} is not a guest"]


def named_for(lines, name):
    """A line only one player can say ends with that player's name on every menu."""
    return [f"{who} shows {line['text']!r} without [{name}]" for who, line in lines.items()
            if not field(line, "text", str).endswith(f" [{name}]")]


def blessed(spells, blessing, giver):
    return [p for who in ("host", "guest")
            for p in difference(f"{who} blessed", blessing in field(spells, who, list), who == giver)]


def current_turn(turn):
    field(turn, "step")
    field(turn, "list")
    return [] if field(turn, "id") else ["no current conversation"]


def turn_problems(current, before, steps=1):
    problems = difference("conversation", field(current, "id"), field(before, "id"))
    if not before["id"]:
        problems.append("no original conversation")
    problems += difference("step", field(current, "step"), field(before, "step") + steps)
    return problems


RANDOM, RANDOM_END, SAID_IN_CYCLE = 0x2, 0x20, 0x8000


def rolls(topic):
    """The INFOs Skyrim can give a player for a topic (25544), from the harness's `judged_line` lines: the first passing
    line not said within its reset hours, or a draw among the passing random lines before it. A do-all-before-repeating topic draws from the random
    lines said in this cycle only when none is left."""
    fresh, said = [], []
    cycle = field(topic, "topic_flags") & 1
    for line in field(topic, "lines", list):
        if not field(line, "passes", bool):
            continue
        if field(line, "reset") and field(line, "said_recently", bool):
            continue
        flags = field(line, "flags")
        if not flags & RANDOM:
            if not fresh and not said:
                return [field(line, "info")]
            break
        (said if cycle and flags & SAID_IN_CYCLE else fresh).append(field(line, "info"))
        if flags & RANDOM_END:
            break
    return fresh or said


def guest_line(host, turn, npc, visitor, lines):
    """The host says one of the picker's own lines for the picked row (`rolls`), at the next step, for the picker."""
    shared = field(host, "shared", dict)
    spoken = field(host, "current_info")
    said = [] if spoken in lines else [f"spoken INFO {spoken}, expected one of {sorted(lines)}"]
    return (talking(host, npc, menu=False) + said + turn_problems(shared, turn)
            + difference("picker", field(shared, "target"), visitor))


def guest_choice(rows, npc, copy, visitor, topic):
    """The guest alone is in the conversation, at a list with exactly one line for the topic."""
    host, guest = rows["host"], rows["guest"]
    turn = field(guest, "shared", dict)
    problems = talking(host, npc, menu=False) + difference("host manager open", field(host, "open", bool), True)
    problems += talking(guest, copy) + pick_ready(guest)
    if not field(turn, "id"):
        problems.append("no shared conversation")
    problems += difference("guest turn", turn, field(host, "shared", dict))
    problems += difference("participants", field(turn, "participants", list), [visitor])
    choices = [o["info"] for o in options(guest) if o["topic"] == topic and o["info"] and o["text"]]
    if len(choices) != 1:
        return problems + [f"expected one line for topic {topic:X}, found {choices}"]
    for who, state in rows.items():
        offers = [line for line in field(state, "choices", list)
                  if field(line, "topic") == topic and field(line, "info") == choices[0]]
        if len(offers) != 1:
            problems.append(f"{who} shows {len(offers)} offers for INFO {choices[0]:X}")
            continue
        players = field(offers[0], "eligible", list)
        if any(type(player) is not int for player in players):
            raise Missing(f"{who} unreadable player list for INFO {choices[0]:X}")
        if visitor not in players:
            problems.append(f"{who}: guest {visitor} cannot pick INFO {choices[0]:X}, eligible players {players}")
    return problems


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
        turn = field(state, "shared", dict)
        issues += turn_problems(turn, before, steps)
        if not steps:
            issues += difference("list", field(turn, "list"), field(before, "list"))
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
    # Refresh can rebuild the same options as the greeting ends. Only a reply advances the step.
    problems = turn_problems(turn, before, 0) + [
        p for k in ("speaker", "life") for p in difference(k, field(turn, k), field(before, k))]
    if field(turn, "list") < field(before, "list"):
        problems.append(f"list went backwards from {before['list']} to {turn['list']}")
    return problems


def guest_choices(state, name):
    # A guest-only line loses its name suffix when the host also becomes eligible.
    return [(topic, info, text.removesuffix(f" [{name}]")) for topic, info, text in lines(state)]


def same_choices(rows, turn, choices, name):
    problems = same_step(rows["host"]["shared"], turn)
    return problems + difference("guest options", guest_choices(rows["guest"], name), choices)


def visible_choices(rows, choices, name):
    """The two movies must draw identical lines, including any player labels."""
    def shown(who):
        return sorted((number(row.get("index"), "choice"), field(row, "textField.text", str)) for row in rows[who])

    host, guest = shown("host"), shown("guest")
    expected = [(index, text) for index, (_, _, text) in enumerate(choices)]
    actual = [(index, text.removesuffix(f" [{name}]")) for index, text in guest]
    return difference("host display", host, guest) + difference("visible choices", actual, expected)


def together(rows, npc, copy, subject, visitor, joined):
    host, guest = rows["host"], rows["guest"]
    problems = talking(host, npc, menu=joined) + difference("host open", field(host, "open", bool), True)
    problems += talking(guest, copy, listed=True)
    if joined:
        problems += difference("host topic and INFO", [(t, i) for t, i, _ in lines(host)],
                               [(t, i) for t, i, _ in lines(guest)])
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


REFUSAL = "Only the named player can say that."


def refusals(chat):
    return sum(field(line, "system", bool) and field(line, "text", str) == REFUSAL
               for line in field(chat, "lines", list))


def refused(chats, before, picker):
    """One new refusal, in the chat of the player who picked another player's line."""
    return [p for who in ("host", "guest")
            for p in difference(f"{who} refusals", refusals(chats[who]), refusals(before[who]) + (who == picker))]


def skill(pair):
    if not isinstance(pair, (tuple, list)) or len(pair) != 2:
        raise Missing(f"unreadable skill {pair!r}")
    return (number(pair[0], "skill level"), number(pair[1], "skill experience"))


def persuaded(now, before, picker):
    """The picker's Speech and its count of persuasions go up. The other player keeps both as they were."""
    problems = []
    for who in ("host", "guest"):
        speech, earlier = skill(now[who].get("speech")), skill(before[who]["speech"])
        if who != picker:
            problems += difference(f"{who} Speech", speech, earlier)
        elif speech <= earlier:
            problems.append(f"{who} Speech {earlier} -> {speech}, expected a gain")
        problems += difference(f"{who} persuasions", field(now[who], "persuasions"),
                               before[who]["persuasions"] + (who == picker))
    return problems


def trained(now, before):
    """The guest is one level higher and has paid for it. The host's skill and purse are as they were."""
    skills, gold = field(now, "skill", dict), field(now, "gold", dict)
    problems = difference("guest One-handed level", skill(skills.get("guest"))[0],
                          skill(before["skill"]["guest"])[0] + 1)
    problems += difference("host One-handed", skill(skills.get("host")), skill(before["skill"]["host"]))
    problems += balances(gold, {"": before["gold"]["host"]})
    if gold["guest"] >= before["gold"]["guest"]:
        problems.append(f"the lesson cost nothing, {before['gold']['guest']} -> {gold['guest']}")
    return problems


def same_progress(now, before):
    problems = balances(field(now, "gold", dict), {"": before["gold"]["host"], "client": before["gold"]["guest"]})
    return problems + [p for who in ("host", "guest") for p in difference(
        f"{who} One-handed", skill(field(now, "skill", dict).get(who)), skill(before["skill"][who]))]


def unavailable_character(error):
    """judged_line's refusal of a character the party has unavailable for now (DialogueFixture's Judge)."""
    return isinstance(error, str) and error.startswith("the selected character is unavailable")


def copy_lines(row):
    """The copy says no line its owner did not: every Speak call on it since the mark (host: {file: n}, guest:
    {"replayed": {file: n}, "own": {file: n}}) is a replay of its owner's, as often, and it runs no package (copies run
    no AI)."""
    host, guest = field(row, "host", dict), field(row, "guest", dict)
    if not host:
        return ["the host voiced nothing on the NPC"]
    package = field(row, "running_package")
    problems = [f"the copy runs package {package:X}"] if package else []
    replayed, own = guest.get("replayed") or {}, guest.get("own") or {}
    problems += [f"the copy started {name} itself (its own AI)" for name in sorted(own)]
    said = collections.Counter(replayed) + collections.Counter(own)
    return problems + [f"{name}: the copy {said[name]}, its owner {host.get(name, 0)}"
                       for name in sorted(host.keys() | said.keys()) if said[name] != host.get(name, 0)]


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


def let_go(place):
    """Skyrim collects a reference nothing holds once its cell is unloaded (features/actors E6): it saves the
    reference on the way, which is where a lone ExtraPackageData crashed. One still there keeps the pair."""
    if not place or place.get("deleted") is True:
        return []
    if field(place, "extra_package_data", bool) and not field(place, "extra_package", bool):
        return ["ExtraPackageData without ExtraPackage"]
    return []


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


def past_greeting(state):
    if field(state, "menu", bool) and field(field(state, "swf", dict), "state") <= 0:
        return ["still greeting"]
    return []


def menu_closed(row):
    return difference("dialogue menu", field(row, "menu", bool), False)


def out_of_conversation(row):
    return ended(row, released=True) + [f"guest {p}" for p in input_problems(row["input"])]


def readable_position(point):
    position(point)
    return []


def spoken(lines, name, text):
    if not isinstance(lines, list):
        raise Missing("missing chat lines")
    for line in lines:
        if (not field(line, "system", bool) and not field(line, "perished", bool)
                and field(line, "speaker", str) == f"{name}:" and field(line, "text", str) == text):
            return []
    return [f"missing chat from {name} saying {text!r}"]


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


def request_options(rows, topic):
    problems = offered(rows, topic)
    return problems if any(o["topic"] != topic for o in options(rows)) else problems + ["no competing line"]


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


def skipped_clips(entries):
    """Every clip a game started without its file: it reads as over at once (the engine's 0.01333 s), and the graph runs on."""
    return [f"[{e['game'] or 'host'}] {e['who']}: {clip}" for e in entries if e["kind"] == "clips"
            for clip, state in field(e, "detail", dict).items()
            if not field(state, "loaded", bool) and field(state, "at_end", bool)]
