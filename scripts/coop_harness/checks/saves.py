"""Native saves, party archives and the two games after loading."""
import math

from . import Missing, findings, dialogue, join, population
from .session import differences, field
from .visits import grants

PLAYERS = ("host", "guest")
REASONS = ("guest_save", "guest_load", "unsettled", "busy", "native_failure", "record_failure",
           "missing_record", "cleaning_up", "question", "interrupted")


def party(records):
    """Map by the archive's player id. An empty or ambiguous archive is a measured absence."""
    player = field(records, "player", int)
    rows = field(records, "characters", list)
    by_id = {field(row, "id", int): row for row in rows}
    if len(rows) != 2 or len(by_id) != 2 or min(by_id) <= 0 or player not in by_id:
        return {}
    host = by_id.pop(player)
    return {"host": host, "guest": next(iter(by_id.values()))}


def count_problems(row):
    players = row.get("native")
    if "archive" in row:
        players = party(row["archive"])
        if not players:
            ids = [r["id"] for r in row["archive"]["characters"]]
            return [f"expected two distinct character ids including player {row['archive']['player']}, saw {ids}"]
    problems, gaps = [], []
    for who, wanted in row["expected"].items():
        actual = field(players, who, dict)
        for key, value in wanted.items():
            observed = actual.get(key)
            # SaveRecords writes a real JSON null for a character without a vampire stage.
            types = (int, type(None)) if key == "vampire_stage" else (type(value),)
            if key not in actual or type(observed) not in types:
                gaps.append(f"[{who}] unreadable {key} ({observed!r})")
            elif observed != value:
                problems.append(f"[{who}] {key} was {observed!r}, expected {value!r}")
    return findings(problems, gaps)


def confirmed(row):
    problems, gaps = [], []
    for source in ("players", "records"):
        try:
            problems += [f"{source} {p}" for p in count_problems(row[source])]
        except Missing as error:
            gaps.append(f"{source} {error}")
    return findings(problems, gaps)


def difficulty_problems(pair, expected):
    # ReadTraffic omits party_difficulty while the party has no setting.
    problems = []
    for who in PLAYERS:
        row = field(pair, who, dict)
        wanted = {"native": expected}
        if row.get("unset"):
            problems.append(f"[{who}] party difficulty unset, expected {expected}")
        else:
            wanted["party"] = expected
        problems += differences(row, wanted, f"[{who}] difficulty ")
    return problems


def position_problems(row):
    problems = []
    for who in PLAYERS:
        saved, actual = join.point(row["saved"].get(who)), join.point(row["actual"].get(who))
        gap = math.dist(saved, actual)
        if gap > 100:
            problems.append(f"[{who}] {gap:.1f} units from saved position {saved}, limit 100, got {actual}")
    return problems


def before_save(host, guest):
    chicken = population.one(host, "base", population.CHICKEN)
    bird = population.representative(host, guest, chicken)
    problems = population.players(host, guest, 1, 2)
    if not bird or bird["form"] < population.CREATED_ID:
        problems.append("[guest] no temporary copy of the host's chicken")
    return problems


def innkeeper_playback(host, guest, first):
    current = population.innkeeper(host, guest)
    if not current:
        return ["[guest] no animated innkeeper"]
    if changed := population.replaced(first, current):
        return changed
    if not population.playing(first, current, .25):
        return [f"[guest] innkeeper tick {current['graph_tick']}, expected over {first['graph_tick'] + 250}"]
    return []


def copy_flags(pair):
    problems = []
    for who in PLAYERS:
        actors = field(pair, who, list)
        if not actors:
            problems.append(f"[{who}] no temporary copies")
        for actor in actors:
            for key in ("form", "handle", "base_form", "subject"):
                field(actor, key, int)
            flags = field(actor, "game_flags", int)
            if flags == 0xFFFF or not flags & 0x80:
                problems.append(f"[{who}] invalid live copy flags {flags:#06x} on {actor['form']:08X}")
    return problems


def save_contents(row):
    problems = []
    if changes := field(row, "changes", dict):
        problems.append(f"host serialized the temporary guest copy: {changes}")
    if row.get("error"):
        if not problems:
            raise Missing(row["error"])
        return problems + [row["error"]]
    for entry in field(row, "deletes", list):
        if field(entry, "missing", bool):
            problems.append(f"queued deletion of missing temporary form {entry['form']:08X} in queue {entry['queue']}")
    return problems


def party_refusals(pair, guest_saves, guest_loads=0):
    refused = {("guest", "guest_save"): guest_saves, ("guest", "guest_load"): guest_loads}
    problems, gaps = [], []
    for who in PLAYERS:
        seen = field(pair, who, dict)
        for reason in sorted(seen.keys() | set(REASONS)):
            label = f"[{who}] {reason} "
            try:
                counts = field(seen, reason, dict)
                expected = dict.fromkeys(counts, 0)
                if reason in REASONS:
                    expected.update(total=refused.get((who, reason), 0), autosaves=0)
                problems += differences(counts, expected, label)
            except Missing as error:
                gaps.append(f"[{who}] {error}")
    return findings(problems, gaps)


def solo_refusals(row):
    expected, actual = {"online": False}, {"online": row.get("online")}
    for reason, counts in field(row, "refusals", dict).items():
        expected[reason] = 0
        actual[reason] = counts.get("total") if isinstance(counts, dict) else None
    return differences(actual, expected)


def ready(row):
    if "input" in row:
        problems = differences(row, {"input": True})
    elif field(row, "world_ready", bool):
        problems = dialogue.input_problems(row)
    else:
        # The native status omits the player and kill camera during a load.
        problems = ["world still loading"]
    if "HUD Menu" not in field(row, "menus", list):
        problems.append(f"no HUD in {row['menus']}")
    return problems


def restored(row):
    return differences(row, {"gold": row["expected"]}) + ready(row)


def startup(row):
    field(row, "gold", int)
    return ready(row) + grants(row)


def exterior(pair, expected=None):
    problems = []
    for who in PLAYERS:
        place = field(pair, who, dict)
        if place.get("ok") is not True:
            raise Missing(f"[{who}] actor_place unavailable: {place.get('error')}")
        if place.get("deleted") is True:
            problems.append(f"[{who}] player deleted")
            continue
        problems += differences(place, dict(cell_attached=True, has_3d=True, still_loading=False), f"[{who}] ")
        here = (field(place, "worldspace", int), field(place, "cell", int))
        if min(here) <= 0:
            problems.append(f"[{who}] expected an exterior, got {here}")
        if expected is None:
            expected = here
        elif here != tuple(expected):
            problems.append(f"[{who}] worldspace and cell {here}, expected {tuple(expected)}")
    return problems


def retained_guest(row):
    key, expected = row["key"], row["expected"]
    matches = [r for r in field(row, "choices", list)
               if field(r, "kind", str) == "kept" and field(r, "key", str) == key]
    if len(matches) != 1:
        return [f"expected one kept character {key}, saw {len(matches)}"]
    return differences(matches[0], expected, f"kept character {key} ")


def replacement(rows, number):
    """Scaleform returns the manual save number as a numeric index."""
    if len(rows) == 1 and join.index(rows[0]["fileNum"]) and rows[0]["fileNum"] == number:
        return []
    return [f"expected only Save{number}, saw {rows}"]


def overwrite_order(events, previous, replacement):
    writes = [i for i, (action, name) in enumerate(events) if action == "written" and name in replacement]
    removals = [i for i, (action, name) in enumerate(events) if action == "removed" and name in previous]
    if {events[i][1] for i in writes} != replacement or {events[i][1] for i in removals} != previous:
        return [f"missing file events in {events}"]
    return [] if max(writes) < min(removals) else [f"old save removed before replacement completed in {events}"]
