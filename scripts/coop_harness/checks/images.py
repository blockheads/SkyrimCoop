"""The saved modifiers, the transfer window and the clocks seen after entry."""
import math

from . import Missing
from .session import field

SEQUENCE = 0x613A4  # TG05SequenceImod, animated for 165 seconds.
HOLD = 0xF756E  # FadeToBlackHoldImod has no timer.


def forms(rows):
    if not isinstance(rows, list):
        raise Missing("unreadable image list")
    return [field(row, "form", int) for row in rows]


def staged(rows, expected):
    return [f"image {form:X} missing" for form in sorted(expected.difference(forms(rows)))]


def cleared(pair):
    problems, gaps = [], []
    for who in ("host", "guest"):
        try:
            problems += [f"[{who}] image {form:X} still active" for form in forms(pair.get(who))]
        except Missing as error:
            gaps.append(f"[{who}] {error}")
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps


def replay(rows, expired):
    return ["replayed the expired fade after entry"] if expired in forms(rows) else []


def survivors(rows, held_strength):
    seen = forms(rows)
    problems = [f"image {form:X} present {seen.count(form)} times, expected once"
                for form in (HOLD, SEQUENCE) if seen.count(form) != 1]
    for image, form in zip(rows, seen):
        if form not in (HOLD, SEQUENCE):
            problems.append(f"unexpected image {form:X}")
            continue
        wanted = held_strength if form == HOLD else 0.1
        strength = field(image, "strength", int, float)
        if not math.isclose(strength, wanted, abs_tol=1e-5):
            problems.append(f"image {form:X} strength {strength}, expected {wanted}")
    return problems


def restored(row):
    number, before = field(row, "number", int), field(row, "before", int)
    problems = [] if number > before else [f"guest load number {number} did not advance past {before}"]
    return problems + survivors(row.get("images"), 0.1)


def playback(rows, held_strength, minimum=0):
    problems = survivors(rows, held_strength)
    for image in rows:
        form = image["form"]
        if form not in (HOLD, SEQUENCE):
            continue
        if field(image, "animated", bool) != (form == SEQUENCE):
            problems.append(f"image {form:X} animated={image['animated']}, expected {form == SEQUENCE}")
        if form == SEQUENCE:
            elapsed = field(image, "elapsed", int, float)
            duration = field(image, "duration", int, float)
            if not 0 < elapsed < duration:
                problems.append(f"sequence clock {elapsed} outside (0, {duration})")
            if elapsed < minimum:
                problems.append(f"sequence clock {elapsed}, expected at least {minimum}")
    return problems


def elapsed(rows):
    return next(image["elapsed"] for image in rows if image["form"] == SEQUENCE)


def age(rows, held_strength):
    return None if playback(rows, held_strength) else elapsed(rows)


def alignment(pair):
    initial = field(pair, "initial", int, float)
    problems, gaps = [], []
    for who in ("host", "guest"):
        try:
            problems += [f"[{who}] {p}" for p in playback(pair.get(who), 0.25, initial)]
        except Missing as error:
            gaps.append(f"[{who}] {error}")
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    if not gaps and all(forms(pair[who]).count(SEQUENCE) == 1 for who in ("host", "guest")):
        host, guest = elapsed(pair["host"]), elapsed(pair["guest"])
        if abs(host - guest) >= 1:
            problems.append(f"sequence clocks {host} and {guest}, expected less than one second apart")
    return problems + gaps


def progress(pair):
    if problems := alignment(pair):
        return problems
    clock = min(elapsed(pair["host"]), elapsed(pair["guest"]))
    target = field(pair, "first", int, float) + 2
    return [] if clock >= target else [f"slower clock {clock}, waiting for {target}"]


def sent(reply):
    counts = field(reply, "counters", dict)
    field(counts.get("session pump us"), "count", int)

    def count(name):
        # DiagnosticProbe only emits a message counter after the first send.
        key = f"sent {name} bytes"
        return field(counts[key], "count", int) if key in counts else 0

    return count("NotifyEntry"), count("NotifySaveChunk")


def transfer(row):
    entries, chunks = field(row, "entries", int), field(row, "chunks", int)
    if chunks <= 0:
        return [f"no new save chunk ({chunks}), entry notifications {entries}"]
    # Waiting and Transfer. Ready would let ordinary live playback pass the check.
    return [] if entries == 2 else [f"Missed the image transfer window after {entries} entry notifications"]
