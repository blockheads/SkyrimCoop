"""Combat observations, including zero health, detached targets and interrupted pairs."""
import math

from . import Missing, actors
from .bodies import ragdoll_apart
from .inventory import equals as expected, number
from .pairs import BLOW_TOLERANCE, KILL_MOVE_APART, KILL_MOVE_DEATHS_APART, KILL_MOVE_DROP, KILL_MOVE_LAG


def require(value, label, kind):
    if type(value) is not kind:
        raise Missing(f"missing or invalid {label}: {value!r}")
    return value


def ids(values, label, length=None):
    if not isinstance(values, list) or any(type(v) is not int for v in values) or (
            length is not None and len(values) != length):
        raise Missing(f"invalid {label}: {values!r}")
    return values


def point(values, label="position", size=3):
    if not isinstance(values, (list, tuple)) or len(values) != size:
        raise Missing(f"invalid {label}: {values!r}")
    return [number(v, label) for v in values]


def elapsed(seconds, minimum):
    return [] if number(seconds, "elapsed seconds") >= minimum else [f"only {seconds:.2f} of {minimum:g}s"]


def frames(frame, first, count):
    progress = require(frame, "frame", int) - require(first, "initial frame", int)
    return [] if progress >= count else [f"advanced {progress} frames, expected at least {count}"]


def moved(position, start, minimum, *, horizontal=False):
    now, before = point(position), point(start, "starting position")
    gap = math.dist(now[:2], before[:2]) if horizontal else math.dist(now, before)
    return [] if gap > minimum else [f"moved {gap:.2f}, expected more than {minimum:g}"]


def together(row, limit, *, strict=False):
    if absent := actors.absent(row):
        return absent
    gap = math.dist(point(row.get("owner"), "owner"), point(row.get("copy"), "copy"))
    if gap > limit or strict and gap == limit:
        return [f"copy {gap:.2f} units from owner, expected {'under' if strict else 'at most'} {limit:g}"]
    return []


def hit(health, before, minimum=0.5):
    loss = number(before, "starting health") - number(health, "health")
    return [] if loss > minimum else [f"health {before:g} -> {health:g}, expected a drop over {minimum:g}"]


def nearly_dead(health, limit, *, strict=False):
    number(health, "health")
    if health > 0 and (health < limit if strict else health <= limit):
        return []
    return [f"health {health:g}, expected alive and {'below' if strict else 'at most'} {limit:g}"]


def health_matches(row):
    if absent := actors.absent(row):
        return absent
    owner, copy = number(row.get("owner"), "owner health"), number(row.get("copy"), "copy health")
    return [] if abs(owner - copy) <= 1 else [f"health on owner {owner:g}, copy {copy:g}, tolerance 1"]


def spell_landed(row):
    if absent := actors.absent(row):
        return absent
    return hit(row.get("owner"), row.get("before"), 1)


def spell_damage(row):
    gap = number(row.get("owner"), "owner health") - number(row.get("copy"), "copy health")
    return [] if gap <= 5 else [f"copy dropped {gap:g} below the host NPC, limit 5"]


def single_hit(row):
    before, after = number(row.get("before"), "health before"), number(row.get("after"), "health after")
    asked = number(row.get("asked"), "requested damage")
    loss = before - after
    problems = []
    if require(row.get("weapon"), "weapon", str) != "firebolt" and not (asked > 0 and 0.5 * asked < loss < 1.5 * asked):
        problems.append(f"{row['weapon']} took {loss:g}, expected one hit of {asked:g} (within 50%)")
    if after < number(row.get("settled"), "health after first hit") - 0.5:
        problems.append(f"second health drop from {row['settled']:g} to {after:g}")
    return problems + expected(row.get("target"), 0, "victim combat target")


def bash_step(previous, health, staggering):
    loss = number(previous["health"], "previous health") - number(health, "bash health")
    require(staggering, "stagger graph", bool)
    return dict(health=health, drops=previous["drops"] + ([round(loss, 1)] if loss > 0.5 else []),
                staggering=staggering, staggers=previous["staggers"] + int(staggering and not previous["staggering"]))


def bash_counts(row, *, complete=False):
    problems = []
    for name, count in (("health drops", len(row["drops"])), ("staggers", row["staggers"])):
        if count > 1 or complete and count != 1:
            problems.append(f"{count} {name} for one bash, expected one")
    return problems


def experience(row, gain):
    before = point(row.get("before"), "previous level and XP", 2)
    after = point(row.get("after"), "current level and XP", 2)
    matches = after > before if gain else after == before
    if matches:
        return []
    return [f"One-Handed {before} -> {after}, expected {'an increase' if gain else 'no change'}"]


def fleeing_players(players):
    problems = [f"{who} reads fleeing" for who, value in players.items() if value is True]
    if not problems:
        for who, value in players.items():
            require(value, f"{who} fleeing", bool)
    return problems


def closing(row, guest, limit):
    problems = expected(row.get("target"), f"{guest:X}", "controller target")
    gap = math.dist(point(row.get("npc"))[:2], point(row.get("guest"))[:2])
    if gap > limit:
        problems.append(f"NPC {gap:.1f} from guest, expected at most {limit:g}")
    return problems


def heard(row, minimum):
    problems = []
    if number(row.get("target_noise"), "target noise") <= 0:
        problems.append(f"noise {row['target_noise']}, expected a positive value")
    if number(row.get("sound"), "sound term") <= minimum:
        problems.append(f"sound term {row['sound']}, expected over {minimum:g}")
    return problems


def ready_to_kill(row):
    return (expected(row.get("should_attack_kill"), True, "lethal attack")
            + expected(row.get("attack_target"), row["victim"], "attack target"))


def backstab(row):
    start, blow, death = (number(row.get(key), key) for key in ("start", "blow", "death"))
    problems = []
    if death < blow:
        problems.append(f"[guest] died at {death - start:.3f}s before the blow at {blow - start:.3f}s")
    if row["early"]:
        problems.append(f"[host] copy took {len(row['early'])} KillActor before the blow at {blow:.6f}")
    return problems


def paired(row, *, by_frames, entry_seconds):
    if row.get("idle") is None:
        return ["no paired action for the attacker copy"]
    problems = expected(row["idle"], require(row.get("expected_idle"), "original idle", int), "paired idle")
    unit, limit = ("frame", 1) if by_frames else ("s", entry_seconds)
    gap = abs(number(row.get("player"), "player entry") - number(row.get("wolf"), "wolf entry"))
    if gap > limit:
        problems.append(f"pair started {gap:g} {unit} apart, limit {limit}")
    return problems


def wolf_pair(row, tolerance):
    """The guest's attack reaches the host by request. Its wolf may stand until the reply."""
    problems, gaps = [], []
    guest = row["attacker"] == "guest"
    try:
        if guest:
            problems += expected(row.get("killer"), row["expected_killer"], "host killer")
        else:
            clocks = row["slowest"]
            if abs(number(clocks.get("host"), "host clock") - number(clocks.get("guest"), "guest clock")) > 0.05:
                problems.append(f"slowest clocks {clocks}, tolerance 0.05")
    except Missing as error:
        gaps.append(str(error))
    host, copy = row["host"], row["guest"]
    blows = [number(g.get("blow"), "blow") - number(g.get("start"), "start") for g in (host, copy)]
    lag = host["start"] - copy["start"] if guest else copy["start"] - host["start"]
    stood = number(copy.get("died"), "wolf copy death") - copy["blow"]
    if abs(blows[0] - blows[1]) > BLOW_TOLERANCE:
        problems.append(f"blow at {blows[0]:.3f}s on host, {blows[1]:.3f}s on guest, tolerance {BLOW_TOLERANCE}s")
    if lag > KILL_MOVE_LAG:
        problems.append(f"pair lag {lag:.3f}s, limit {KILL_MOVE_LAG}s")
    limit = BLOW_TOLERANCE + (KILL_MOVE_LAG if guest else 0)
    if stood > limit:
        problems.append(f"wolf copy stood {stood:.3f}s after blow, limit {limit}s")
    for name, a, b in zip(("distance", "bearing", "heading"), point(host.get("layout")), point(copy.get("layout"))):
        if abs((a - b + 180) % 360 - 180) > tolerance:
            problems.append(f"pair {name} host {a:.2f}, guest {b:.2f}, tolerance {tolerance}")
    if row.get("pulled"):
        problems.append(f"watcher pulled into the pair at {row['pulled']}")
    elif not row.get("watcher_samples"):
        gaps.append("no state recorded for the watching player")
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps


def wolf_hit(row, before, *, spell=False):
    if not require(row.get("dead"), "dead", bool):
        paired = require(row.get("paired"), "kill move", bool)
        if paired and not spell:
            return []
    return hit(row.get("health"), before)


def separation(entries, blows, attacker, other, align, settle):
    """How differently the other game shows the pair than the attacker's: through each game's own clip (from its
    attacker's kill move start, past the slide to the mark, to its victim's KillActor), the largest difference in the attacker-to-victim gap,
    in the victim's height above the attacker and in the victim's turn from the attacker's (units, degrees)."""
    def samples(game):
        start = next((e for e in entries if e["game"] == game and e["who"] == "attacker" and e["kind"] == "state"
                      and e["state"].get("kill_move") is True), None)
        if start is None:
            return []
        t0 = number(start.get("time"), "kill move start")
        blow = blows[game]
        end = min(number(blow.get("time"), "blow") if blow else t0 + align, t0 + align)
        poses = {who: [e for e in entries if e["game"] == game and e["who"] == who and e["kind"] == "pos"
                       and number(e.get("time"), "pose time") >= t0] for who in ("attacker", "victim")}
        out = []
        for mine in poses["attacker"]:
            if mine["time"] > end:
                break
            theirs = min(poses["victim"], key=lambda e: abs(e["time"] - mine["time"]), default=None)
            if theirs is None or abs(theirs["time"] - mine["time"]) > 0.05:
                continue
            a, b = point(mine.get("pos")), point(theirs.get("pos"))
            angle = number(theirs.get("yaw"), "victim yaw") - number(mine.get("yaw"), "attacker yaw")
            turn = (math.degrees(angle) + 180) % 360 - 180
            out.append((mine["time"] - t0, math.dist(a[:2], b[:2]), b[2] - a[2], turn))
        return out

    own, seen = samples(attacker), samples(other)
    worst = {"gap": 0.0, "height": 0.0, "turn": 0.0, "at": {}}  # at: when each was worst
    compared = 0
    for t, gap, height, turn in seen:
        if t < settle:
            continue
        near = min(own, key=lambda s: abs(s[0] - t), default=None)
        if near is None or abs(near[0] - t) > 0.05:
            continue
        compared += 1
        for key, value in (("gap", abs(gap - near[1])), ("height", abs(height - near[2])), ("turn", abs((turn - near[3] + 180) % 360 - 180))):
            if value > worst[key]:
                worst[key] = round(value, 1)
                worst["at"][key] = round(t, 2)
    if not compared:
        raise Missing("no aligned pair positions after the slide")
    return worst


def pair_states(entries, game, who):
    states = [e for e in entries if e["game"] == game and e["who"] == who and e["kind"] == "state"]
    if not states:
        raise Missing(f"[{game or 'host'}] no state for {who}")
    for entry in states:
        state = entry["state"]
        require(state.get("kill_move"), f"{who} kill move", bool)
        require(state.get("life"), f"{who} life", int)
        number(entry.get("time"), f"{who} time")
        if "bIsSynced" in state:
            require(state["bIsSynced"], f"{who} bIsSynced", bool)
    last = states[-1]["state"]
    return dict(entered=any(e["state"].get("kill_move") is True for e in states),
                paired=last.get("kill_move"), synced=last.get("bIsSynced"),
                died=next((e["time"] for e in states if e["state"].get("life") in (1, 2)), None))


def pair_exit(rows):
    problems = []
    for game, row in rows.items():
        for who in ("attacker", "victim"):
            state = row[who]
            label = f"[{game or 'host'}] {who}"
            if require(state["paired"], label + " kill_move", bool) or state["synced"] is True:
                problems.append(f"{label} still paired (kill_move {state['paired']}, bIsSynced {state['synced']})")
    return problems


def pair_deaths(rows, attacker, start):
    """A victim on the other game can die by word, even before its own KillActor."""
    problems, times, deaths = pair_exit(rows), {}, []
    for game, row in rows.items():
        label = game or "host"
        if start is not None:
            for who in ("attacker", "victim"):
                if not row[who]["entered"]:
                    problems.append(f"[{label}] {who} never entered the kill move")
        died, blow = row["victim"]["died"], row["blow"]
        if start is not None:
            if died is None:
                problems.append(f"[{label}] no victim death in trace")
            else:
                times[f"{label}_death_s"] = round(died - start, 2)
                deaths.append(died)
            if blow is None and game == attacker:
                problems.append(f"[{label}] no victim KillActor or KillMoveEnd")
        if died is not None and blow is not None:
            delay = died - blow
            times[f"{label}_blow_to_death_s"] = round(delay, 2)
            if game == attacker and died < blow - 0.1:
                problems.append(f"[{label}] died {-delay:.2f}s before the blow")
            if delay > KILL_MOVE_DROP:
                problems.append(f"[{label}] stood {delay:.2f}s after the blow")
        for key in ("deferred_kill", "kill_queued"):
            problems += expected(row.get(key), False, f"[{label}] {key}")
    if len(deaths) == 2:
        gap = times["deaths_apart_s"] = round(abs(deaths[0] - deaths[1]), 2)
        if gap > KILL_MOVE_DEATHS_APART:
            problems.append(f"victim deaths {gap:.2f}s apart")
    return times, problems


def alignment(row):
    return [f"pair {key} differs by {row[key]} at {row['at'][key]}s, limit {KILL_MOVE_APART}"
            for key in ("gap", "height") if number(row.get(key), key) > KILL_MOVE_APART]


def ragdoll_problems(rows, *, settled=False):
    """At rest each coordinate agrees within one unit and rotation within 0.05 radians."""
    problems = []
    for game, bodies in rows.items():
        if not require(bodies, "ragdoll bodies", list):
            problems.append(f"[{game or 'host'}] no ragdoll bodies")
        for i, body in enumerate(bodies):
            label = f"[{game or 'host'}] body {i}"
            if require(body.get("awake"), "awake", bool):
                problems.append(f"{label} awake")
            if settled:
                if not require(body.get("in_world"), "in_world", bool):
                    problems.append(f"{label} out of the world")
                if require(body.get("motion"), "motion", int) == 4:
                    problems.append(f"{label} keyframed")
    host, guest = rows[""], rows["client"]
    if host and guest:
        problems += ragdoll_apart(host, guest, units=1, turn=0.05)
    return problems


def dragged(row):
    problems = []
    if number(row.get("moved"), "owner movement") < number(row.get("dragged"), "copy movement") / 2:
        problems.append(f"drag moved owner {row['moved']:.1f} but copy {row['dragged']:.1f}, expected at least half")
    return problems + expected(row.get("down"), True, "victim still down")


def both_dead(rows):
    return [p for game, dead in rows.items() for p in expected(dead, True, f"[{game or 'host'}] victim dead")]


def strict_pair(report):
    return ([] if report["action"] else ["no paired action"]) + report["problems"]


def drag_started(row):
    if number(row.get("dragged"), "dragged") >= 5:
        return []
    return [f"copy moved {row['dragged']:.1f}, expected at least 5, bone {row['picked']}, walked "
            f"{row['walked']:.1f}, held {row['held']}, contacts {row['contacts']}"]


def candidates(rows, copy):
    seen = {require(row.get("actor"), "candidate", int) for row in require(rows, "candidates", list)}
    return [f"missing target {actor:X}" for actor in (0x14, copy) if actor not in seen]
