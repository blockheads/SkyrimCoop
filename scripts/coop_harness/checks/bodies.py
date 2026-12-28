"""The two games' observations of a loose object, a shared reference or a ragdoll."""
import bisect
import math
from typing import NamedTuple

from . import PLAYERS, compare_each, findings, Missing
from .carry import carrying_problems
from .chest import item_differences
from .inventory import equals, integer, number, point
from .pickup import available_problems
from .session import differences

PLAYED_GROUP = 0xFFEC  # a body another game moves, steered here (BodyGroups::kPlayed, BodyGroupTypes.h)


def closed_gate(rows, closed):
    """Both players see the closed gate."""
    visible = dict(has_3d=True, hidden=False, open_state=closed)
    return compare_each(PLAYERS, lambda who: differences(rows.get(who), visible, f"[{who}] "))


def position(body, label="body"):
    if not isinstance(body, dict):
        raise Missing(f"{label} unavailable")
    return point(body.get("position"), f"{label} position")


def located(body):
    position(body)
    return []


def rotation(value):
    if not isinstance(value, (list, tuple)) or len(value) != 4:
        raise Missing(f"expected quaternion, got {value!r}")
    return [number(x, "quaternion") for x in value]


def turn_problems(a, b, radians, label):
    # The same rotation can arrive as q or -q. Keep the native dot-product boundary.
    dot = abs(sum(x * y for x, y in zip(rotation(a), rotation(b))))
    if dot >= math.cos(radians / 2):
        return []
    angle = 2 * math.acos(dot)
    return [f"{label} {angle:.4f} rad, expected at most {radians}"]


def nearby(at, target, within, label="position"):
    """The world's 'near' tolerance applies to each axis independently."""
    a, b = point(at, label), point(target, "target")
    if any(abs(x - y) > within for x, y in zip(a, b)):
        return [f"{label} {a}, expected {b} within {within} on each axis"]
    return []


def displaced(body, start, units):
    at = position(body)
    if all(abs(x - y) <= units for x, y in zip(at, point(start, "start"))):
        return [f"still within {units} of {start} at {at}"]
    return []


def simulated(body, dynamic):
    motion = integer(body.get("motion"), "motion")
    problems = [] if motion in dynamic else [f"motion {motion}, expected simulation"]
    if integer(body.get("group"), "collision group") == PLAYED_GROUP:
        problems.append("still steered by the holder's game (group kPlayed)")
    return problems


def asleep(body):
    return equals(body.get("awake"), False, "body awake")


def at_rest(body):
    return located(body) + asleep(body)


def lies_at(body, rest, within):
    gap = math.dist(position(body), point(rest, "rest"))
    return [] if gap < within else [f"{gap:.1f} from the rest {rest}, expected < {within}"]


def no_snaps(snaps):
    return [f"jumped {jump}" for jump in snaps]


def on_floor(body, spot, within, *, dropped=False):
    at = position(body)
    problems = asleep(body)
    if (gap := math.dist(at[:2], spot[:2])) >= within:
        problems.append(f"{gap:.2f} from {spot} horizontally, expected < {within}")
    if dropped and math.dist(at, spot) <= 0.05:
        problems.append(f"still at the drop point {spot}")
    return problems


def follows_hold(row, dynamic):
    shown, held = row["shown"], row["held"]
    problems = nearby(position(shown, "copy"), position(held, "held"), 10)
    # Held in another game: keyframed, or steered there in the played group (BodyGroups::kPlayed).
    steered = integer(shown.get("group"), "copy collision group") == PLAYED_GROUP
    if integer(shown.get("motion"), "copy motion") in dynamic and not steered:
        problems.append(f"held copy still simulated (motion {shown['motion']}, group {shown['group']})")
    return problems


def same_pose(a, b, units, radians):
    problems = nearby(position(a), position(b), units)
    return problems + turn_problems(a.get("rotation"), b.get("rotation"), radians, "turned")


def loose(rows):
    problems = available_problems(rows, 1)
    for who in PLAYERS:
        point(rows[who].get("body"), f"{who} tankard")
    return problems


def lifted(rows, before, player):
    problems = carrying_problems(rows, before, player)
    rise = rows["guest"]["body"][2] - before["guest"]["body"][2]
    if rise <= 20:
        problems.append(f"guest lifted the tankard {rise:.2f}, expected > 20")
    return problems


def action_done(outcome):
    if not isinstance(outcome, dict) or not isinstance(outcome.get("status"), str):
        raise Missing("missing action outcome")
    if outcome["status"] == "not_ready" or "input unavailable" in (outcome.get("reason") or ""):
        raise Missing(f"action blocked: {outcome.get('reason')}")
    if outcome["status"] == "done":
        return []
    return [f"{outcome['status']} {outcome.get('reason', '')} at frame {outcome.get('frame', '?')}"]


def exclusive(row):
    problems, gaps = [], []
    for who in PLAYERS:
        try:
            problems += [f"{who} {p}" for p in action_done(row.get(who))]
        except Missing as error:
            gaps.append(f"{who} {error}")
    return findings(problems, gaps)


def track_of(rows, who):
    track = rows[who].get("physics")
    if not isinstance(track, dict):
        raise Missing(f"{who} has no tankard physics reading")
    for field in ("writer", "action", "tick"):
        integer(track.get(field), f"{who} physics {field}")
    if type(track.get("rest")) is not bool:
        raise Missing(f"{who} physics rest unreadable")
    return track


def flight(rows, writer):
    problems = available_problems(rows, 1)
    tracks = {who: track_of(rows, who) for who in PLAYERS}
    for who, track in tracks.items():
        problems += equals(rows[who].get("holder"), 0, f"{who} holder")
        problems += equals(track["writer"], writer, f"{who} flight writer")
        problems += equals(track["rest"], False, f"{who} at rest")
    if tracks["host"]["action"] <= 0:
        problems.append("no shared flight action")
    return problems + equals(tracks["guest"]["action"], tracks["host"]["action"], "guest flight action")


def reliable_rest(rows, released, high, final=None):
    problems = loose(rows)
    track = track_of(rows, "guest")
    problems += equals(track["writer"], 1, "rest writer")
    problems += equals(track["rest"], True, "guest at rest")
    if track["action"] <= released:
        problems.append(f"rest action {track['action']} did not follow flight {released}")
    if final is not None:
        problems += equals(track["action"], final, "rest action after one second")
    # The host can retire its track once the local body sleeps at the accepted pose.
    if "physics" in rows["host"] and track_of(rows, "host") != track:
        problems.append(f"rest tracks differ: host {rows['host']['physics']}, guest {track}")
    for who in PLAYERS:
        row = rows[who]
        problems += equals(row.get("holder"), 0, f"{who} holder")
        for field, limit in (("speed", 2), ("turn_speed", 0.1)):
            if number(row.get(field), f"{who} {field}") >= limit:
                problems.append(f"{who} {field} {row[field]}, expected < {limit}")
        if (drop := high - row["body"][2]) < 10:
            problems.append(f"{who} fell {drop:.2f}, expected at least 10")
    host, guest = rows["host"], rows["guest"]
    if (gap := math.dist(host["body"], guest["body"])) > 2:
        problems.append(f"tankards {gap:.2f} apart, expected at most 2")
    return problems + turn_problems(host.get("rotation"), guest.get("rotation"), 0.05, "tankards differ by")


# A body's place and its nodes' pose say where it lies only once it sleeps in both games.
# A moving reference's rows that wait for it to rest: its place, bodies and nodes, and a door's open state and record.
SETTLING_FIELDS = ("position", "position_3d", "collision", "pose", "open_state", "changes")


def settling(current, known, awake, streaks, now, was_held=(), first=False):
    """One world reading folded into the end comparison: (streaks, held). streaks: {(ref, field): (since, text)} of
    differences in every reading since `since`; only the first reading starts one, or a reference held in the reading
    before (was_held) that has come to rest. held: {ref: {field: text}}, a place or pose of a reference awake in
    either game (awake: {ref: (host, guest)}), which waits for the next reading."""
    held, result = {}, {}
    for ref, fields in current.items():
        for field, text in fields.items():
            if (ref, field) in known:
                continue
            if field in SETTLING_FIELDS and any(awake.get(ref, (False, False))):
                held.setdefault(ref, {})[field] = text
            elif (ref, field) in streaks or first or ref in was_held:
                result[(ref, field)] = (streaks.get((ref, field), (now,))[0], text)
    return result, held


def loosened(rows):
    return [f"{row.label} {', '.join(row.loosened)}" for row in rows if row.loosened]


MOTION_RANGE = 4096.0  # the host sends a body's motion only to a player this near it (NearBody), its rest to everyone


class Excused(NamedTuple):
    """The references still awake as the end comparison ends whose difference is noted, not failed."""
    moving: list = []  # on the host, in a scene Skyrim itself keeps in motion
    unsent: list = []  # on the host, a loose item whose motion is sent to no player
    turned: list = []  # in both games, with each of its bodies in the same place


def excused(rows, held, host_moving, players):
    """held: the references that wait for their rest. players: where each player stands, None if not known."""
    result = Excused([], [], [])
    for row in sorted((row for row in rows if row.label in held), key=lambda row: row.label):
        host, guest = row.awake
        if host and host_moving and not row.far_apart:
            result.moving.append(row.label)
        elif host and row.place and all(player and math.dist(row.place, player) > MOTION_RANGE for player in players):
            result.unsent.append(row.label)
        elif host and guest and row.turned_only:
            result.turned.append(row.label)
    return result


def comparison_notes(loose, left=Excused()):
    """What the end comparison left out or compared loosely, for the run's result."""
    notes = [f"{len(labels)} {why}: " + ", ".join(labels) for labels, why in (
        (left.moving, "not compared, still moving on the host"),
        (left.unsent, "not compared, still moving on the host with no player near"),
        (left.turned, "only turned apart, still moving in both games")) if labels]
    if loose:
        more = f" (+{len(loose) - 20} more)" if len(loose) > 20 else ""
        notes.append(f"{len(loose)} compared loosely: " + "; ".join(loose[:20]) + more)
    return notes


def still_moving(held, seen, seconds, readings):
    """A held difference at the deadline, with the game its reference was awake in: on one game only in all of the
    wait's readings, or as last read."""
    games = {(True, False): "on the host", (False, True): "on the guest", (True, True): "in both games"}
    result = {}
    for ref, fields in held.items():
        states = seen.get(ref) or []
        if len(states) == readings and len(set(states)) == 1 and states[0] in ((True, False), (False, True)):
            other = "on the guest" if states[0] == (True, False) else "on the host"
            who = f"awake {games[states[0]]} only, asleep {other}, all the wait"
        else:
            who = f"awake {games.get(states[-1], 'in neither game') if states else 'in neither game'}"
        result[ref] = {field: f"still moving after {seconds:.0f} s ({who}): {text}" for field, text in fields.items()}
    return result


def reference(row):
    """WorldState always writes these fields. A model without named nodes can omit pose."""
    if not isinstance(row, dict):
        raise Missing("no reference")
    for key in ("id", "base", "cell", "type", "flags"):
        integer(row.get(key), key)
    position(row, "reference")
    point(row.get("rotation"), "reference rotation")
    number(row.get("scale"), "scale")
    if type(row.get("has_3d")) is not bool:
        raise Missing("missing model state")
    if row["has_3d"]:
        point(row.get("position_3d"), "model position")
        if type(row.get("hidden")) is not bool:
            raise Missing("missing visibility")
    if "changes" in row:
        integer(row["changes"], "changes")
    for key in ("graph", "pose", "items"):
        if key in row and not isinstance(row[key], dict):
            raise Missing(f"invalid {key}")
    if "collision" in row and not isinstance(row["collision"], list):
        raise Missing("invalid collision list")
    for body in row.get("collision", []):
        position(body)
        rotation(body.get("rotation"))
        integer(body.get("motion"), "motion")
        if type(body.get("in_world")) is not bool or type(body.get("awake")) is not bool or not isinstance(body.get("node"), str):
            raise Missing("missing body node or world state")
    return row


def picked_bases(rows):
    if not rows:
        raise Missing("no placed bases to compare")
    problems = []
    for ref, pair in rows.items():
        host, guest = pair["host"], pair["guest"]
        if host is None:
            raise Missing(f"{ref} disappeared on the host")
        if guest is None:
            problems.append(f"{ref} absent on guest")
            continue
        for who, view in pair.items():
            integer(view.get("base"), f"{ref} {who} base")
            if type(view.get("has_3d")) is not bool or (view["has_3d"] and type(view.get("hidden")) is not bool):
                raise Missing(f"{ref} {who} visibility")
            if not isinstance(view.get("nodes"), list):
                raise Missing(f"{ref} {who} model nodes")
        for key in ("base", "has_3d", "hidden", "nodes"):
            if host.get(key) != guest.get(key):
                problems.append(f"{ref} {key}: host {host.get(key)}, guest {guest.get(key)}")
    return problems


def roll(items):
    if not isinstance(items, dict) or not items:
        raise Missing("no items in the host roll")
    for item, count in items.items():
        if integer(count, f"item {item}") <= 0:
            raise Missing(f"invalid roll count {item}: {count}")
    return []


def bag_counts(bags):
    for who, row in bags.items():
        if not row:
            raise Missing(f"{who} has no bag counts")
        for item, value in row.items():
            integer(value, f"{who} count of {item}")
    return []


def looted(row):
    """The guest and the host's record of it gain the whole roll. The host gains nothing."""
    roll(row["roll"])

    def holder(who):
        gained = {}
        for item in row["roll"]:
            before = integer(row["before"][who].get(item), f"{who} initial count of {item}")
            gained[item] = integer(row["after"][who].get(item), f"{who} final count of {item}") - before
        return item_differences({} if who == "host" else row["roll"], gained, "expected", f"{who} gain")

    return compare_each(("host", "guest", "guest record"), holder)


def put_back(rows, turn=None):
    if not rows:
        raise Missing("no objects to put back")
    problems = []
    for ref, row in rows.items():
        if turn is None:
            off = nearby(row["position"], row["start"], 3)
            if not row["body"]:
                raise Missing(f"{ref} has no host body")
            off += asleep(row["body"])
        else:
            off = same_pose(row["guest"], row["host"], 1, turn)
        problems += [f"{ref} {p}" for p in off]
    return problems


def knocked(value, down):
    state = integer(value, "knock state")
    return [] if bool(state) == down else [f"knock {state}, expected {'down' if down else 'up'}"]


def lay_still(history, now, parts, seconds=5, units=3):
    """Whether no body moved further than `units` in the last `seconds`. Havok can keep a wedged ragdoll awake for good."""
    history.append((now, [position(part, f"body {i}") for i, part in enumerate(parts)]))
    while len(history) > 1 and history[1][0] <= now - seconds:
        history.pop(0)
    return (history[0][0] <= now - seconds and len({len(p) for _, p in history}) == 1
            and all(math.dist(a, b) <= units for _, earlier in history for a, b in zip(earlier, history[-1][1])))


def ragdoll_rest(row, dynamic):
    """Asleep, or awake and still where it lies."""
    parts = row.get("parts")
    if not parts:
        raise Missing("no ragdoll bodies")
    motions, awake = [], []
    for i, part in enumerate(parts):
        position(part, f"body {i}")
        rotation(part.get("rotation"))
        motions.append(integer(part.get("motion"), f"motion {i}"))
        awake += equals(part.get("in_world"), True, f"body {i} in the physics world")  # a standing actor's are out of it
        if not row.get("still"):
            awake += equals(part.get("awake"), False, f"body {i} awake")
    if not any(m in dynamic for m in motions):
        awake.append(f"no simulated body in {motions}")
    if type(row.get("dead")) is not bool:
        raise Missing("owner death state unavailable")
    return awake


def ragdoll_apart(owner, copy, units=2, turn=0.05):
    if not isinstance(owner, list) or not isinstance(copy, list) or not owner or not copy:
        raise Missing("empty ragdoll")
    problems = []
    if len(owner) != len(copy):
        problems.append(f"{len(owner)} bones vs {len(copy)}")
    for i, (a, b) in enumerate(zip(owner, copy)):
        for problem in same_pose(a, b, units, turn):
            problems.append(f"bone {i} {problem}" + (", awake" if b.get("awake") else ""))
    return problems


def visible_apart(owner, copy, limit):
    gaps = [(i, math.dist(point(a["bone"], "owner bone"), point(b["bone"], "copy bone")))
            for i, (a, b) in enumerate(zip(owner, copy)) if a.get("bone") is not None and b.get("bone") is not None]
    if not gaps:
        raise Missing("no corresponding visible bones")
    return [f"visible bone {i} lies {gap:.1f} from its owner's, expected at most {limit}" for i, gap in gaps if gap > limit]


def lying(row, apart):
    owner, copy = row["rest"], row["copy"]
    problems = equals(copy.get("dead"), True, "copy dead") if owner["dead"] else []
    try:
        problems += ragdoll_apart(owner["parts"], copy["parts"])
        problems += visible_apart(owner["parts"], copy["parts"], apart)
    except Missing:
        if not problems:
            raise
    return problems


def lying_now(row, count, dynamic, apart):
    """Against the owner's body as it lies now. It can be moved again after its first rest."""
    owner = row["rest"]
    return ([f"owner {p}" for p in ragdoll_rest(owner, dynamic)] + equals(len(owner["parts"]), count, "owner bones")
            + lying(row, apart))


def knockdown_pose(row):
    """The copy can follow any of the owner's poses strictly between 50 and 600 ms earlier."""
    if row is None or not 0.05 < row["age"] < 0.6:
        raise Missing("no overlapping knockdown poses")
    return ragdoll_apart(row["owner"], row["copy"], 4, 0.2)


def fall_frames(entries, actor):
    """Only simulated parts have readings. Standing actors can have all-null parts."""
    frames = []
    for frame in entries:
        if not isinstance(frame, dict):
            raise Missing("unreadable trace frame")
        if integer(frame.get("id"), "traced actor") != actor or frame.get("rendered"):
            continue
        t = integer(frame.get("t"), "frame time")
        if frames and t <= frames[-1]["t"]:
            raise Missing(f"out of order frame at {t}")
        integer(frame.get("flags_3d"), "visibility")
        integer(frame.get("knock"), "knock state")
        position(frame, "actor")
        for key in ("pelvis", "head"):
            if frame.get(key) is not None:
                point(frame[key], key)
        if not isinstance(frame.get("bodies"), list):
            raise Missing(f"missing body list at {t}")
        for body in frame["bodies"]:
            if body is not None:
                position(body)
                asleep(body)
                integer(body.get("motion"), "motion")
                if body.get("bone") is not None:
                    point(body["bone"], "visible bone")
        frames.append(frame)
    return frames


def fall(owner, copy):
    """How much of each body was traced, and whether it stayed the same actor in the same world throughout."""
    row = dict(changed=[])
    for who, frames in (("owner", owner), ("copy", copy)):
        row[who] = dict(frames=len(frames), bodies=sum(any(f["bodies"]) for f in frames))
        for field in ("world", "subject", "actor_life", "registration"):
            seen = {f[field] for f in frames if field in f}
            if len(seen) > 1:
                row["changed"].append(f"{who} changed {field}: {sorted(seen)}")
    return row


def skeleton(owner, copy, delay):
    """Worst visible bone gap against the closest owner pose in the playback window, and whether the copy was out of
    view (culled) for most of its get-up."""
    times = [frame["t"] for frame in owner]
    worst, compared = 0.0, 0
    for frame in copy:
        if not 1 <= frame["knock"] <= 6 or frame["flags_3d"] & (1 << 20):
            continue
        start = bisect.bisect_left(times, frame["t"] - delay[1])
        end = bisect.bisect_right(times, frame["t"] - delay[0])
        gaps = []
        for source in owner[start:end]:
            if not 1 <= source["knock"] <= 6 or source["flags_3d"] & (1 << 20):
                continue
            bones = [math.dist(a["bone"], b["bone"]) for a, b in zip(frame["bodies"], source["bodies"])
                     if a and b and a.get("bone") and b.get("bone")]
            if bones:
                gaps.append(max(bones))
        if gaps:
            worst = max(worst, min(gaps))
            compared += 1
    rising = [bool(frame["flags_3d"] & (1 << 20)) for frame in copy if frame["knock"] in (5, 6)]
    return dict(compared=compared, worst=worst, unseen=sum(rising) > len(rising) / 2)


def trace_problems(row, *, getup=None, stray=None):
    problems = list(row.get("changed", []))
    if row.get("jitter"):
        problems.append(row["jitter"])
    gaps = list(row.get("gaps", []))
    for who in ("owner", "copy"):
        if row[who]["frames"] < 3 or not row[who]["bodies"]:
            gaps.append(f"{who} ragdoll not traced")
    if getup is not None:
        motion = row.get("motion")
        if not motion:
            gaps.append("no facing or get-up comparison")
        else:
            for spin in motion["spins"]:
                problems.append(f"copy spun away by {spin['worst']:.1f} degrees at {spin['start']:.2f}s")
            if not motion["getups"]:
                gaps.append("no owner get-up transition")
            for owner, copy in motion["getups"]:
                if copy is None or abs(owner - copy) > getup:
                    problems.append(f"get-up times owner {owner:.3f}, copy {copy}, expected within {getup}s")
        if not row["compared"]:
            gaps.append("no visible skeleton frames compared")
        if row["unseen"]:
            gaps.append("the copy was out of view for most of its get-up")
        if row["worst"] > stray:
            problems.append(f"copy skeleton {row['worst']:.1f} units off its owner, expected at most {stray}")
        if row["snaps"]:
            problems.append(f"{len(row['snaps'])} copy-only snaps: {row['snaps'][:3]}")
    return findings(problems, gaps)


def stood(at, spot, within):
    distance = math.dist(point(at, "actor")[:2], spot[:2])
    return [] if distance < within else [f"actor {distance:.2f} from {spot}, expected < {within}"]


def faces(rotation, yaw):
    angle = point(rotation, "copy rotation")[2]
    gap = abs((angle - yaw + math.pi) % math.tau - math.pi)
    return [] if gap < 0.1 else [f"copy faces {angle:.3f}, expected {yaw:.3f} within 0.1 rad"]


def swing_measurements(swing, pressed, shown, top):
    """Measure capsule penetration and match each held height to the nearest other-game frame. stayed: the nearest
    the bucket was for three frames in a row, as a hard swing presses it into the contact for one or two."""
    result = dict(nearest={}, stayed={}, falls=0, worst=0, matched=0, gaps=[], frames={})
    gaps = result["gaps"]

    def series(action, name, size):
        rows = action.get("series") if isinstance(action, dict) else None
        if not isinstance(rows, list) or not rows:
            gaps.append(f"no {name} samples")
            return []
        result["frames"][name] = len(rows)
        if len(rows) != action.get("frame"):
            gaps.append(f"{name} has {len(rows)} of {action.get('frame')} frames")
        valid, offs = [], []
        for row in rows:
            offs.append(math.inf)
            try:
                if not isinstance(row, list) or len(row) != size:
                    raise Missing("wrong column count")
                t = number(row[0], "wall time")
                if valid and t < valid[-1][0]:
                    raise Missing("samples out of order")
                if name != "watch":
                    off, over = number(row[1], "distance"), number(row[2], "height")
                    if 0 < over < top:
                        offs[-1] = off
                        if off < result["nearest"].get(name, dict(off=math.inf))["off"]:
                            result["nearest"][name] = dict(off=off, over=over, time=t)
                valid.append((t, number(row[-1], "height")))
            except Missing:
                continue
        if (stayed := min(map(max, offs, offs[1:], offs[2:]), default=math.inf)) < math.inf:
            result["stayed"][name] = stayed
        if len(rows) != len(valid):
            gaps.append(f"{name} missing {len(rows) - len(valid)} samples")
        return valid

    series(swing, "swing", 3)
    if pressed is not None or shown is not None:
        held, watched = series(pressed, "hold", 4), series(shown, "watch", 2)
        if not held or not watched or held[-1][0] < watched[0][0] or watched[-1][0] < held[0][0]:
            gaps.append("no overlapping held and watched heights")
        else:
            times = [t for t, _ in watched]
            falling = False
            for t, z in held:
                i = min(bisect.bisect_left(times, t), len(times) - 1)
                if i and abs(times[i - 1] - t) < abs(times[i] - t):
                    i -= 1
                below = z - watched[i][1]
                result["matched"] += 1
                result["worst"] = max(result["worst"], below)
                result["falls"] += int(below > 10 and not falling)
                falling = below > 10
    return result


def outside_capsule(row, minimum, touching):
    """The bucket reached her, in the swing and while held against her, and stayed out of her."""
    problems = [f"held bucket stayed in Lydia's capsule in the {phase}, {off:.2f} off axis for three frames, "
                f"expected at least {minimum}" for phase, off in row["stayed"].items() if off < minimum]
    if row["falls"]:
        problems.append(f"other bucket fell {row['falls']} times, up to {row['worst']:.1f} below the held one")
    gaps = row["gaps"] + [f"the bucket never reached her in the {phase}: nearest {near and round(near['off'], 1)}, "
                          f"touching is at most {touching}" for phase in row["frames"] if phase != "watch"
                          if (near := row["nearest"].get(phase)) is None or near["off"] > touching]
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps


def stayed_put(row):
    rest = point(row["rest"], "initial rest")
    if not row["watch"]:
        raise Missing("no readings after set-down")
    problems, gaps = [], []
    for frame in row["watch"]:
        try:
            at = position(frame, "set-down bucket")
            if type(frame.get("awake")) is not bool:
                raise Missing("missing wake state")
        except Missing as error:
            gaps.append(str(error))
            continue
        gap, drop = math.dist(at, rest), rest[2] - at[2]
        if gap > 5 or drop > 5:
            problems.append(f"{frame['seconds']:.2f}s: bucket {gap:.1f} from rest, {drop:.1f} below it")
    if not problems:
        point(row["placer"], "placer final position")
        if gaps:
            raise Missing(gaps[0])
    return problems


def own_activation_left_out(events):
    """The host's events less its own activations, each with the lock_changed straight after it: opening a door
    with lock data re-sets the lock, unchanged (form-state.md: activate, lock_changed, open)."""
    shared, after = [], False
    for kind in events:
        if kind != "activate" and not (after and kind == "lock_changed"):
            shared.append(kind)
        after = kind == "activate"
    return shared


def changed_alike(row, expected):
    """Both games' events for one change; `expected`: the kinds without the host's own activations, and how many those are."""
    host, guest = row["host"], row["guest"]
    if expected is None:
        return {} if host == guest else {"events": f"{host} vs {guest}"}
    (kinds, activations), shared = expected, own_activation_left_out(host)
    problems = [] if shared == guest else [f"{shared} vs {guest}"]
    if guest != list(kinds):
        problems.append(f"guest {guest}, expected {list(kinds)}")
    if host.count("activate") != activations:
        problems.append(f"host activated {host.count('activate')} times, expected {activations}")
    return {"events": "; ".join(problems)} if problems else {}
