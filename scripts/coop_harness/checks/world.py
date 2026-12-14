"""Rest menus, clock changes, sleep spells and spatial conditions."""
from . import Missing
from .story import expected, integer, number, values


def slider(hours, previous=None):
    if hours is None:
        return ["Sleep/Wait Menu has no slider yet"]
    number(hours, "slider")
    if previous is not None and hours <= previous:
        return [f"slider at {hours:g} hours, expected more than {previous:g}"]
    return []


def countdown(value):
    # Scaleform can expose a boolean or the numeric equivalent of the same flag.
    if type(value) is bool:
        return expected(value, True, "disableControls")
    return expected(value, 1, "disableControls")


def question(text, sleeping):
    if not isinstance(text, str):
        raise Missing("no Sleep/Wait question text")
    word = "rest" if sleeping else "wait"
    return [] if word in text.lower() else [f"expected {word!r} in {text!r}"]


def both(rows, target):
    return expected(rows.get("host"), target, "host") + expected(rows.get("guest"), target, "guest")


def calendar_problems(rows, tolerance=1 / 1440):
    host, guest = rows["host"], rows["guest"]
    problems = []
    for field in ("day", "month", "year", "raw_days", "days_passed"):
        a = number(host.get(field), f"host {field}")
        b = number(guest.get(field), f"guest {field}")
        differs = abs(a - b) >= tolerance if field == "days_passed" else a != b
        if differs:
            problems.append(f"{field} host {a}, guest {b}")
    return problems


def evening(clock):
    hour = number(clock.get("hour"), "guest hour")
    return [] if abs(hour - 22.5) <= 0.1 else [f"guest hour {hour}, expected 22.5 ± 0.1"]


def next_morning(clock, day):
    problems = expected(clock.get("raw_days"), number(day, "starting raw_days") + 1, "host raw_days")
    hour = number(clock.get("hour"), "host hour")
    if abs(hour - 2.5) > 0.15:
        problems.append(f"host hour {hour}, expected 2.5 ± 0.15")
    return problems


def rest_health(health, before=None, *, restored=False):
    number(health, "starter health")
    if before is None:
        return [] if health > 30 else [f"health {health} too low to damage safely"]
    if restored:
        return [] if health >= before - 0.5 else [f"health {health}, expected at least {before - 0.5}"]
    return [] if health < before - 20 else [f"health {health}, expected below {before - 20}"]


def sleep_fixture(row):
    problems = expected(row.get("beast"), False, "PlayerHasBeastBlood")
    lover = integer(row.get("lover"), "Lover Stone", 1)
    if f"0:{lover:X}" in values(row, "spells"):
        problems.append("host already has the Lover Stone ability")
    if len(values(row, "bonuses")) != 3:
        raise Missing("expected all three PlayerSleepQuest abilities")
    for spell in row["bonuses"]:
        integer(spell, "rested-spell property", 1)
    return problems


def rested_spells(spells, target=None):
    if target is None:
        return [] if spells else ["host has no new rested ability"]
    return expected(sorted(spells), sorted(target), "host rested abilities")


def package_problems(row, nearby):
    if row.get("ready") is not True:
        raise Missing("WIAdditem03Say has no ready guest or package")
    guests = values(row, "guests")
    if len(guests) != 1:
        raise Missing(f"need one guest distance, got {len(guests)}")
    placement = []
    for who, distance in (("host", row.get("host")), ("guest", guests[0].get("distance"))):
        number(distance, f"{who} distance")
        close = nearby == who
        if not (0 <= distance < 600 if close else 900 < distance < 3000):
            goal = "[0, 600)" if close else "(900, 3000)"
            placement.append(f"{who} at {distance}, placement needs {goal}")
    if placement:
        raise Missing(" | ".join(placement))
    near = nearby is not None
    return expected(row.get("near"), near, "near") + expected(row.get("far"), not near, "far")


def critters(row, *, exact=False):
    problems = []
    for base in sorted(row["host"].keys() | row["guest"].keys()):
        host, guest = row["host"].get(base, 0), row["guest"].get(base, 0)
        if guest < host or (exact and guest != host):
            problems.append(f"base {base} host +{host}, guest +{guest}")
    if exact and row["elapsed"] < 4:
        problems.append(f"only {row['elapsed']:.2f}s of 4s observed")
    return problems


def wildlife(rows):
    problems = []
    for sid, owner in rows["host"].items():
        copy = rows["guest"].get(sid)
        if copy is None:
            problems.append(f"{owner['name']} session {sid} has no loaded guest copy")
            continue
        for key in ("name", "race"):
            problems += expected(copy.get(key), owner[key], f"session {sid} guest {key}")
    return problems
