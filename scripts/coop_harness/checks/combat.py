"""Combat observations, including zero health, detached targets and interrupted pairs."""
import math

from . import Missing, findings, actors
from .bodies import ragdoll_apart
from .inventory import equals as expected, number
from .session import field
from .pairs import KILL_MOVE_APART, KILL_MOVE_DEATHS_APART, KILL_MOVE_DROP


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


def firebolt_damage(row, loss):
    effect = require(row.get("effect"), "spell effect", dict)
    magnitude, resistance, difficulty, duration, weight, power = (
        number(effect.get(key), key) for key in ("magnitude", "resistance_factor", "difficulty",
                                                "taper_duration", "taper_weight", "taper_power"))
    if min(magnitude, resistance, difficulty, duration, weight, power) <= 0:
        raise Missing(f"invalid Firebolt damage inputs: {effect}")
    impact = magnitude * resistance * difficulty
    # 34092 samples the decreasing taper at each tick's end, so its integral bounds the burn.
    maximum = impact * (1 + weight * duration / (power + 1))
    count = require(row.get("applications"), "Firebolt applications", int)
    problems = expected(count, 1, "Firebolt applications")
    if count == 1:
        problems += expected(row.get("sources"), [require(row.get("caster"), "caster", int)], "Firebolt casters")
    if not impact <= loss <= maximum:
        problems.append(f"Firebolt took {loss:g}, expected {impact:g} to {maximum:g} including the taper")
    return problems


def single_hit(row):
    before, after = number(row.get("before"), "health before"), number(row.get("after"), "health after")
    asked = number(row.get("asked"), "requested damage")
    loss = before - after
    if require(row.get("weapon"), "weapon", str) == "firebolt":
        return firebolt_damage(row, loss) + expected(row.get("target"), 0, "victim combat target")
    problems = []
    if not (asked > 0 and 0.5 * asked < loss < 1.5 * asked):
        problems.append(f"{row['weapon']} took {loss:g}, expected one hit of {asked:g} (within 50%)")
    if after < number(row.get("settled"), "health after first hit") - 0.5:
        problems.append(f"second health drop from {row['settled']:g} to {after:g}")
    return problems + expected(row.get("target"), 0, "victim combat target")


def respawn_hold(row, target):
    """A wolf holding the 10 s respawn must both be fighting and have put the standing player in combat."""
    return (expected(row.get("target"), target, "wolf target")
            + expected(row.get("wolf_combat"), 1, "wolf combat state")
            + expected(row.get("in_combat"), True, "standing player in combat"))


def back_to_stage(bearing, to_stage):
    """Between the victim and the stage, give or take a blocked spot: the stage is then behind the killer."""
    off = abs((number(bearing, "killer's bearing") - to_stage + 180) % 360 - 180)
    return [] if off <= 45 else [f"stands {off:.0f} degrees off the stage's side of the victim, expected within 45"]


def experience(row, gain):
    before = point(row.get("before"), "previous level and XP", 2)
    after = point(row.get("after"), "current level and XP", 2)
    matches = after > before if gain else after == before
    if matches:
        return []
    return [f"One-Handed {before} -> {after}, expected {'an increase' if gain else 'no change'}"]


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


def faces(row, goal, limit):
    """Each game's heading (degrees) within `limit` of `goal`, the short way round."""
    out = []
    for who, value in row.items():
        number(value, f"{who} heading")
        if abs((value - goal + 180) % 360 - 180) > limit:
            out.append(f"{who} heading {value:g}, expected {goal:g}")
    return out


def killed_by_copy(row):
    copy = require(row.get("copy"), "the attacker's copy", int)
    return expected(row.get("killer"), copy, "killer")


def same_fall(row):
    """Motion needs at least three frames of each body."""
    short = [f"{who} {count} frames" for who, count in row["frames"].items() if require(count, "frames", int) < 3]
    return findings([row["beyond"]] if row["beyond"] else [], [f"too few ragdoll samples: {', '.join(short)}"] if short else [])


def pair_watched(row):
    problems = expected(row.get("paired"), False, "pair still playing")
    return problems if require(row.get("views"), "views during the pair", int) else [*problems, "no view during the pair"]


def wolf_hit(row, before, *, spell=False):
    if not require(row.get("dead"), "dead", bool):
        paired = require(row.get("paired"), "kill move", bool)
        if paired and not spell:
            return []
    return hit(row.get("health"), before)


def separation(entries, blows, attacker, other, align, settle):
    """How differently the other game shows the pair than the attacker's: through each game's own clip (from its
    attacker's kill move start, past the slide to the mark, to its victim's KillActor), the largest difference in the attacker-to-victim gap,
    in the victim's height above the attacker and in the victim's turn from the attacker's (units, degrees).
    A blow inside the slide leaves nothing after it, so that pair is compared from its start and at each game's blow."""
    def start(game):
        row = next((e for e in entries if e["game"] == game and e["who"] == "attacker" and e["kind"] == "state"
                    and e["state"].get("kill_move") is True), None)
        return row and number(row.get("time"), "kill move start")

    def clip(game):
        return number(blows[game].get("time"), "blow") - start(game) if blows[game] and start(game) is not None else None

    short = any(length is not None and length <= settle for length in map(clip, (attacker, other)))

    def pair(t, mine, theirs):
        a, b = point(mine.get("pos")), point(theirs.get("pos"))
        angle = number(theirs.get("yaw"), "victim yaw") - number(mine.get("yaw"), "attacker yaw")
        return t, math.dist(a[:2], b[:2]), b[2] - a[2], (math.degrees(angle) + 180) % 360 - 180

    def moving(game, end):
        return {who: [e for e in entries if e["game"] == game and e["who"] == who and e["kind"] == "pos"
                      and start(game) <= number(e.get("time"), "pose time") and not (short and e["time"] > end)]
                for who in ("attacker", "victim")}

    def at_blow(game):
        """Each body's own last pose before that game's blow, never an older one."""
        blow = blows[game]["time"]
        last = {who: max(rows, key=lambda e: e["time"], default=None) for who, rows in moving(game, blow).items()}
        for who, row in last.items():
            if row is None or blow - row["time"] > 0.05:
                raise Missing(f"[{game or 'host'}] no {who} pose at its blow")
        return pair(blow - start(game), last["attacker"], last["victim"])

    def samples(game):
        t0 = start(game)
        if t0 is None:
            return []
        blow = blows[game]
        end = min(number(blow.get("time"), "blow") if blow else t0 + align, t0 + align)
        poses = moving(game, end)
        out = []
        for mine in poses["attacker"]:
            if mine["time"] > end:
                break
            theirs = min(poses["victim"], key=lambda e: abs(e["time"] - mine["time"]), default=None)
            if theirs is None or abs(theirs["time"] - mine["time"]) > 0.05:
                continue
            out.append(pair(mine["time"] - t0, mine, theirs))
        return out

    if short and None in (clip(attacker), clip(other)):
        raise Missing("no start or blow in both games of a pair that ends inside the slide")
    own, seen = samples(attacker), samples(other)
    worst = {"gap": 0.0, "height": 0.0, "turn": 0.0, "at": {}}  # at: when each was worst
    compared = 0

    def compare(shown, mine):
        t, gap, height, turn = shown
        for key, value in (("gap", abs(gap - mine[1])), ("height", abs(height - mine[2])), ("turn", abs((turn - mine[3] + 180) % 360 - 180))):
            if value > worst[key]:
                worst[key] = round(value, 1)
                worst["at"][key] = round(t, 2)

    for row in seen:
        if row[0] < settle and not short:
            continue
        near = min(own, key=lambda s: abs(s[0] - row[0]), default=None)
        if near is None or abs(near[0] - row[0]) > 0.05:
            continue
        compared += 1
        compare(row, near)
    if not compared:
        raise Missing("no aligned pair positions before the blow" if short else "no aligned pair positions after the slide")
    if short:
        mine, shown = at_blow(attacker), at_blow(other)
        compare(shown, mine)
        worst["at_blow"] = {"gap": [round(mine[1], 1), round(shown[1], 1)],
                            "height": [round(mine[2], 1), round(shown[2], 1)], "compared": compared}
    return worst


def footing_problems(rows, ground, seconds=1.0, drift=2.0):
    """The player has stood on the ground in one place for the last `seconds`."""
    last = rows[-1]
    for row in reversed(rows):
        if field(row, "footing", int) != ground or field(row, "jumping", bool):
            return ["not standing"]
        if math.dist(row["at"], last["at"]) > drift:
            return ["still moving"]
        if last["time"] - row["time"] >= seconds:
            return []
    return [f"not steady for {seconds}s yet"]


# GetTargetHeight's window on every kill move root (KillMoveFrontSideRoot and the rest): the victim's z minus the attacker's.
KILL_MOVE_HEIGHT = 35.0


def level_with_victim(height, window=KILL_MOVE_HEIGHT):
    """The attacker stands within the kill move roots' height window of its victim (not on its back: 20261218-092042)."""
    if height is None:
        return ["no height read"]
    if abs(height) <= window:
        return []
    return [f"the attacker stands {abs(height):.0f} {'above' if height < 0 else 'below'} its victim, outside {window:.0f}"]


def attack_taken(entries, game):
    """The attacker's first swing its game took: an attack or a kill move event the graph accepted (input taken)."""
    return next((entry for entry in entries if entry["game"] == game and entry["who"] == "attacker"
                 and entry["kind"] == "input" and entry.get("taken")
                 and (entry["event"].startswith("attack") or entry["event"].startswith("pa_KillMove"))), None)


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


def game_seconds(entries, game, start, end):
    """The seconds `game`'s own clock ran between two moments: a kill cam slows everything on screen alike."""
    speeds = [(entry["time"], entry["state"]["time"]) for entry in entries
              if entry["game"] == game and entry["kind"] == "game" and type((entry.get("state") or {}).get("time")) in (int, float)]
    speed, at, ran = 1.0, start, 0.0
    for time, now in speeds:
        if time >= end:
            break
        if time > at:
            ran += (time - at) * speed
            at = time
        speed = now
    return ran + max(end - at, 0) * speed


def pair_deaths(rows, attacker, start):
    """A victim on the other game can die by word, even before its own KillActor. `stood`: blow to death in the game's
    own time (game_seconds)."""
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
            if (stood := row.get("stood", delay)) > KILL_MOVE_DROP:
                problems.append(f"[{label}] stood {stood:.2f}s after the blow")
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


def exchange(started):
    """Two killing swings at once ({game: its player's paired action or None}): the games that started a pair, and
    the problems. Both is a crossing (kill-moves R1); one is R2 (the later swing met a victim already in a pair and
    stayed plain); none fails."""
    paired = [game for game, action in started.items() if action]
    return paired, [] if paired else ["no pair started on either game"]


def exchange_winner(paired, winner):
    """With one pair, its attacker survives: the other swing was a plain one."""
    if len(paired) != 1 or paired[0] == winner:
        return []
    return [f"{winner or 'host'} survived, but only {paired[0] or 'host'} started a pair"]

