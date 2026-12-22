"""Why a copy was shown late: a load, a stopped host, a door, Skyrim's file line, or plainly late."""
import re

LOAD_WINDOW_MS = 5000  # a copy whose owner's first place has not come yet, this soon after a load, is the load's
STOPPED_REPORT_MS = 500  # a stopped host's pose follows its restart by about 300 ms
DEADLINE_MS = 1000  # HoldFirstFrame
REVEAL_PLACES = re.compile(r"\((\d+) ms after its model, (\d+) ms when last checked, hidden NPC, "
                           r"outside [1-9A-F][0-9A-F]*, the player inside [1-9A-F][0-9A-F]*\)")
LINE_SLACK = 2  # updates around the ask and the finish in which Skyrim's file line may serve nobody
OWN_READ = 5  # updates a copy with nothing ahead took to get its own files, at most


def behind_a_door(reason, told):
    """An outdoor NPC, hidden until its first overdue check, which found the player indoors (testing.md)."""
    ages = REVEAL_PLACES.fullmatch(told)
    return bool(reason == "pose" and ages and 0 < int(ages[2]) < DEADLINE_MS <= int(ages[1]))


def in_the_file_line(when, copy, reason, told, waits):
    """How long this late pose waited for its turn in Skyrim's one-load-per-update file line (63980), else None.
    Only its last wait counts, so asking late or twice, or getting ready late after its files, still uses up the second."""
    age = re.match(r"\((\d+) ms after its model", told)
    if reason != "pose" or not age:
        return None
    placed = when - int(age[1])
    mine = [w for w in waits if w["copy"] == int(copy, 16) and w["asked"] <= when
            and (not w["finished"] or w["finished"] > placed)]
    if not mine or any(not w["finished"] or not w["ready"] for w in mine):
        return None
    last = max(mine, key=lambda w: w["finished"])
    waited = last["finished"] - max(last["asked"], placed)
    own = last["ready"] - placed - waited
    moved = last["passed_over"] <= LINE_SLACK and last["updates"] <= last["served"] + OWN_READ
    return waited if moved and own <= DEADLINE_MS else None


def describe_waits(reveals, waits):
    """Each late copy's file waits in ms from being shown, for the run's log."""
    lines = []
    for when, copy, reason, told in reveals:
        age = re.match(r"\((\d+) ms after its model", told)
        mine = [w for w in waits if w["copy"] == int(copy, 16) and w["asked"] > when - 10_000]
        rows = [", ".join([f"{key} {w[key] - when:+d}" if w[key] else f"not {key}" for key in ("asked", "finished", "ready")]
                          + [f"{w['ahead']} ahead", f"{w['served']} served first", f"{w['updates']} updates", f"passed over {w['passed_over']}"])
                for w in mine]
        lines.append(f"{copy} shown at 0 waiting for {reason}, in place -{age[1] if age else '?'}: "
                     + (" | ".join(rows) or "no file wait"))
    return lines


def late_reveals(who, count, reveals, loads, *, host_stop=None, waits=()):
    """What this run's late copies (the last `count`) say: notes on those late at a load, a deliberate host stop,
    behind a door or in the file line, and the copies that are plainly late."""
    counted = reveals[-count:] if count else []
    notes, after_load, indoors, in_line, late = [], [], [], [], []
    for when, copy, reason, told in counted:
        if (host_stop and copy == host_stop[2] and reason in ("pose", "position")
                and host_stop[0] <= when <= host_stop[1] + STOPPED_REPORT_MS):
            notes.append(f"guest showed the stopped host's copy {copy} waiting for {reason} at {when} "
                         f"({when - host_stop[1]:+d} ms from resume, stop {host_stop[0]} to {host_stop[1]})")
        elif reason == "position" and any(0 <= when - load <= LOAD_WINDOW_MS for load in loads):
            after_load.append(copy)
        elif len(counted) == count and behind_a_door(reason, told):
            indoors.append(copy)
        elif (waited := in_the_file_line(when, copy, reason, told, waits)) is not None:
            in_line.append(f"{copy} {waited} ms")
        else:
            late.append(f"{copy} after {reason}")
    late += ["one no longer in the log"] * (count - len(counted))
    for copies, text in ((after_load, f"{who} showed {len(after_load)} copies after a load before their place came: "),
                         (indoors, f"{who}'s player had gone inside before {len(indoors)} outdoor NPCs could be shown unposed: "),
                         (in_line, f"{who} had {len(in_line)} late copies ready within a second of their own time, after "
                                   "waiting in Skyrim's file line: ")):
        if copies:
            notes.append(text + ", ".join(copies))
    return notes, late
