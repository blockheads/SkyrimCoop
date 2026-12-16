"""Rest menus, clock changes, sleep spells and spatial conditions."""
from . import Missing, compare_each, findings, ownership
from .session import field
from .story import expected, integer, number, values
from .travel import PLAYERS, hour_agreement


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
    return compare_each(PLAYERS, lambda who: expected(rows.get(who), target, who))


def calendar_problems(rows, tolerance=1 / 1440):
    host, guest = rows["host"], rows["guest"]

    def compare(part):
        a = number(host.get(part), f"host {part}")
        b = number(guest.get(part), f"guest {part}")
        differs = abs(a - b) >= tolerance if part == "days_passed" else a != b
        return [f"{part} host {a}, guest {b}"] if differs else []

    return compare_each(("day", "month", "year", "raw_days", "days_passed"), compare)


def evening(clock):
    hour = number(clock.get("hour"), "guest hour")
    return [] if abs(hour - 22.5) <= 0.1 else [f"guest hour {hour}, expected 22.5 ± 0.1"]


def starting_day(day):
    number(day, "starting raw_days")
    return []


def next_morning(clock, day, who="host"):
    def compare(part):
        if part == "raw_days":
            return expected(clock.get(part), number(day, "starting raw_days") + 1, f"{who} raw_days")
        hour = number(clock.get(part), f"{who} hour")
        return [] if abs(hour - 2.5) <= 0.15 else [f"{who} hour {hour}, expected 2.5 ± 0.15"]

    return compare_each(("raw_days", "hour"), compare)


def same_morning(rows, day):
    """Read date and clock together so a later correction on one cannot hide drift on the other."""
    def morning(pair):
        return compare_each(PLAYERS, lambda who: next_morning(pair[who], day, who))

    return compare_each((calendar_problems, hour_agreement, morning), lambda compare: compare(rows))


def rest_health(health, before=None, *, restored=False):
    number(health, "starter health")
    if before is None:
        return [] if health > 30 else [f"health {health} too low to damage safely"]
    if restored:
        return [] if health >= before - 0.5 else [f"health {health}, expected at least {before - 0.5}"]
    return [] if health < before - 20 else [f"health {health}, expected below {before - 20}"]


def sleep_fixture(row):
    """PlayerSleepQuest gives no rested bonus with beast blood or the Lover Stone."""
    problems = expected(row.get("beast"), False, "PlayerHasBeastBlood")
    lover = integer(row.get("lover"), "Lover Stone", 1)
    for who in PLAYERS:
        if f"0:{lover:X}" in values(field(row, "spells", dict), who):
            problems.append(f"{who} already has the Lover Stone ability")
    if len(values(row, "bonuses")) != 3:
        raise Missing("expected all three PlayerSleepQuest abilities")
    for spell in row["bonuses"]:
        integer(spell, "rested-spell property", 1)
    return problems


def rested(rows):
    return compare_each(PLAYERS, lambda who: [] if values(rows, who) else [f"{who} has no rested bonus"])


def bonuses(rows, target):
    return compare_each(PLAYERS, lambda who: expected(sorted(values(rows, who)), sorted(target[who]),
                                                      f"{who} rested bonus"))


def ring_turn(rows, previous, compare, compare_pose):
    """A matching idle model on both games cannot prove a turn."""
    problems = ownership.ring_pose(rows, compare, compare_pose)
    if previous is not None and not compare_pose(previous, rows["host"]["pose"]):
        problems.append("the ring did not turn on the host")
    return problems


def statue_history(events, fire, copy):
    """A missing hit field cannot disprove a measured strike on the host."""
    targets, gaps = [], []
    for event in events:
        try:
            if event["kind"] == "hit" and field(event, "source", int) == fire:
                targets.append(field(event, "target", int))
        except Missing as error:
            gaps.append(str(error))
    if gaps and 0x14 not in targets:
        raise Missing(" | ".join(gaps))
    return findings(ownership.statue_hits(targets, copy), gaps)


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
