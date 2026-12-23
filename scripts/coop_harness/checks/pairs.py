"""Compare two cumulative pair watches. Native instances and handles are local to one game."""
import math

from .gait import walks

KILL_MOVE_LAG = 0.6
KILL_MOVE_DROP = 0.6  # Seconds after KillActor for the hand-back to reach both games.
KILL_MOVE_DEATHS_APART = 0.3
KILL_MOVE_APART = 25.0  # Allowed cross-game difference in partner gap, height or final body position.
BLOW_TOLERANCE = 0.35


def clear(actor):
    return not any(actor[field] for field in ("pair", "flag", "synced", "queued", "clip_death"))


def participants(before, rows):
    problems = []
    for who, row in rows.items():
        old = before[who]
        for key in ("world", "cell", "local"):
            if row[key] != old[key]:
                problems.append(f"[{who}] {key} changed from {old[key]} to {row[key]}")
        for part in ("attacker", "victim"):
            actor = row[part]
            for key in ("form", "life", "registration", "model", "graph"):
                if not actor[key] or actor[key] != old[part][key]:
                    problems.append(f"[{who}] {part} {key} changed from {old[part][key]} to {actor[key]}")
    for part in ("attacker", "victim"):
        if len({row[part]["life"] for row in rows.values()}) > 1:
            problems.append(f"different {part} lives")
    return problems


def response(before, rows):
    """The button was sent. What independently proves that the game responded?"""
    for who, row in rows.items():
        w = row["watch"]
        if w["instance"]:
            return f"[{who}] native pair"
        if w["accepted"] > before[who]["watch"]["accepted"]:
            return f"[{who}] job accepted"
        if row["attacker"]["attacking"]:
            return f"[{who}] attack animation"
        if w["dying"] or row["victim"]["dead"] or row["victim"]["health"] < before[who]["victim"]["health"]:
            return f"[{who}] victim hit"


def entry(rows):
    problems = []
    for who, row in rows.items():
        if row["watch"]["instance"] and row["watch"]["start_us"]:
            continue
        if row["watch"]["dying"] or row["victim"]["dead"]:
            problems.append(f"[{who}] death without a native pair start")
        else:
            problems.append(f"[{who}] missing native pair start")
    return problems


def contact(rows):
    return [] if rows["guest"]["watch"]["kill_actor"] else ["[guest] missing KillActor"]


def death(rows):
    return contact(rows) + [f"[{who}] missing final death" for who, row in rows.items()
                            if not row["watch"]["deaths"] or not row["victim"]["dead"]]


def counts(before, rows, *, complete):
    """The task totals include older actions. The event counters start when the listener is armed."""
    problems = []
    for who, row in rows.items():
        w = row["watch"]
        if w["replaced"]:
            problems.append(f"[{who}] pair replaced")
        if w["observer_paired"]:
            problems.append(f"[{who}] observer paired")
        guest = int(who == "guest")
        totals = {"accepted": guest, "delivered": guest, "cancelled": 0, "awards": guest}
        events = {"dying": 1, "deaths": 1, "other_death_events": 0}
        if guest:
            events["kill_actor"] = 1
        elif w["kill_actor"] > 1:
            problems.append(f"[host] KillActor observed {w['kill_actor']} times")
        for key, expected in (totals | events).items():
            n = w[key] - before[who]["watch"][key] if key in totals else w[key]
            if not 0 <= n <= expected or (complete and n != expected):
                problems.append(f"[{who}] {key} {n}, expected {expected}")
    return problems


def recovery(before, rows):
    problems = []
    for who, row in rows.items():
        for key in ("controls", "camera", "target"):
            if row[key] != before[who][key]:
                problems.append(f"[{who}] {key} {row[key]}, expected {before[who][key]}")
        if row["blocked"] or row["attacker"]["dead"]:
            problems.append(f"[{who}] attacker dead or input blocked")
        for key in ("exit_us", "settled"):
            if not row["watch"][key]:
                problems.append(f"[{who}] missing {key}")
        for part in ("attacker", "victim"):
            if not clear(row[part]):
                problems.append(f"[{who}] {part} still paired or queued")
        if row["attacker"]["deferred"] != before[who]["attacker"]["deferred"] or row["victim"]["deferred"]:
            problems.append(f"[{who}] deferred death remains")
        if not row["victim"]["lying"]:
            problems.append(f"[{who}] body not lying down")
    gap = math.dist(rows["host"]["victim"]["position"], rows["guest"]["victim"]["position"])
    if not math.isfinite(gap) or gap > KILL_MOVE_APART:
        problems.append(f"resting positions differ by {gap:.1f}, expected at most {KILL_MOVE_APART}")
    return problems


def rest(rows):
    return [f"[{who}] missing host_rest" for who, row in rows.items() if not row["watch"]["host_rest"]]


def walking(clean, rows, gait):
    problems = []
    moved = math.dist(clean["guest"]["position"][:2], rows["guest"]["position"][:2])
    if not math.isfinite(moved) or moved <= 20:
        problems.append(f"[guest] moved {moved:.1f}, expected more than 20")
    if not walks(clean["host"]["attacker"], gait):
        problems.append("[host] no fresh walking gait on the original guest copy")
    return problems


def sequence(rows):
    """The guest's blow precedes both dying events. Final death can follow the pair's exit."""
    problems = entry(rows)
    host, guest = rows["host"]["watch"], rows["guest"]["watch"]
    for key in ("action", "idle"):
        if not guest[key] or host[key] != guest[key]:
            problems.append(f"different paired {key}, host {host[key]}, guest {guest[key]}")
    blow = guest["kill_actor_us"]
    if not 0 < guest["start_us"] <= blow <= guest["exit_us"]:
        problems.append("KillActor outside guest pair")
    if guest["kill_end_us"] and guest["kill_end_us"] < blow:
        problems.append("guest clip ended before the blow")
    for who, row in rows.items():
        w = row["watch"]
        if not w["guest_fall"]:
            problems.append(f"[{who}] never observed guest authority over the fall")
        if not 0 < w["start_us"] < w["exit_us"]:
            problems.append(f"[{who}] missing or out-of-order start and exit")
        if not row["victim"]["dead"]:
            problems.append(f"[{who}] victim still alive")
        if not w["dying_us"]:
            problems.append(f"[{who}] missing dying time")
        elif w["dying_us"] < max(w["start_us"], blow):
            problems.append(f"[{who}] dying before the pair or the guest's blow")
        if not w["death_us"]:
            problems.append(f"[{who}] missing final death time")
        elif w["death_us"] < w["dying_us"]:
            problems.append(f"[{who}] final death before dying")
        expected = row["attacker"]["form"] if who == "host" else 0
        if w["killer"] != expected:
            problems.append(f"[{who}] native killer {w['killer']:08X}, expected {expected:08X}")
    gaps = [
        ("pair starts", abs(host["start_us"] - guest["start_us"]), KILL_MOVE_LAG),
        ("blow to dying", max(host["dying_us"], guest["dying_us"]) - blow, KILL_MOVE_DROP),
        ("dying events", abs(host["dying_us"] - guest["dying_us"]), KILL_MOVE_DEATHS_APART),
        ("pace to the blow", abs((host["dying_us"] - host["start_us"]) - (blow - guest["start_us"])), BLOW_TOLERANCE),
    ]
    for label, gap, limit in gaps:
        if gap > limit * 1e6:
            problems.append(f"{label} differ by {gap / 1e6:.3f}s, limit {limit}s")
    return problems


def problems(before, rows):
    return participants(before, rows) + counts(before, rows, complete=True) + sequence(rows) + recovery(before, rows) + rest(rows)
