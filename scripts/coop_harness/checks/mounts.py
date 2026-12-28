"""Compare native seats on the two games. Handles and serials are local to one game."""
import math
from itertools import combinations

PLAYERS = {"host": "1", "guest": "2"}
APART = 25  # units, 36 cm: nobody sees a horse or a rider stand or shift this far off


def identities(rows):
    def key(body):
        return body["handle"], body["life"]

    return {who: (row["world"], key(row["horse"]), key(row["riders"]["1"]), key(row["riders"]["2"]))
            for who, row in rows.items()}


def replacements(initial, rows):
    """Zero denotes an unresolved reference. Only a different real identity proves replacement."""
    problems = []
    for who, (world, horse, host, guest) in initial.items():
        row = rows[who]
        if row["world"] and row["world"] != world:
            problems.append(f"[{who}] world {world} replaced by {row['world']}")
        for label, old, body in (("horse", horse, row["horse"]), ("host", host, row["riders"].get("1")),
                                 ("guest", guest, row["riders"].get("2"))):
            if body:
                for field, previous in zip(("handle", "life"), old):
                    if body[field] and body[field] != previous:
                        problems.append(f"[{who}] {label} {field} {previous} replaced by {body[field]}")
    return problems


def body_problems(label, body):
    problems = []
    if body["root"] is None:
        problems.append(f"{label} has no drawn root")
    for key in ("handle", "life"):
        if not body[key]:
            problems.append(f"{label} has no {key}")
    for key in ("dead", "changing", "paired"):
        if body[key]:
            problems.append(f"{label} still {key}")
    return problems


def differences(label, row, **expected):
    return [f"{label} {field}={row.get(field)}, expected {value}"
            for field, value in expected.items() if row.get(field) != value]


def rider_problems(label, rider, horse, slot, seated, original):
    problems = body_problems(label, rider)
    problems += differences(label, rider, adopted=original, nodes=True, pending=False, slot=slot)
    controllers = max(rider["third_controllers"], rider["first_controllers"])
    if controllers != int(seated):
        problems.append(f"{label} has {controllers} controllers on one root, expected {int(seated)}")
    if not seated:
        problems += differences(label, rider, collides=True)
        for key in ("interaction", "rider", "target", "sit", "pose", "serial",
                    "installed", "graph", "controller", "readers"):
            if rider[key]:
                problems.append(f"{label} retained {key}={rider[key]}")
        return problems

    # A solo installation predates the adapter. Its real controllers, pose and slot still matter.
    if not original:
        problems += differences(label, rider, installed=True, graph=True, controller=True)
    problems += differences(label, rider, interaction=True, rider=rider["handle"], target=horse["handle"],
                            sit=3, pose=True)
    if not rider["serial"]:
        problems.append(f"{label} missing seat serial")
    for key in ("position", "root"):
        if rider[key] is not None and horse[key] is not None:
            # The saddle leans with a horse on a slope: 124 to 135 units from its feet in every reading, 82 up at least.
            gap, up = math.dist(rider[key], horse[key]), rider[key][2] - horse[key][2]
            if not (110 < gap < 150 and up > 60):
                problems.append(f"{label} {key} is {gap:.1f} units from the horse's feet, {up:.1f} up: not in the saddle")
    return problems


def screen_problems(who, row, driver, passenger, *, adopted=False):
    horse, riders = row["horse"], row["riders"]
    problems = body_problems(f"[{who}] horse", horse)
    aboard = set(PLAYERS.values()) if passenger else ({driver} if driver else set())
    local = PLAYERS[who]
    problems += differences(f"[{who}]", row, player=int(local), mount_camera=local in aboard)
    problems += differences(f"[{who}] horse", horse, interaction=bool(driver), steering=local == driver,
                            target=horse["handle"] if driver else 0)
    if set(riders) != set(PLAYERS.values()):
        return problems + [f"[{who}] expected both riders, got {list(riders)}"]
    if len({horse["handle"], riders["1"]["handle"], riders["2"]["handle"]}) != 3:
        problems.append(f"[{who}] riders and horse share a handle")
    problems += differences(f"[{who}] horse", horse, driver=riders[driver]["handle"] if driver else 0)
    slot = riders[driver]["serial"] if driver else 0
    for player, number in PLAYERS.items():
        original = adopted and number == driver == local == "1"
        problems += rider_problems(f"[{who}] {player} rider", riders[number], horse, slot,
                                   number in aboard, original)
    return problems


def position_problems(label, first, second, *, owner_position=False, horizontal=False):
    problems = []
    for key in ("position", "root"):
        origin = first["position"] if owner_position else first[key]
        if origin is None or second[key] is None:
            continue  # body_problems names the missing root.
        gap = math.dist(origin[:2], second[key][:2]) if horizontal else math.dist(origin, second[key])
        if not gap < APART:
            problems.append(f"{label} {key} differs by {gap:.1f} units, expected <{APART}")
    return problems


def approach_problems(rows, player):
    """Exclude the fixture's move to the flank from the actual boarding measurement."""
    observer = "guest" if player == "host" else "host"
    number = PLAYERS[player]
    owner = rows[player]
    if number not in rows[observer]["riders"] or number not in owner["riders"]:
        return [f"{player} is missing on approach"]
    problems = position_problems(player, owner["riders"][number], rows[observer]["riders"][number])
    if owner["target"] != owner["horse"]["form"] or not owner["ride_prompt"]:
        problems.append(f"[{player}] no Ride prompt on the horse")
    return problems


def seat_problems(rows, driver=None, passenger=False, *, adopted=False, horizontal=False):
    host, guest = rows["host"], rows["guest"]
    problems = []
    for who in PLAYERS:
        problems += screen_problems(who, rows[who], driver, passenger, adopted=adopted)
    if not host["world"] or host["world"] != guest["world"]:
        problems.append(f"Different worlds: host {host['world']}, guest {guest['world']}")
    if host["horse"]["life"] != guest["horse"]["life"]:
        problems.append("Different horse lives")
    for player, number in PLAYERS.items():
        if number in host["riders"] and number in guest["riders"]:
            if host["riders"][number]["life"] != guest["riders"][number]["life"]:
                problems.append(f"Different lives for {player} rider")
    return problems + position_problems("Horse", host["horse"], guest["horse"], horizontal=horizontal)


def guest_can_turn(row):
    """The former driver can watch the passenger before the camera returns to first person."""
    driver = row["riders"].get(PLAYERS["guest"])
    return bool(driver and driver["grounded"] and driver["sit"] == 0 and row.get("mount_camera") is False and
                not driver["paired"] and not driver["interaction"] and not driver["changing"])


def release_problems(rows, previous=None):
    """Check every available fact, including playback when a seat has yet to clear."""
    problems = seat_problems(rows)
    host, guest = rows["host"], rows["guest"]
    for player, number in PLAYERS.items():
        if number in host["riders"] and number in guest["riders"]:
            owner = rows[player]["riders"][number]
            copy = rows["guest" if player == "host" else "host"]["riders"][number]
            problems += position_problems(f"{player} rider", owner, copy, owner_position=True)
    horse = guest["horse"]
    if not horse.get("graph") or horse["played"] <= 0:
        problems.append(f"[guest] missing horse playback: graph={horse.get('graph')}, tick={horse['played']}")
    elif previous:
        problems += replacements(identities(previous), rows)
        last = previous["guest"]["horse"]
        if horse["graph"] != last["graph"]:
            problems.append("[guest] horse graph replaced")
        if horse["played"] <= last["played"]:
            problems.append(f"[guest] playback tick {horse['played']} did not advance past {last['played']}")
    return problems


def stop_problems(stopped, rows):
    problems = []
    for who, row in rows.items():
        horse = row["horse"]
        end = stopped[who]["horse"]["position"]
        if not horse["interaction"] and math.dist(horse["position"], end) > 100:
            problems.append(f"[{who}] horse moved on dismount from {end} to {horse['position']}")
    return problems


def contact_problems(rows, passenger, *, clear=False):
    """A passenger that got off passes through its horse on every game, its own too, and only until they separate.

    On its own game it otherwise rests on the horse and the rider still seated (docs/re/systems/mounts.md).
    """
    problems = []
    for who, row in rows.items():
        rider = row["riders"].get(PLAYERS[passenger])
        if not rider:
            problems.append(f"[{who}] missing {passenger} on foot")
            continue
        gap = math.dist(rider["position"][:2], row["horse"]["position"][:2])
        limit = rider.get("combined_radii")
        if not limit:
            problems.append(f"[{who}] missing capsule radii for {passenger} and horse")
            continue
        if clear and gap <= limit:
            problems.append(f"[{who}] passenger {gap:.1f} units from horse, need more than {limit}")
        passes = not clear and gap <= limit
        problems += differences(f"[{who}] {passenger} at {gap:.1f}/{limit:.1f}", rider, passes_horse=passes)
    return problems


def walk_clear_problems(before, rows, passenger):
    """An apparently correct landing can leave the capsules passing through each other."""
    problems = contact_problems(rows, passenger, clear=True)
    if passenger == "host":
        # The horse is now free to wander. Check that the player actually moved too.
        start = before["host"]["riders"]["1"]["position"]
        rider = rows["host"]["riders"].get("1")
        if rider and math.dist(start[:2], rider["position"][:2]) <= (rider.get("combined_radii") or 0):
            problems.append("[host] still beside the landing spot")
        return problems + release_problems(rows, before)
    problems += seat_problems(rows, "1")
    for who, row in rows.items():
        moved = math.dist(row["horse"]["position"][:2], before[who]["horse"]["position"][:2])
        if moved >= APART:
            problems.append(f"[{who}] horse moved {moved:.1f} units as the guest walked clear")
    return problems


def strides(samples):
    """Articulation changes distances between feet even as the whole model translates and turns."""
    if len(samples) < 5:
        return False
    first, last = samples[0], samples[-1]
    if (not first.get("graph") or not first["played"] or len({s["played"] for s in samples}) < 4
            or math.dist(first["root"][:2], last["root"][:2]) < 120):
        return False
    spans = {}
    previous = first
    for horse in samples:
        if (horse["handle"] != first["handle"] or horse["life"] != first["life"]
                or horse.get("graph") != first["graph"] or horse["played"] < previous["played"]
                or math.dist(previous["root"], horse["root"]) >= 200):
            return False
        previous = horse
        feet = horse.get("feet", {})
        for pair in combinations(sorted(feet), 2):
            spans.setdefault(pair, []).append(math.dist(feet[pair[0]], feet[pair[1]]))
    return any(len(trace) >= 5 and max(trace) - min(trace) > 18 for trace in spans.values())
