"""Character choice, Steam admission and host world replacement."""
import math
from collections import Counter

from . import Missing, compare_each, recorded
from .session import differences, field
from .visits import ready_problems


def valid_key(key):
    return (isinstance(key, str) and len(key) == 16 and key != "0000000000000000"
            and all(c in "0123456789abcdef" for c in key))


def pick_problems(row):
    picked, expected = row["picked"], row["expected"]
    if not isinstance(picked, dict) or picked.get("kind") not in ("kept", "mine", "bring", "new", "created"):
        return [f"no accepted character row: {picked}"]
    problems = []
    kind, key = picked["kind"], field(picked, "key", str)
    if expected and (kind, key) != (expected["kind"], expected["key"]):
        problems.append(f"accepted {picked}, selected {expected}")
    installed = field(row, "installed", str)
    if not valid_key(installed) or key != ("0000000000000000" if kind == "new" else installed):
        problems.append(f"installed key {installed} for picker row {picked}")
    name = row["created"]
    if bool(name) != (kind in ("new", "created")) or (name and row["name"] != name):
        problems.append(f"installed {row['name']!r} for picker row {picked}")
    return problems


def choices(panel, kind, name, key):
    rows = field(panel, "characters", list)
    return [i for i, row in enumerate(rows) if field(row, "kind", str) == kind
            and (name is None or field(row, "name", str) == name)
            and (key is None or field(row, "key", str) == key)]


def picker_problems(row):
    panel = field(row, "panel", dict)
    if field(panel, "state", str) != "choosing_character":
        return [f"join state {panel['state']}"]
    if not field(panel, "visible", bool):
        return ["character picker hidden"]
    element = row["element"]
    if not field(element, "shown", bool):
        return [f"pick-{row['index']} hidden"]
    label = field(panel["characters"][row["index"]], "name", str) or "New character"
    text = field(element, "text", str)
    return [] if label in text else [f"expected {label!r} on pick-{row['index']}, saw {text!r}"]


def stopped(status, panel):
    if panel.get("state") in ("refused", "ended"):
        return [f"couldn't join ({panel.get('reason')}): {panel.get('message')} {panel.get('details')}"]
    if status.get("state") in ("failed", "disconnected"):
        return [f"join stopped: {status}"]
    return []


def creator_problems(row):
    if not row["open"]:
        return ["creator not open"]
    if field(row, "index", int, float) < 0:
        return ["no race highlighted"]
    return ["model loading"] if field(row, "loading", bool, int, float) != 0 else []


def admission_problems(row, race_menu):
    if "creator" in row:
        return creator_problems(row["creator"])
    guest = field(row, "guest", dict)
    join = field(field(guest, "game", dict), "join", dict)
    if field(join, "state", str) != "joined":
        return [f"join state {join['state']}"]
    session = field(guest, "session", dict)
    problems = ready_problems(guest, True) + differences(join, dict(joining=False))
    problems += differences(session, {"transfer": True})
    blocking = {"Main Menu", "Loading Menu", "Fader Menu", race_menu}.intersection(field(guest, "menus", list))
    if blocking:
        problems.append(f"open menus {sorted(blocking)}")
    host = field(row, "host", dict)
    problems += [f"host {p}" for p in ready_problems(host, False)]
    world, port = field(session, "world", int), field(session, "port", int)
    if world <= 0 or port <= 0:
        problems.append(f"invalid world {world} or port {port}")
    return problems + differences(host["session"], dict(port=port, world=world), "host ")


def lost_session(pair):
    lost = []
    for who in ("host", "guest"):
        session = (pair.get(who) or {}).get("session")
        if isinstance(session, dict) and session.get("state") in ("failed", "disconnected"):
            lost.append(f"[{who}] lost the session during load: {session}")
    return lost


def world_problems(row):
    host, guest = field(row, "host", dict), field(row, "guest", dict)
    problems = []
    for who, status in (("host", host), ("guest", guest)):
        problems += [f"[{who}] {p}" for p in ready_problems(status, who == "guest")]
    world = field(host["session"], "world", int)
    if world <= 0:
        problems.append(f"invalid host world {world}")
    problems += differences(guest["session"], dict(world=world, transfer=True), "guest ")
    if previous := row.get("previous"):
        if previous[0] == world:
            problems.append(f"still in the previous world {world}")
        if previous[1] is not None and previous[1] != guest["player_id"]:
            problems.append(f"changed seat {previous[1]} to {guest['player_id']}")
    return problems


def save_problems(row):
    guest = field(row, "guest", dict)
    world, seat = row["visit"]
    problems = ready_problems(guest, True) + differences(guest, {"player_id": seat})
    problems += differences(guest["session"], dict(world=world, transfer=True))
    game = guest.get("game")
    if not isinstance(game, dict):
        return problems + ["no guest game observation"]
    state = game.get("join")
    if not isinstance(state, dict) or state.get("state") != "joined":
        problems.append(f"expected joined in world {world}, got {state}")
    sync = game.get("save_sync")
    if not isinstance(sync, dict):
        return problems + ["no save transfer observation"]
    problems += invalid_counters(sync)
    for key in ("reused", "prefix", "retried"):
        if type(sync.get(key)) is not bool:
            problems.append(f"invalid {key} flag {sync.get(key)!r}")
    return problems


def point(value):
    if (not isinstance(value, (list, tuple)) or len(value) != 3
            or any(type(x) not in (float, int) or not math.isfinite(x) for x in value)):
        raise Missing(f"invalid position {value}")
    return value


def clock_problems(pair, *, level=None, advanced=False):
    problems = []
    for who in ("host", "guest"):
        reading = pair[who]
        hour = field(reading, "hour", int, float)
        if advanced:
            if hour <= 16:
                problems.append(f"{who} hour {hour} did not advance past 16")
        elif abs(hour - 12) >= (0.3 if level is not None else 0.1):
            problems.append(f"{who} hour {hour} outside noon tolerance")
        if level is not None and not advanced:
            problems += differences(reading, {"online": True}, f"{who} ")
    if level is not None:
        problems += differences(pair["guest"], {"level": level}, "guest ")
    return problems


def visible_players(rows):
    if not isinstance(rows, dict):
        raise Missing("unreadable player positions")
    problems = []
    for who in ("host", "client"):
        if not rows.get(who):
            problems.append(f"no visible player on {who}")
        else:
            for position in field(rows, who, dict).values():
                point(position)
    return problems


def restored_problems(pair):
    problems = []
    for who, row in pair.items():
        problems += differences(row["now"], row["saved"], f"[{who}] restored ")
        if math.dist(point(row.get("at")), point(row.get("position"))) > 100:
            problems.append(f"[{who}] at {row['at']}, expected within 100 of {row['position']}")
    return problems


def saved_settings(row, expected):
    """Health starts regenerating when the party reloads the host's save."""
    def compare(key):
        if key == "damage":
            damage = field(row, key, list)
            if len(damage) != 3 or not all(map(recorded.number, damage)):
                raise Missing(f"unreadable guest damage {damage!r}")
            return recorded.player({"guest": damage}, key, expected[key], 20)
        return differences(row, {key: expected[key]})

    return compare_each(expected, compare)


def frame_problems(row):
    return [f"{who} advanced from {before} to {row['now'][who]}, expected more than 180 frames"
            for who, before in row["before"].items() if field(row["now"], who, int) <= before + 180]


def summoning(spells, summon):
    return [] if summon in spells else [f"summon effect {summon:X} inactive"]


def summon_problems(row, summon):
    caster_readable(row)
    casting = row["casting"]
    problems = []
    if casting[3] != 0:
        problems.append(f"instant caster stayed stuck at {casting[3]}")
    if summon in row["spells"]:
        problems.append(f"summon effect {summon:X} carried across reload")
    return problems


def invalid_counters(data):
    return [f"invalid guest {key} {data.get(key)!r}" for key in ("ahead", "ahead_bytes", "world_bytes")
            if type(data.get(key)) is not int or data[key] < 0]


def cache_problems(data):
    if not isinstance(data, dict):
        raise Missing("no guest save counters")
    if problems := invalid_counters(data):
        raise Missing(" | ".join(problems))
    return []


def ahead_problems(row):
    before, after = row["before"], row["after"]
    cache_problems(before)
    cache_problems(after)
    return [f"guest {key} did not increase from {before[key]} (now {after[key]})"
            for key in ("ahead", "ahead_bytes") if after[key] <= before[key]]


def reuse_problems(transfer):
    cache_problems(transfer)
    return differences(transfer, dict(reused=True, retried=False, prefix=False, world_bytes=0),
                       "guest did not reuse verified save, ")


def index(value):
    return type(value) in (int, float) and value >= 0 and float(value).is_integer()


def highlight_problems(now, before):
    if not index(now):
        raise Missing(f"unreadable highlight {now}")
    return [] if now != before else [f"highlight stayed at {before}"]


def list_problems(row, selection):
    count = field(row, "length", int, float)
    if not index(count):
        raise Missing(f"invalid save list length {count}")
    problems = [] if field(row, "page", int, float) == 1 else [f"Journal page {row['page']}"]
    if count <= selection:
        problems.append(f"cannot select row {selection} of {count}")
    return problems


def room_problems(status, state, owner, lobby=None):
    room = field(status, "session", dict)
    expected = dict(state=state, owner=owner)
    if lobby is not None:
        expected["lobby"] = lobby
    problems = differences(room, expected, "Steam ")
    if field(room, "lobby", int) <= 0:
        problems.append("no Steam lobby")
    return problems


def invitation_problems(row, owner, before):
    problems = room_problems(row["status"], "hosting", owner)
    problems += differences(row["status"], {"in_party": True})
    if not problems and field(row, "sent", int) <= before:
        problems.append(f"no new invite confirmation after {before}")
    return problems


def steam_problems(row):
    host, guest = row["host"], row["guest"]
    owner, account, lobby = row["owner"], row["account"], row["lobby"]
    problems = room_problems(host, "hosting", owner, lobby) + room_problems(guest, "connected", owner, lobby)
    problems += differences(host, dict(id=owner, in_party=True), "host ")
    problems += differences(guest, dict(id=account, in_party=True), "guest ")
    problems += differences(guest.get("join"), {"state": "joined"}, "guest ")
    if host.get("in_party") is not True or guest.get("in_party") is not True:
        return problems
    world = field(host, "world", int)
    if world <= 0:
        problems.append(f"invalid host world {world}")
    problems += differences(host, dict(player_id=1), "host ")
    problems += differences(guest, dict(installed=True, world=world), "guest ")
    if field(guest, "player_id", int) <= 1:
        problems.append(f"invalid guest seat {guest['player_id']}")
    for who, other in (("host", "guest"), ("guest", "host")):
        game = row[who]
        seat = field(row[other], "player_id", int)
        players, copies = field(game, "players", list), field(game, "copies", list)
        if len(players) != 1 or len(copies) != 1:
            problems.append(f"[{who}] {len(players)} roster entries, {len(copies)} copies")
            continue
        member, copy = players[0], copies[0]
        label = f"[{who}] "
        problems += differences(member, dict(player_id=seat, host=other == "host"), label + "roster ")
        if not field(member, "name", str).strip():
            problems.append(f"{label}empty {other} character name")
        if field(member, "health", int, float) < 0:
            problems.append(f"{label}negative health {member['health']}")
        problems += differences(copy, dict(player_id=seat, ready=True), label + "copy ")
        if field(copy, "form", int) in (0, 0x14):
            problems.append(f"{label}invalid copy form {copy['form']}")
        elif copy.get("ready") is True:
            where = row["placement"].get(who)
            if not where:
                problems.append(f"{label}copy not loaded")
            else:
                problems += differences(where, dict(has_3d=True, disabled=False), label)
                point(where.get("position"))
    if not problems:
        field(guest, "timings", dict)
    return problems


def steam_character(member, account):
    problems = differences(member, {"account": account})
    if not valid_key(field(member, "key", str)):
        problems.append(f"invalid guest key {member['key']!r}")
    return problems


def steam_departure(row, visit):
    status = field(row, "status", dict)
    problems = differences(field(status, "session", dict), dict(state="hosting", lobby=visit["lobby"]))
    problems += differences(status, dict(in_party=True, players=[], copies=[]))
    if "world" in visit:
        problems += differences(status, {"world": visit["world"]})
    problems += differences(row, dict(loaded=True, player=True, copy=False))
    return problems


def guest_listing(row):
    rows = field(row, "rows", list)
    problems = [f"Journal Load still lists characters {rows}"] if rows else []
    if "saves" not in row:
        raise Missing("no Journal save count")
    # None means Journal went directly to the character list.
    count = row["saves"]
    if count is not None and (type(count) is not int or count != 0):
        problems.append(f"Journal Load still lists {count} saves")
    return problems


def catalogue_problems(row, expected):
    def compare(key):
        if key == "saves":
            if "saves" in row and row["saves"] is None:
                return ["Journal skipped the active character's saves"]
            count = field(row, "saves", int)
            return [] if count > 0 else [f"expected at least one save, got {count}"]
        missing = sorted(set(expected).difference(field(row, "rows", list)))
        return [f"missing playthroughs {missing}"] if missing else []

    return compare_each(("saves", "rows"), compare)


def quicksave_problems(row):
    parts = field(row, "stem", str).split("_")
    expected = field(row, "character", dict)
    problems = []
    if not parts[0].lower().startswith("quicksave"):
        problems.append("expected a quicksave filename")
    if parts[1:3] != [field(expected, "character", str), str(int(field(expected, "modded", bool)))]:
        problems.append(f"{row['stem']} does not match the loaded character {expected}")
    return problems


def shown_character(row):
    """The picker's name and level are the ones the character then plays with."""
    shown = {key: field(row["shown"], key, kind) for key, kind in (("name", str), ("level", int))}
    return differences(row["plays"], shown)


def new_key(key, existing):
    return [] if valid_key(key) and key not in existing else [f"invalid or reused character key {key!r}"]


def brought_problems(row):
    """The host gave the visiting character its own key and left its name and items alone."""
    before, after = field(row, "before", dict), field(row, "after", dict)
    problems = new_key(field(after, "key", str), row["existing"])
    item = row["item"]
    carried = field(before, "items", dict).get(item, 0)
    if carried < 1:
        raise Missing(f"no {item} to bring")
    return (problems + differences(after, {"name": field(before, "name", str)})
            + differences(dict(count=field(after, "items", dict).get(item, 0)), dict(count=carried), f"{item} "))


def kept_problems(row, expected, *, perk=None, spell=None):
    if row["key"] not in row["keys"]:
        return [f"host has no record for {row['key']}"]
    record = row["record"]
    problems = differences(record, expected)
    if perk is not None and perk not in field(record, "perks", list):
        problems.append(f"record lacks perk {perk}")
    if spell is not None and spell not in field(record, "spells", list):
        problems.append(f"record lacks spell {spell}")
    return problems


def shared_spot(row):
    gap = math.dist(point(row.get("guest"))[:2], point(row.get("host"))[:2])
    return [] if gap <= 10 else [f"guest stands {gap:.1f} units from the host, expected its spot within 10"]


def host_movement(row):
    start, end = point(row.get("start")), point(row.get("end"))
    gap = math.dist(start[:2], end[:2])
    if row.get("furthest", 0) > max(gap, 10):
        return [f"host player moved {row['furthest']:.1f} units to {row['position']} at {row['at']}, limit 10"]
    if gap > 10:
        return [f"host player moved {gap:.1f} units from {start} to {end}, limit 10"]
    return []


def trace_problems(row):
    if row.get("gap"):
        raise Missing(row["gap"])
    if row["dropped"] or row["unreadable"]:
        raise Missing(f"body trace lost {row['dropped']} frames, {row['unreadable']} unreadable samples")
    if not row["count"] or row["last"] <= row["arrival"] + 2:
        raise Missing(f"host trace ends at {row['last']}, need past {row['arrival'] + 2}")
    if row["first"] > row["arrival"]:
        raise Missing("no host frames before arrival")
    return []


def refusal_visit(row):
    problems = differences(row, dict(online=True, transfer=True))
    if field(row, "world", int) <= 0 or field(row, "seat", int) <= 1 or not field(row, "request", str):
        problems.append("expected an active guest admission")
    return problems


def verified_save(row, world):
    problems = differences(row, dict(outcome="joined", world=world, from_store=True, retried=False))
    if "payload_bytes" not in row:
        raise Missing("missing payload size")
    if type(row["payload_bytes"]) is not int or row["payload_bytes"] != 0:
        problems.append(f"expected zero payload bytes, got {row['payload_bytes']}")
    return problems


def original_playthrough(row):
    original, now = row["original"], row["now"]
    # Loading id zero can adopt the game's flag (442580).
    if original["character"] == "00000000" and now == dict(original, modded=original["game_modded"]):
        return []
    return differences(now, original)


def caster_readable(row):
    casting = field(row, "casting", list)
    if len(casting) < 4 or type(casting[3]) is not int:
        raise Missing(f"missing instant caster {casting}")
    field(row, "spells", list)
    return []


def lockpick_problems(row, count):
    if row["key"] not in row["keys"]:
        return [f"host has no record for {row['key']}"]
    actual = field(row["record"], "items", dict).get("0:A", 0)
    return [] if actual == count else [f"expected {count} lockpicks, saw {actual}"]


def arrow_problems(row):
    x, y = row["pointer"]
    if any(type(n) not in (int, float) or not math.isfinite(n) for n in (x, y)):
        raise Missing(f"unreadable race menu pointer {row['pointer']}")
    return [] if all(abs(v - t) <= 2 for v, t in zip((x, y), row["target"])) else [f"pointer at {x}, {y}"]


def tint_key(tint):
    return field(tint, "name", str), field(tint, "color", int), round(field(tint, "alpha", int, float), 3)


def tint_problems(expected, actual):
    if not isinstance(expected, list) or not isinstance(actual, list):
        raise Missing("unreadable face tints")
    wanted, seen = Counter(map(tint_key, expected)), Counter(map(tint_key, actual))
    if wanted == seen:
        return []
    lost, extra = sorted((wanted - seen).elements())[:5], sorted((seen - wanted).elements())[:5]
    return [f"{len(actual)} tints, expected {len(expected)}, missing {lost}, extra {extra}"]


def face_problems(row):
    problems = differences(row["host"], {"painted": True}, "copy head ")
    return problems + tint_problems(row["guest"].get("tints"), row["host"].get("tints"))


def unpadded_skills(data):
    # TESNPC::SaveGame (24777) leaves these stack bytes uninitialized.
    raw = bytearray(bytes.fromhex(data))
    for offset in (0x2A, 0x2B, 0x31, 0x32, 0x33):
        if offset < len(raw):
            raw[offset] = 0
    return raw.hex()


def section_shown(data):
    return data if len(data) <= 128 else f"{len(data) // 2} bytes"


def base_problems(row):
    problems = []
    for flag, values in row.items():
        own, copy = field(values, "own"), field(values, "copy")
        if own != copy:
            problems.append(f"{flag} ({section_shown(own)} -> {section_shown(copy)})")
    return problems


def copy_body_problems(row):
    """The host's copy against the guest's own player, as each game reads it: equal facts, not equal save bytes."""
    guest, copy = row["guest"], row["copy"]
    own, theirs = field(guest, "face", str), field(copy, "face", str)
    problems = [] if own == theirs else [f"copy face section ({section_shown(own)} -> {section_shown(theirs)})"]
    want = {key: field(guest, key) for key in guest if key != "face"}
    return problems + differences(copy, want, "copy ")


def shared_face_problems(row):
    """Each game's face-less NPC base: still on the shared block, its sliders unset (FLT_MAX)."""
    return compare_each(row.items(), lambda pair: differences(pair[1] or {}, {"shared": True, "unset": True}, f"{pair[0]} "))


def same_identity(row, made):
    return differences(row, {k: field(made, k) for k in ("name", "race", "female", "weight")})


def appearance_problems(row):
    made = row["made"]
    problems = differences(row, {"installed": field(row, "key", str)}, "character key ")
    for who, label in (("guest", "guest"), ("host", "host copy")):
        problems += [f"{label} {p}" for p in same_identity(row[who], made)]
    problems += tint_problems(row["chosen_tints"], row["tints"])
    problems += [f"guest section {s}" for s in base_problems(row["guest_base"])]
    return problems + [f"host copy section {s}" for s in base_problems(row["host_base"])]


def starting_kit(record):
    kit = {k: v for k, v in field(record, "items", dict).items() if k != "0:F"}
    return [] if kit == {"0:3C9FE": 1, "0:3CA00": 1} else [f"starting kit changed to {kit}"]


# A copy's base is a fresh NPC given its owner's looks (Appearance: name, sex, race, weight, face, tints). Its base
# data, AI data and skills are that NPC's own: the owner's game runs the character, and a copy runs no AI.
OWN_STATS = ("0x2", "0x10", "0x200")


def looks_problems(row):
    """The host's copy has the guest's chosen name, body and painted face, whichever actor it is now."""
    if not field(row, "visible", bool):
        return ["host shows no guest copy"]
    problems = []
    for who in ("guest", "host"):
        problems += differences(row[who], dict(name=row["name"]), f"{who} ")
        if row.get("race") is not None:
            problems += differences(row[who], dict(race=row["race"]), f"{who} ")
    base = {flag: sides for flag, sides in row["base"].items() if flag not in OWN_STATS}
    return problems + base_problems(base) + face_problems(row["face"])


def private_notice(row, refusal):
    """A refusal is the asking guest's alone."""
    return [f"the host's chat shows {refusal!r}"] if refusal in field(row, "added", list) else []


def untouched_files(row):
    before, after = field(row, "before", dict), field(row, "after", dict)
    return [f"{'changed' if name in before and name in after else 'wrote' if name in after else 'removed'} {name}"
            for name in sorted(before.keys() | after.keys()) if before.get(name) != after.get(name)]


def loaded_character(row, character):
    """Skyrim writes the next save under this id and flag (442580)."""
    return differences(row, dict(character=character, modded=True, game_modded=True))
