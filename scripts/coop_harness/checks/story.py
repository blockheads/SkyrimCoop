"""Evidence from scripts, story events and the two players' screens."""
import math

from . import Missing, session
from .actors import guest_copy
from .dialogue import position as point
from .inventory import number


def integer(value, label, minimum=0):
    if type(value) is not int or value < minimum:
        raise Missing(f"{label} needs an integer >= {minimum}, got {value!r}")
    return value


def values(row, field):
    if not isinstance(row, dict) or not isinstance(row.get(field), (list, tuple)):
        raise Missing(f"no {field} list")
    return row[field]


def expected(value, target, label="value"):
    if value is None or (isinstance(target, (bool, str, list)) and type(value) is not type(target)):
        raise Missing(f"unreadable {label} ({value!r})")
    if type(target) in (int, float):
        number(value, label)
    return [] if value == target else [f"{label} {value!r}, expected {target!r}"]


def present(items, item, label, *, wanted=True):
    if not isinstance(items, (list, tuple)):
        raise Missing(f"no {label} list")
    return expected(item in items, wanted, f"{item!r} in {label} {items}")


def running_stacks(reply, prefix):
    if reply.get("truncated") is not False:
        raise Missing(f"incomplete script_stacks (truncated={reply.get('truncated')})")
    matches = []
    for stack in values(reply, "stacks"):
        for frame in values(stack, "frames"):
            if not isinstance(frame, str):
                raise Missing("unreadable VM frame")
            if frame.lower().startswith(prefix.lower()):
                matches.append(frame)
    return matches


def vampire(row, stage, abilities, race=None):
    actual = integer(row.get("race"), "race", 1)
    problems = expected(integer(row.get("vampire_stage"), "VampireStatus"), stage, "VampireStatus")
    problems += expected(row.get("player_is_vampire"), int(stage != 0), "PlayerIsVampire")
    spells = values(row, "spells")
    for spell in spells:
        integer(spell, "native spell")
    for index, spell in enumerate(abilities, 1):
        problems += expected(spell in spells, index == stage, f"stage {index} ability {spell:X}")
    if race is not None:
        problems += expected(actual, race, "race")
    return problems


def hunger(row):
    days = number(row.get("days_since_feed"), "days since feed")
    return [] if days >= 1 else [f"hunger advanced after only {days} days"]


def vampire_records(rows, stage, identity=None):
    if not rows:
        return ["expected two distinct party records including the host"]
    problems = []
    for who, target in (("host", 0), ("guest", stage)):
        row = rows[who]
        problems += expected(integer(row.get("vampire_stage"), f"{who} saved stage"), target, f"{who} saved stage")
    if identity is not None:
        problems += expected(rows["guest"].get("id"), identity, "guest character id")
    return problems


def vampire_copy(copies, race):
    if len(copies) != 1:
        return [f"expected one guest copy, found {len(copies)}"]
    copy = copies[0]
    problems = expected(copy.get("mode"), "copy", "mode")
    problems += expected(copy.get("dead"), False, "dead")
    for field in ("model", "ready", "looks", "outfit", "hands", "state", "process"):
        problems += expected(copy.get(field), True, field)
    if "root" not in copy:
        raise Missing("guest copy has no root reading")
    if copy["root"] is None:
        problems.append("guest has no rendered root")
    for field in ("registration", "graph_tick"):
        if not integer(copy.get(field), field):
            problems.append(f"guest has no {field}")
    return problems + expected(copy.get("race"), race, "guest copy race")


def shake(row, active):
    seconds = number((row.get("shake") or {}).get("seconds"), "shake seconds")
    return expected(seconds > 0, active, f"shaking ({seconds:g}s)")


def controls(row, mask):
    return expected(integer(row.get("controls"), "enabled controls"), mask, "controls")


def moment(row, own, mask, fade):
    enabled = integer(row.get("controls"), "enabled controls")
    return (expected(enabled != mask, own, f"controls taken ({enabled:X})")
            + present(values(row, "imods"), fade, "image modifiers", wanted=own))


def scene_packages(rows, *, released=False):
    host, guest = (integer(rows.get(who), f"{who} running package") for who in ("host", "guest"))
    if released:
        return [f"guest still runs the host's package {host:X}"] if host and guest == host else []
    problems = [] if host else ["host has no running package"]
    return problems + expected(guest, host, "guest package")


def changed(value, before):
    number(value, "current reading")
    number(before, "starting reading")
    return [] if value != before else [f"unchanged at {before}"]


def call_returned(reply):
    if reply.get("done") is True and "value" not in reply:
        raise Missing("completed Papyrus call has no return field")
    return expected(reply.get("done"), True, "Papyrus call finished")


def questions_clear(rows):
    problems = []
    for who in ("host", "guest"):
        row = rows[who]
        problems += expected(row.get("open"), False, f"{who} movie open")
        if "waiting_for" not in row:
            raise Missing(f"no {who} script wait observation")
        if row["waiting_for"] is not None:
            problems.append(f"{who} still waits for {row['waiting_for']}")
    return problems


def stone_question(rows, chooser, cancel):
    host, guest = rows["host"], rows["guest"]
    problems = []
    for who, row in rows.items():
        if "waiting_for" not in row:
            raise Missing(f"no {who} script wait observation")
        problems += expected(row.get("open"), True, f"{who} movie open")
        if row["open"]:
            if not isinstance(row.get("text"), str):
                raise Missing(f"{who} question text unreadable")
            if not row["text"].strip():
                problems.append(f"{who} question text empty")
            problems += expected(values(row, "buttons"), [0, cancel], f"{who} buttons")
    if type(host["waiting_for"]) is not int or host["waiting_for"] != chooser:
        problems.append(f"host waits for {host['waiting_for']!r}, expected {chooser}")
    if guest["waiting_for"] is not None:
        problems.append(f"guest also waits for {guest['waiting_for']}")
    if host["open"] and guest["open"] and host["text"] != guest["text"]:
        problems.append(f"question text differs, host {host['text']!r}, guest {guest['text']!r}")
    return problems


def answer(value, cancel):
    if type(value) is not int or value != cancel:
        return [f"Message.Show returned {value!r}, expected Cancel ({cancel})"]
    return []


def word_wall(rows):
    problems = []
    for who, row in rows.items():
        problems += expected(row.get("known"), True, f"{who} word known")
        problems += expected(row.get("enabled"), True, f"{who} enabler")
    return problems


def waiting_wall(row):
    problems = expected(row.get("sees"), False, "player sees the word")
    for who in ("host", "guest"):
        problems += expected(row.get(who), False, f"{who} already knows the word")
    return problems


def frame_progress(frame, start):
    if integer(frame, "frame") < integer(start, "start frame") + 60:
        return [f"only {frame - start} of 60 frames elapsed"]
    return []


def crafting_exit(menus):
    return [] if "Crafting Menu" not in menus or "MessageBoxMenu" in menus else ["still crafting, no quit prompt"]


def cook_identity(guest, host):
    def body(actor):
        mod = session.field(actor, "mod", dict)
        return integer(mod.get("session_id"), "cook actor", 1), integer(mod.get("life"), "cook life", 1)

    copy, actor = guest_copy(host.get("world"))
    if not copy:
        raise Missing("host shows no guest cook")
    player = integer(guest.get("player_id"), "guest player", 2)
    subject, life = body(session.field(guest.get("world"), "20", dict))
    other = body(actor)
    if other != (subject, life):
        raise Missing(f"guest actor/life {(subject, life)} differs from copy {copy:X} {other}")
    return dict(player=player, actor=subject, life=life)


def craft_batch(trace, previous=None):
    if not isinstance(trace, dict) or trace.get("on") is not True:
        raise Missing("story trace is off")
    if trace.get("crafts") is None:
        raise Missing("unreadable CRFT layout or workbench")
    batch = {}
    for key, types in (("crafts", (int,) * 4), ("craft_visits", (int,) * 4), ("processed", (int, bool))):
        rows = values(trace, key)
        for row in rows:
            if not isinstance(row, list) or tuple(map(type, row)) != types:
                raise Missing(f"unreadable {key} entry {row!r}")
        prior = previous[key] if previous else ()
        batch[key] = sorted(set(map(tuple, rows)).union(map(tuple, prior)))
    return batch


def craft_result(rows, cook, station, item):
    """Separate observed faults from tickets which can still finish on a later frame."""
    problems, pending = [], []
    location = None
    for who in ("guest", "host"):
        trace = rows.get(who)
        if not trace or not trace["crafts"]:
            pending.append(f"[{who}] no CRFT ticket")
            continue
        crafts = trace["crafts"]
        if len(crafts) != 1:
            problems.append(f"[{who}] expected one CRFT, saw tickets {crafts}")
            continue
        event, bench, place, product = crafts[0]
        label = f"[{who}] CRFT {event}"
        if location is None:
            location = place
        problems += session.differences(dict(workbench=bench, location=place, item=product),
                                        dict(workbench=station, location=location, item=item), f"{label} ")
        visits = [row for row in trace["craft_visits"] if row[0] == event]
        results = [started for ticket, started in trace["processed"] if ticket == event]
        if who == "guest":
            if visits:
                problems.append(f"{label} visited the guest story tree")
            if any(results):
                problems.append(f"{label} started a quest")
        else:
            for _, player, actor, life in visits:
                problems += session.differences(dict(player=player, actor=actor, life=life), cook, f"{label} ")
            if results and not visits:
                problems.append(f"{label} completed without a story visit")
        if not results:
            pending.append(f"{label} still pending")
    return problems, pending


def arrivals(row):
    return [f"missing {who} arrival" for who in ("copy", "player") if who not in row]


def processed(order, ids):
    found = [event for event, _ in order]
    return [] if sorted(found) == sorted(ids) else [f"processed arrivals {found}, expected {ids}"]


def arrival_order(order):
    problems = expected(order[0][1], True, f"first arrival {order[0][0]} started quests")
    return problems + expected(order[1][1], False, f"second arrival {order[1][0]} started quests again")


def node_passed(row, event, passed):
    decisions = values(row, "outcomes")
    if not any(ticket == event and code == passed for ticket, code, _ in decisions):
        return [f"no story node passed for the guest's arrival {event}"]
    return []


def event_handled(row):
    if row["started"] is None:
        return [f"event {row['event']} still pending"]
    if type(row["started"]) is not bool:
        raise Missing("unreadable story event outcome")
    return []


def death_scripts(row):
    return [p for who in ("host", "guest") for p in expected(row.get(who), "waiting", f"{who} death script")]


def death_window(row):
    state = row.get("state")
    if not isinstance(state, str):
        raise Missing("guest death script state unavailable")
    # Finish on the first violation. The immediate check judges that exact state.
    if state == "waiting" and number(row.get("elapsed"), "death observation") < 3:
        return ["still watching the guest death script"]
    return []


def art_for_player(row, copy):
    host = values(row, "host")
    guest = values(row, "guest")
    missing = sorted({art for art, _, _ in host} - {art for art, _, _ in guest})
    problems = [f"guest never showed host art {[hex(art) for art in missing]}"] if missing else []
    if not any(target == 0x14 and aimed == copy for _, target, aimed in guest):
        problems.append(f"guest has no absorb stream from the player toward dragon {copy:X}")
    return problems


def souls(row, before, *, final=False):
    problems = []
    for who in ("host", "guest"):
        gain = number(row.get(who), f"{who} souls") - number(before.get(who), f"{who} starting souls")
        if gain < 1 or (final and gain != 1):
            problems.append(f"{who} gained {gain} souls, expected one")
    return problems


def absorption(row, before, copy):
    return art_for_player(row["art"], copy) + souls(row["souls"], before, final=True)


def mortal_races(row, vampire):
    return [f"{who} already a vampire" for who, race in row.items() if integer(race, f"{who} race", 1) == vampire]


def stored_hunger(instance):
    if not instance:
        return ["no saved vampire quest instance"]
    variables = instance.get("variables")
    if not isinstance(variables, dict):
        raise Missing("saved vampire quest variables unavailable")
    # The native archive writes the lower-case Papyrus auto-property name.
    statuses = [v for k, v in variables.items() if "vampirestatus" in k.lower()]
    problems = []
    if not statuses:
        raise Missing("no VampireStatus variable")
    if not any(integer(v, "VampireStatus") == 1 for v in statuses):
        problems.append(f"saved VampireStatus {statuses}, expected 1")
    return problems + present(values(instance, "timers"), "RegisterForUpdateGameTime", "hunger timers")


def vampire_flags(row):
    return expected(row.get("guest"), 1, "guest PlayerIsVampire") + expected(row.get("host"), 0, "host PlayerIsVampire")


def mortal(row, race):
    problems = expected(row.get("race"), race, "mortal race")
    if "status" in row:
        problems += expected(row["status"], 0, "VampireStatus")
    if "ability" in row:
        problems += expected(row["ability"], False, "vampire ability")
    return problems


def vision_move(position, before, who="host"):
    gap = math.dist(point(position), point(before))
    return [] if gap > 500 else [f"{who} moved {gap:g}, expected over 500"]


def vision_arrival(rows, before):
    return (vision_move(rows["host"], before["host"]) + vision_move(rows["guest"], before["guest"], "guest")
            + together(rows))


def together(rows):
    gap = math.dist(point(rows["guest"]), point(rows["host"]))
    return [] if gap < 300 else [f"guest {gap:g} from host, expected under 300"]


def blessings(rows, wanted):
    return [p for who, spells in wanted.items() for p in expected(rows.get(who), spells, f"{who} blessings")]
