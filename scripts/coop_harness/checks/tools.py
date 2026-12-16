"""Movement across a chat draft, command notices and what commands change in the shared world."""
import math

from . import Missing, compare_each, difference, findings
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


def weather(row, form):
    """Agreeing on the old weather is no answer to a command."""
    want = field(row, "want", int)
    problems = difference("the weather the host gives", want, form)
    try:
        return problems + difference("guest weather override", field(row.get("guest"), "override", int), want)
    except Missing as error:
        return findings(problems, [str(error)])


def knows(rows, **expected):
    """Each player's own (known, unlocked) pair."""
    def compare(who):
        known = rows.get(who)
        if not isinstance(known, (list, tuple)) or len(known) != 2 or any(type(flag) is not bool for flag in known):
            raise Missing(f"[{who}] unreadable word state {known!r}")
        return difference(f"[{who}] known and unlocked", tuple(known), (expected[who],) * 2)

    return compare_each(expected, compare)


def one_each(rows):
    return [f"[{who}] {len(refs)} new references, expected one" for who, refs in rows.items() if len(refs) != 1]


def disabled(rows, flag):
    return compare_each(rows.items(), lambda item: [] if field(item[1], "flags", int) & flag
                        else [f"[{item[0]}] still enabled"])
