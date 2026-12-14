"""Movement across a chat draft, command notices and shared NPC spawns."""
import math

from . import Missing
from .dialogue import input_problems
from .inventory import point
from .population import CREATED_ID, representative
from .session import field


def stopped(row):
    moved = math.dist(point(row.get("resting"), "rest in chat"), point(row.get("after"), "rest after Escape"))
    problems = [f"still moving after Escape ({moved:.2f} units, expected at most 5)"] if moved > 5 else []
    try:
        problems += input_problems(field(row, "input", dict))
    except Missing as error:
        if not problems:
            raise
        problems.append(str(error))
    return problems


def notice(row):
    expected, lines = field(row, "expected", str), field(row, "lines", list)
    if any(type(line) is not str for line in lines):
        raise Missing("unreadable system chat")
    count = lines.count(expected)
    return [] if count == 1 else [f"saw {count} system lines for {expected!r}, expected one"]


def added(actors, before):
    if not isinstance(actors, list):
        raise Missing("missing population")
    return [a for a in actors if field(a, "form", int) >= CREATED_ID and a["form"] not in before]


def spawn_problems(host, guest, before, count):
    owners, copies = added(host, before["host"]), added(guest, before["guest"])
    problems = []
    for who, rows in (("host", owners), ("guest", copies)):
        if len(rows) != count:
            problems.append(f"[{who}] {len(rows)} new actors, expected {count}")
        subjects = [field(a, "subject", int) for a in rows]
        if len(set(subjects)) != len(rows):
            problems.append(f"[{who}] duplicate subjects {subjects}")
    for actor in owners:
        subject = actor["subject"]
        base = field(actor, "base", int)
        matches = [a for a in copies if a["subject"] == subject]
        if len(matches) != 1:
            problems.append(f"subject {subject} has {len(matches)} new guest copies, expected one")
            continue
        copy, = matches
        field(copy, "registration", int)
        field(copy, "ready", bool)
        field(copy, "base", int)
        if representative(host, guest, actor) != copy:
            problems.append(f"subject {subject} has no unique rendered pair, host {actor['form']:X}/{base:X}, "
                            f"guest {copy['form']:X}/{copy['base']:X} ready={copy['ready']} "
                            f"registration={copy['registration']}")
    return problems


def spawns(host, guest, before, count):
    return not spawn_problems(host, guest, before, count)


def wolves(rows, wolf):
    if not isinstance(rows, list) or not rows:
        raise Missing("no spawned actors to check")
    problems = []
    for row in rows:
        form, base = field(row, "form", int), field(row, "base", int)
        if base == wolf:
            continue
        templates = [field(template, "id", int) for template in field(row, "templates", list)]
        if not {0xB83C2, wolf}.intersection(templates):
            problems.append(f"unexpected /spawn wolf result {form:08X}, base {base:X}, templates {templates}")
    return problems
