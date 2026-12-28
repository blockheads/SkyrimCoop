"""Comparisons for the co-op harness."""
import collections
import math
import re
import time
from typing import NamedTuple
from .checks import Missing, traps
from .common import (
    DIALOGUE_FIELDS,
    DIALOGUE_GRACE,
    LOG_LINE,
    REFUSED_REPLAY,
    log_time,
    ANGLE_TOLERANCE,
    AMBIENT_LOOP_BODIES,
    BODY_TOLERANCE,
    BODY_TURN_TOLERANCE,
    CHANGES_CONTENTS,
    CHANGES_ENCOUNTER_ZONE,
    CHANGES_FORM_FLAGS,
    CHANGES_HAVOK_MOVED,
    CHANGES_LOCK,
    DOOR_MOVING,
    DOOR_OPEN,
    CHANGES_MOVED,
    CHANGES_OWN,
    CREATED_ID,
    REFR_BIT_8,
    CRITTER_MARKERS,
    DYNAMIC_MOTIONS,
    FALLS_FOR_EVER,
    FLOAT_TOLERANCE,
    FORM_DELETED,
    FORM_DISABLED,
    FORM_NOT_SYNCED,
    CHANGES_ITEM_EXTRA,
    FORM_TYPE_NAMES,
    LOOSE_ITEM_TYPES,
    LOW_PELVIS,
    NODE_TOLERANCE,
    PLACE_FIELDS,
    POSITION_TOLERANCE,
    RAISED_PELVIS,
    ROTATE_TOLERANCE,
    SCENERY_SCRIPTS,
    STANCE_TOLERANCE,
    UNMOVED_TOLERANCE,
    VALUE_TOLERANCE,
    LOOPING_BANNER_BASES,
    WORLD_FIELDS,
    WORLD_TOLERANCES,
)


def distance(a, b):
    return sum((x - y) ** 2 for x, y in zip(a, b)) ** 0.5


def near(a, b, tolerance, angle=False):
    a, b = (v if isinstance(v, list) else [v] for v in (a, b))
    def gap(x, y):
        d = abs(x - y) % (2 * math.pi) if angle else abs(x - y)
        return min(d, 2 * math.pi - d) if angle else d
    return len(a) == len(b) and all(gap(x, y) <= tolerance for x, y in zip(a, b))


def show_value(field, value):
    if value is None:
        return "-"
    if field in ("base", "cell", "owner"):
        return f"{value:X}"
    if field in ("flags", "changes"):
        return f"{value:#x}"
    if isinstance(value, list):
        return "(" + ", ".join(f"{v:.2f}" if field == "rotation" else f"{v:.0f}" for v in value) + ")"
    if isinstance(value, dict):
        return "{" + ", ".join(f"{k}: {v}" for k, v in value.items()) + "}"
    return str(value)


def pose_moved(a, b, name):
    return not near(a[name]["position"], b[name]["position"], NODE_TOLERANCE) or not near(a[name]["rotate"], b[name]["rotate"], ROTATE_TOLERANCE)


REST_TURN = math.radians(30)  # a body asleep on both games may turn this far unseen: leaning, not fallen over
MACE_TURN = math.radians(10)  # between two rests of one hanging mace (traps.md)


def matrix_turn(a, b):
    """The angle between two row-major 3x3 rotations, in radians."""
    trace = sum(a[3 * i + j] * b[3 * i + j] for i in range(3) for j in range(3))
    return math.acos(max(-1.0, min(1.0, (trace - 1) / 2)))


def awake_states(host, guest):
    """For a simulated body's difference: whether each game reads it awake."""
    if not (simulated(host) or simulated(guest)):
        return ""
    state = lambda ref: "awake" if moving(ref) else "asleep"
    return f" ({state(host)} vs {state(guest)})"


def rested(host, guest):
    """A body asleep on both games: its turn may differ by REST_TURN."""
    return simulated(host) and simulated(guest) and not moving(host) and not moving(guest)


def pose_difference(a, b, a_again=(), b_again=(), turn=None, tolerance=NODE_TOLERANCE):
    """The nodes of two poses ({name: {position, rotate}}) that are not where the other game's are. With each pose
    sampled again, a node that moved between one game's samples animates on its own (an idle loop, which the engine
    also stops off-camera) and is skipped. turn: for a body asleep in both games, how far a node may turn. The nodes'
    places then follow the body's, which is compared by itself."""
    # Node names by case: BSFixedString's pool is case-insensitive, so each game keeps the spelling it met first
    # (docs/re/systems/engine-names.md; that pose node names take it is inferred from the duo's runs).
    fold = lambda pose: {name.lower(): node for name, node in (pose or {}).items()}
    a, b, a_again, b_again = fold(a), fold(b), [fold(p) for p in a_again], [fold(p) for p in b_again]
    moved = []
    for name in sorted(set(a) | set(b)):
        if any(name in a and name in again and pose_moved(a, again, name) for again in a_again) or \
                any(name in b and name in again and pose_moved(b, again, name) for again in b_again):
            continue
        if name not in a or name not in b:
            moved.append(f"{name} {'host only' if name in a else 'client only'}")
        elif turn is None and not near(a[name]["position"], b[name]["position"], tolerance):
            moved.append(f"{name} at {show_value('position', a[name]['position'])} vs {show_value('position', b[name]['position'])}")
        elif (not near(a[name]["rotate"], b[name]["rotate"], BODY_TURN_TOLERANCE) if turn is None
              else matrix_turn(a[name]["rotate"], b[name]["rotate"]) > turn):
            moved.append(f"{name} turned {show_value('rotation', a[name]['rotate'])} vs {show_value('rotation', b[name]['rotate'])}"
                         f" ({math.degrees(matrix_turn(a[name]['rotate'], b[name]['rotate'])):.1f}°)")
    return "; ".join(moved[:6]) + (f" (+{len(moved) - 6} more)" if len(moved) > 6 else "")


def scenery(ref):
    """Why a reference is each game's own and not compared, or None: a critter or a fish (its script), or moved on a
    path on its game's clock (docs/re/systems/physics.md, "A translating reference")."""
    if set(ref.get("scripts") or ()) & set(SCENERY_SCRIPTS):
        return "critter"
    if ref.get("on_path"):
        return "on a path"
    if ref["id"] >= CREATED_ID and ref["base"] in CRITTER_MARKERS:
        return "a critter's marker"
    return None


def drawn_apart(fields, host, guest):
    """A placed, animated object that differs only in where its parts are drawn. Out of a player's sight Skyrim runs its
    clip on and leaves the drawn place behind (docs/re/systems/traps.md)."""
    return (bool(host and guest) and fields.keys() <= {"pose", "collision"} and host["id"] < CREATED_ID
            and not simulated(host) and not simulated(guest))


def simulated(ref):
    """A physics object both games simulate: its first body dynamic (not keyframed by an animation, not fixed)."""
    return (first_body(ref) or {}).get("motion") in DYNAMIC_MOTIONS


def loose_object(ref):
    """A placed item lying in the world, its first body dynamic. Not plants, doors or activators."""
    return ref.get("id", 0) < CREATED_ID and FORM_TYPE_NAMES.get(ref.get("type")) in LOOSE_ITEM_TYPES and simulated(ref)


def collision_difference(a, b, turns=True, places=True, skip_places=frozenset(), tolerance=BODY_TOLERANCE,
                         turn=BODY_TURN_TOLERANCE):
    """Two lists of physics bodies ({node, in_world, position, rotation}) that differ, in order; a simulated body's
    turn too (an animated one turns on each game's clock), unless turns is False (a plant's sway). places False (or a
    node in skip_places): only how many bodies and which are in the world. tolerance: how far apart a body may lie."""
    a, b = a or [], b or []
    if len(a) != len(b):
        return f"{len(a)} bodies vs {len(b)}"
    def turned(x, y):
        return turns and x["motion"] in DYNAMIC_MOTIONS and y["motion"] in DYNAMIC_MOTIONS and not same_turn(x["rotation"], y["rotation"], turn)
    different = []
    for x, y in zip(a, b):
        if not places or x["node"] in skip_places:
            if x["in_world"] != y["in_world"]:
                different.append(f"{x['node']}: {'in' if x['in_world'] else 'out of'} world vs {'in' if y['in_world'] else 'out of'} world")
        elif x["in_world"] != y["in_world"] or not near(x["position"], y["position"], tolerance) or turned(x, y):
            different.append(
                f"{x['node']}: {'in' if x['in_world'] else 'out of'} world at {show_value('position', x['position'])} vs "
                f"{'in' if y['in_world'] else 'out of'} world at {show_value('position', y['position'])}"
                + (", turned differently" if turned(x, y) else ""))
    return "; ".join(different[:4])


def unmoved(ref):
    """A simulated reference no game moved this session: world_state reads 'moved' False (our physics never wrote to
    it nor holds its track in this game). A row without the reading counts as moved. Any dynamic body makes it
    simulated: a hanging chain's first body is its fixed root (the plant C9FE7's b_Neck)."""
    dynamic = any(body.get("motion") in DYNAMIC_MOTIONS for body in ref.get("collision") or [])
    return dynamic and ref.get("moved") is False


def reference_differences(host, guest, chests_open=False):
    """Where the guest's reference differs from the host's: {field: 'host value vs guest value'} (compare_reference)."""
    return compare_reference(host, guest, chests_open=chests_open)[0]


def host_change(name, before, now):
    # An unrelated change flag or idle animation cannot prove the console action worked.
    field = {"disable": "flags", "enable": "flags", "move": "position", "rotate": "rotation",
             "open": "open_state", "add items": "items", "own": "owner"}.get(name, name)
    if name in ("disable", "enable"):
        changed = bool((before["flags"] ^ now["flags"]) & FORM_DISABLED)
    elif name == "open":
        changed = now.get("open_state") == DOOR_OPEN  # not while it still swings
    else:
        changed = field in reference_differences(before, now, chests_open=True)
    return {} if changed else {"test": f"host {field} unchanged at {now.get(field)}"}


def restored_fields(before, row):
    # The host's own chest before and after: every item counts, open or not.
    return {k: v for k, v in reference_differences(before, row, chests_open=True).items() if k != "changes"}


def compare_reference(host, guest, host_again=(), guest_again=(), chests_open=False):
    """({field: 'host value vs guest value'}, why other differences were let pass). host_again, guest_again: the
    reference sampled again in each game, to skip what animates on its own. chests_open: a guest has a chest's menu
    open, so every chest's items are compared."""
    # Deleted in both games (a placed item taken into an inventory): the owner a theft stamps (40533), its record
    # (kItemExtraData 0x400, synced_changes) and the disabled bit, set on the taker's game only, are not seen.
    if both_deleted(host, guest):
        host, guest = ({**ref, "owner": None, "flags": ref["flags"] & ~FORM_DISABLED} for ref in (host, guest))
    again = [[ref.get("pose") or {} for ref in samples or ()] for samples in (host_again, guest_again)]
    exact = field_differences(host, guest, again)
    # A closed ordinary chest shows a guest its contents only through its menu, which reads the host's list; its
    # prompt says "Empty" by its own copy: only empty or not is compared.
    closed = not chests_open and closed_container(host) and closed_container(guest)
    settled, at_rest = unmoved(host) and unmoved(guest), rested(host, guest)
    if not exact or not (closed or settled or at_rest):
        return exact, []
    fields = field_differences(host, guest, again, closed, settled, at_rest)
    passed = exact.keys() - fields.keys()
    return fields, (["closed chest, other items"] if "items" in passed else []) + (
        [f"{'unmoved' if settled else 'both asleep'}, {body_gap(host, guest)}"] if passed - {"items", "changes"} else [])


def both_deleted(host, guest):
    return (host.get("flags") or 0) & (guest.get("flags") or 0) & FORM_DELETED


def rightly_gone(host, guest):
    """Gone from both games by right, so where it lay is no difference: an item a player took (the host's NotifyTaken,
    "taken_by"), or one a script disabled without deleting it (a trap's soul gem gives itself to the player)."""
    if host.get("has_3d") or guest.get("has_3d"):
        return False
    return bool("taken_by" in host and both_deleted(host, guest)) or (
        FORM_TYPE_NAMES.get(host.get("type")) in LOOSE_ITEM_TYPES
        and all((ref.get("flags") or 0) & (FORM_DISABLED | FORM_DELETED) == FORM_DISABLED for ref in (host, guest)))


def field_differences(host, guest, again=((), ()), closed=False, settled=False, at_rest=False):
    """{field: 'host value vs guest value'}. closed: a chest is only compared as empty or not. settled: neither game
    moved the body, so it is compared for being there and lying within UNMOVED_TOLERANCE, not for its turn or its nodes'
    pose. at_rest: asleep on both games, a body may turn REST_TURN apart."""
    differences = {}
    loose = simulated(host) and simulated(guest)
    placeless = rightly_gone(host, guest) or host.get("id") in FALLS_FOR_EVER
    kind, base = FORM_TYPE_NAMES.get(host.get("type")), host.get("base")
    for field in WORLD_FIELDS:
        a, b = host.get(field), guest.get(field)
        if placeless and field in PLACE_FIELDS:
            continue
        if field == "pose":
            # Each game's own: a plant's sway, a tree's in the wind and a cairn banner's loop
            # (docs/re/systems/scenery-animation.md), an explosion's debris, and the model's own loops of a reference
            # untouched in both games and without a graph. Their places, flags and bodies are compared.
            if settled or kind in ("FLOR", "TREE", "EXPL") or (kind == "MSTT" and base in LOOPING_BANNER_BASES) \
                    or not any(ref.get(k) for ref in (host, guest) for k in ("changes", "graph")):
                continue
            if text := pose_difference(a, b, *again, turn=REST_TURN if at_rest else None,
                                       tolerance=BODY_TOLERANCE if loose else NODE_TOLERANCE):  # on its body
                differences[field] = text + awake_states(host, guest)
            continue
        if field == "collision":
            # An explosion's debris bodies fly on each game's own physics, as its pose does.
            if kind == "EXPL" or (settled and traps.same_hanging_mace(host, guest, BODY_TOLERANCE, MACE_TURN)):
                continue
            if text := collision_difference(
                    a, b, turns=kind != "FLOR" and not settled, places=not placeless,
                    skip_places=AMBIENT_LOOP_BODIES.get(base, frozenset()),
                    tolerance=UNMOVED_TOLERANCE if settled else BODY_TOLERANCE,
                    turn=REST_TURN if at_rest else BODY_TURN_TOLERANCE):
                differences[field] = text + awake_states(host, guest)
            continue
        # A physics object's turn is its bodies' (collision, as quaternions): its angles flip near a pitch of 90°.
        if field == "rotation" and loose:
            continue
        if field == "lock":  # no lock reads as unlocked at level 0, as the lock row does
            a, b = (v or UNLOCKED for v in (a, b))
        if field == "flags" and a is not None and b is not None:
            # An activator reference's 0x100 has no reader: a reference's GetMustUpdate asks its base (0x1402fa0a0), and
            # the record meanings of bit 8 are a door's, a static's and a light's.
            ignored = FORM_NOT_SYNCED | (REFR_BIT_8 if kind == "ACTI" else 0)
            a, b = a & ~ignored, b & ~ignored
        if field == "items" and closed:
            shown = [any(count > 0 for count in (value or {}).values()) for value in (a, b)]
            if shown[0] != shown[1]:
                differences[field] = " vs ".join("not empty" if full else "empty" for full in shown)
            continue
        if field == "changes":
            in_place = placeless or not {"position", "rotation"} & differences.keys()
            a, b = synced_changes(host, guest, closed, in_place)
        if field in WORLD_TOLERANCES and a is not None and b is not None:
            tolerance = WORLD_TOLERANCES[field]
            if field in ("position", "position_3d"):
                tolerance = UNMOVED_TOLERANCE if settled else BODY_TOLERANCE if loose else tolerance
            same = near(a, b, tolerance, angle=field == "rotation")
        else:
            same = a == b
        if same:
            continue
        if field in ("items", "graph"):
            a, b = a or {}, b or {}
            differences[field] = ", ".join(f"{key}: {a.get(key, 0)} vs {b.get(key, 0)}"
                                           for key in sorted(set(a) | set(b)) if a.get(key, 0) != b.get(key, 0))
        else:
            differences[field] = f"{show_value(field, a)} vs {show_value(field, b)}"
            if field in ("flags", "changes"):
                differences[field] += f" (bits {(a or 0) ^ (b or 0):#x})"
    return differences


def synced_changes(host, guest, closed, in_place):
    """Both references' change records without the bits that say nothing a player sees."""
    ignored = CHANGES_OWN
    # INVENTORY records deltas from each game's rolled base; the actual contents are compared as items.
    if closed or ("items" in host and "items" in guest and host["items"] == guest["items"]):
        ignored |= CHANGES_CONTENTS
    # A move record (MoveTo's, 56626) counts only where the place itself was compared apart.
    if in_place:
        ignored |= CHANGES_MOVED | CHANGES_HAVOK_MOVED
    if (host.get("lock") or UNLOCKED) == (guest.get("lock") or UNLOCKED):
        ignored |= CHANGES_LOCK
    # A form-flags record for a flag each game keeps itself (a look-at target): equal flags otherwise.
    if ((host.get("flags") or 0) ^ (guest.get("flags") or 0)) & ~FORM_NOT_SYNCED == 0:
        ignored |= CHANGES_FORM_FLAGS
    if both_deleted(host, guest):
        ignored |= CHANGES_ITEM_EXTRA
    # Moved by a call or by physics: either way its position is what a save keeps.
    return [(v | CHANGES_MOVED) & ~CHANGES_HAVOK_MOVED if v & CHANGES_HAVOK_MOVED else v or None
            for v in ((ref.get("changes") or 0) & ~ignored for ref in (host, guest))]


def closed_container(ref):
    """An ordinary placed container: not a body, not one a script created."""
    return FORM_TYPE_NAMES.get(ref.get("type")) == "CONT" and (ref.get("id") or 0) < CREATED_ID


def reference_label(ref, game=None):
    kind = FORM_TYPE_NAMES.get(ref["type"], ref["type"])
    if ref["id"] < CREATED_ID:
        return f"{ref['id']:X} ({kind} {ref['base']:X})"
    return f"created {kind} {ref['base']:X} at {show_value('position', ref['position'])} ({ref['id']:X} on {game})"


def held_node_view(ref, twin):
    """A dead player's drop (the hand's node as its 3D) read at its body, without what each game keeps itself
    (docs/re/systems/death-drops.md)."""
    def adopted(r):
        return (first_body(r) or {}).get("node", "").startswith("Weapon  (")
    if not adopted(ref) and not adopted(twin):
        return ref
    view = {key: value for key, value in ref.items() if key not in ("pose", "position_3d")}
    view["changes"] = (ref.get("changes") or 0) & ~CHANGES_ITEM_EXTRA
    if body := first_body(ref):
        view["position"] = body["position"]
    return view


def resting_place(ref):
    """Where a created item is: a held node's stale reference position gives way to its body."""
    body = first_body(ref) or {}
    return body["position"] if body.get("node", "").startswith("Weapon  (") else ref["position"]


UNLOCKED = {"level": 0, "locked": False}


def moving(ref):
    """A dynamic body of the reference is awake in this reading: still falling, rolling or swinging; or a door is
    opening or closing."""
    if (ref or {}).get("open_state") in DOOR_MOVING:
        return True
    return any(b.get("awake") and b.get("motion") in DYNAMIC_MOTIONS for b in (ref or {}).get("collision") or ())


def same_created(a, b):
    """Two games' created references for the same thing. The activator each game makes at every loaded cell's corner
    has a base each game creates, with its own id, so two such ACTIs pair by cell instead. Any other created base
    (an enchanted sword, a brewed potion) still pairs by base: a world row carries no name to tell two apart."""
    if own_created_activator(a) and own_created_activator(b):
        return a.get("cell") == b.get("cell")
    return a["base"] == b["base"]


def own_created_activator(ref):
    return ref["base"] >= CREATED_ID and FORM_TYPE_NAMES.get(ref.get("type")) == "ACTI"


class CreatedKey(int):
    """A created reference's id that another row of the same reading also carries: keyed with its base, so neither is
    lost (created ids are each game's own and may be reused)."""

    def __new__(cls, ref):
        key = super().__new__(cls, ref["id"])
        key.base = ref["base"]
        return key

    def __eq__(self, other):
        return isinstance(other, CreatedKey) and (int(self), self.base) == (int(other), other.base)

    def __hash__(self):
        return hash((int(self), self.base))


def persistent_static(ref):
    """A drawn placed static under the created exterior cell at (0, 0), found only by form id."""
    parent = ref.get("parent")
    return (ref.get("attached") is False and ref["id"] < CREATED_ID and ref.get("has_3d") is True
            and FORM_TYPE_NAMES.get(ref.get("type")) == "STAT" and ref["cell"] >= CREATED_ID
            and isinstance(parent, dict) and parent.get("interior") is False and parent.get("grid") == [0, 0])


class Row(NamedTuple):
    """One reference both games' worlds hold, or one of them: its differences, whether its bodies are awake (on the
    host, on the guest), and why other differences were let pass."""
    label: str
    fields: dict
    awake: tuple = (False, False)
    loosened: tuple = ()
    far_apart: bool = False  # its two places, by more than a body still moving explains
    turned_only: bool = False  # each of its bodies lies in the same place in both games
    place: tuple = ()  # a loose item's, in the host's game


def far_apart(host, guest):
    return not near(*(ref.get("position_3d") or ref["position"] for ref in (host, guest)), POSITION_TOLERANCE)


def turned_only(host, guest, fields):
    """It and each of its bodies lie where the other game's do. The nodes of a turned body lie elsewhere too, so a pose
    says no more."""
    return (bool(host.get("collision")) and not fields.keys() & {"position", "position_3d", "open_state"}
            and not collision_difference(host["collision"], guest.get("collision"), turns=False))


def world_differences(*worlds, **options):
    """Where the guest's world differs from the host's: {reference: {field: 'host vs guest'}} (world_rows)."""
    return differing(world_rows(*worlds, **options))


def differing(rows):
    return {row.label: row.fields for row in rows if row.fields}


def world_rows(host, guest, host_again=(), guest_again=(), chests_open=False):
    """A Row for each reference. One a game lacks differs in "present"; created references pair up by base and
    position (their ids differ per game). host_again, guest_again: each game sampled again, so what animates on its
    own is skipped."""
    # Scenery is left out: a placed one if either game reads it so, a created one by its own fields (created ids are
    # each game's own).
    left_out = {i for world in (host, guest) for i, r in world.items() if i < CREATED_ID and scenery(r)}
    host = {i: r for i, r in host.items() if i not in left_out and not (i >= CREATED_ID and scenery(r))}
    guest = {i: r for i, r in guest.items() if i not in left_out and not (i >= CREATED_ID and scenery(r))}
    rows = []
    for ref_id, ref in host.items():
        if ref_id >= CREATED_ID:
            continue
        other = guest.get(ref_id)
        if other is None:
            rows.append(Row(reference_label(ref), {"present": "host only"}))
            continue
        fields, loosened = compare_reference(ref, other, [again[ref_id] for again in host_again if ref_id in again],
                                             [again[ref_id] for again in guest_again if ref_id in again], chests_open)
        # A plain save can record an encounter zone only on the static under the persistent cell.
        if "cell" in fields and persistent_static(ref) != persistent_static(other):
            wall, original = (ref, other) if persistent_static(ref) else (other, ref)
            if fields.keys() == {"cell"} or (fields.keys() == {"cell", "changes"}
                    and wall.get("changes") == CHANGES_ENCOUNTER_ZONE and not original.get("changes")):
                continue
        rows.append(Row(reference_label(ref), fields, (moving(ref), moving(other)), loosened, far_apart(ref, other),
                        turned_only(ref, other, fields),
                        ref["position"] if loose_object(ref) and loose_object(other) else ()))
    rows += [Row(reference_label(ref), {"present": "client only"}) for ref_id, ref in guest.items()
             if ref_id < CREATED_ID and ref_id not in host]
    # A created reference deleted is gone (the engine frees it): only a living one is compared. A cast's projectiles
    # and hazards are each game's own, as the cast is (HostEngine's ReadCreate sends a hazard placed by a script, not one
    # a spell places).
    def alive_created(world):
        return [r for r in world.values() if r["id"] >= CREATED_ID and not (r.get("flags") or 0) & FORM_DELETED
                and FORM_TYPE_NAMES.get(r["type"]) not in ("PROJ", "HAZD")]
    unpaired = alive_created(guest)
    for ref in alive_created(host):
        label = reference_label(ref, "host")
        twin = next((r for r in unpaired if same_created(ref, r) and near(resting_place(r), resting_place(ref), 2.0)), None)
        if twin is None:
            rows.append(Row(label, {"present": "host only"}))
            continue
        unpaired.remove(twin)
        if own_created_activator(twin) and own_created_activator(ref):
            twin = dict(twin, base=ref["base"])  # each game's own created base (same_created)
        fields, loosened = compare_reference(held_node_view(ref, twin), held_node_view(twin, ref))
        rows.append(Row(label, fields, (moving(ref), moving(twin)), loosened, far_apart(ref, twin),
                        turned_only(ref, twin, fields)))
    return rows + [Row(reference_label(ref, "client"), {"present": "client only"}) for ref in unpaired]


def world_pairs(differences):
    return {(label, field) for label, fields in differences.items() for field in fields}


def loose_items_apart(pairs):
    """The loose items of world_pairs that lie elsewhere in one game, or in one game only: an item is picked where its
    body lies. A label names its reference's type (reference_label)."""
    return {label for label, field in pairs if field in ("position", "position_3d", "collision", "present")
                   and LOOSE_ITEM_TYPES & set(re.findall(r"[A-Z]{4}", label))}


def loose_items(host, guest):
    """The loose items lying in both worlds with a body: {id: label}."""
    return {i: reference_label(row) for i, row in sorted(host.items())
            if i in guest and loose_object(row) and loose_object(guest[i])}


def lost_items(items, host, guest):
    """Those of loose_items without 3D in both games now, which no comparison of the two shows. Not one rightly_gone, nor
    one whose cell is no longer loaded."""
    return [label for i, label in items.items() if i in host and i in guest
            and not (host[i]["has_3d"] or guest[i]["has_3d"] or rightly_gone(host[i], guest[i]))]


def describe_world_differences(differences, limit=None):
    """One line per reference: 'label: field host vs guest; ...'."""
    return [f"{label}: " + "; ".join(f"{field} {text}" for field, text in fields.items())
            for label, fields in list(differences.items())[:limit]]


def first_body(ref):
    """A reference's first physics body as world_state reads it, or None."""
    bodies = (ref or {}).get("collision") or []
    return bodies[0] if bodies else None


def turn_between(a, b):
    """The angle between two quaternions (x, y, z, w), in radians (q and -q are one rotation)."""
    return 2 * math.acos(min(1.0, abs(sum(x * y for x, y in zip(a, b)))))


def same_turn(a, b, tolerance=0.01):
    return turn_between(a, b) <= tolerance


def body_gap(host, guest):
    """How far apart a body's parts lie and turn, at worst."""
    parts = list(zip(host["collision"], guest["collision"]))
    return (f"{max(math.dist(a['position'], b['position']) for a, b in parts):.1f} units and "
            f"{math.degrees(max(turn_between(a['rotation'], b['rotation']) for a, b in parts)):.0f}° apart")


def flatten(tree, prefix=""):
    if isinstance(tree, dict):
        out = {}
        for key, value in tree.items():
            out.update(flatten(value, f"{prefix}{key}."))
        return out
    return {prefix[:-1]: tree}


def head_track_differs(owner, copy):
    """ai_state.head_track on two games. "unread" (ai.head_track_shut says why) compares with anything. Two
    targets are slot 2 and the slot 0 it alternates with, and each game decides alone whether it does (its own player, its
    own voice timer): one target then agrees with either."""
    if "unread" in (owner, copy):
        return False
    owner, copy = owner or [], copy or []
    if 1 in (len(owner), len(copy)):
        return not set(owner) & set(copy)
    return owner != copy


def head_track_one_sided(worlds):
    """The actors one game reads a head target for and the other does not: not a difference, but no comparison either."""
    copies = {game: {s["mod"]["session_id"]: s for s in world.values() if s.get("role") == "copy" and s["mod"]["session_id"] >= 0}
              for game, world in worlds.items()}
    lines = []
    for game, world in worlds.items():
        other = "client" if game == "host" else "host"
        for form, owned in world.items():
            copy = copies.get(other, {}).get((owned.get("mod") or {}).get("session_id")) if owned.get("role") == "own" else None
            sides = [(owned, game), (copy, other)] if copy else []
            shut = [(s.get("ai") or {}).get("head_track_shut") for s, _ in sides]
            if sides and bool(shut[0]) != bool(shut[1]):
                unread = shut[0] or shut[1]
                lines.append(f"{describe_actor(owned, form, game)} unread on {sides[0][1] if shut[0] else sides[1][1]} ({unread})")
    return lines


def compare_field(field, owner, copy, owner_snapshot):
    """Returns None when the copy agrees with the owner, else a short reason."""
    if field.startswith(("mod.", "ai.", "graph")) or field in ("role", "identity.template_base", "identity.temporary_base"):
        return None  # bookkeeping (Local vs Remote) and AI (owner only) differ by design; the live
                     # graph changes every frame (compared over time by `coop_test.py graph`)
    if field == "ai_state.combat":
        # A discrete state (0 none, 1 combat, 2 searching) that Papyrus, conditions and the compass read (38556,
        # 41240; combat-targets.md): exact, not a value within VALUE_TOLERANCE.
        return None if owner == copy else f"{owner} vs {copy}"
    if field == "ai_state.combat_target":
        return None  # each game's own form id for the target (a player is 14 on its own game): copy-in-owners-combat
    if field == "ai_state.head_track":
        return "differs" if head_track_differs(owner, copy) else None
    if field == "ai_state.package" and (owner or 0) >= 0xFF000000:
        return None  # a package the engine made has no id the other game shares: the copy holds do-nothing
    if field == "effects":
        return None  # copies never hold effects (their owner applies them); what shows is "visuals"
    if field == "state.knock":
        return None  # each game's ragdoll is its own physics: a knocked copy lies and gets up on its own frames
    if field in ("state.deferred_kill", "state.kill_queued"):
        return None  # a living copy is always in deferred kill (it dies by its owner's death action)
    if field == "visuals":
        missing, extra = set(owner or []) - set(copy or []), set(copy or []) - set(owner or [])
        if not missing and not extra:
            return None
        return " ".join(filter(None, [missing and "copy lacks " + ",".join(f"{v:08X}" for v in sorted(missing)),
                                      extra and "copy also shows " + ",".join(f"{v:08X}" for v in sorted(extra))]))
    if field == "identity.base" and (owner_snapshot["player"] or owner_snapshot["identity"]["temporary_base"]):
        return None  # players and leveled spawns are rebuilt on a new base: name and race are compared
    if field == "identity.name" and isinstance(owner, str) and isinstance(copy, str):
        return None if owner.lower() == copy.lower() else "differs"  # native BSFixedString equality
    if field.startswith("ragdoll."):
        return None  # each game's physics, shown (`look`); how bodies move over time is RagdollTrace's
    if field.startswith("pose."):
        if field in ("pose.floor", "pose.skipped") or owner is None or copy is None:
            return None  # what it stands on and what the ray passed, or no reading (no 3D, no floor found)
        gap = abs(owner - copy)
        return None if gap <= STANCE_TOLERANCE else f"{gap:.0f} units apart (how its body stands)"
    if field == "placement.position":
        gap = distance(owner, copy)
        return None if gap <= POSITION_TOLERANCE else f"{gap:.0f} units apart"
    if field == "placement.rotation":
        gap = abs((owner[2] - copy[2] + math.pi) % (2 * math.pi) - math.pi)
        return None if gap <= ANGLE_TOLERANCE else f"facing differs by {math.degrees(gap):.0f} deg"
    if field == "equipment":
        missing, extra = set(owner) - set(copy), set(copy) - set(owner)
        if not missing and not extra:
            return None
        return " ".join(filter(None, [missing and "copy lacks " + ",".join(f"{i:08X}" for i in sorted(missing)),
                                      extra and "copy also wears " + ",".join(f"{i:08X}" for i in sorted(extra))]))
    if isinstance(owner, (int, float)) and isinstance(copy, (int, float)) and not isinstance(owner, bool):
        return None if abs(owner - copy) <= VALUE_TOLERANCE else "differs"
    return None if owner == copy else "differs"


def active_states(hex_state, header=8):
    """The active states of `graph_state`'s reply (the first section of SaveState 63601): a set, empty for a graph with no
    machine out of its start state; None for no reply or bytes that do not parse, which is no reading."""
    try:
        data = bytes.fromhex(hex_state or "")
    except ValueError:
        return None
    if len(data) <= header:
        return None  # the actor's flags (or empty state) and no graph yet: no reading

    def take(size, offset, limit):
        if offset + size > limit:
            raise ValueError("past the end")
        return int.from_bytes(data[offset:offset + size], "little")

    def text(offset, limit):
        length = take(2, offset, limit)
        if offset + 2 + length > limit:
            raise ValueError("past the end")
        return data[offset + 2:offset + 2 + length].decode("latin-1"), offset + 2 + length

    states, at = set(), header
    try:
        while at < len(data):
            project, at = text(at, len(data))
            size = take(4, at, len(data))
            at += 4
            end = at + size
            if end > len(data):
                return None
            cursor = at + 4
            for _ in range(take(4, at, end)):
                machine, cursor = text(cursor, end)
                cursor += 4
                state, cursor = text(cursor, end)
                cursor += 8
                if cursor > end:
                    return None
                states.add(f"{project}/{machine}={state}")
            at = end
    except ValueError:
        return None
    return states


def graph_apart_line(apart, started):
    """The per-flow line of a GraphApart: '' if it read nothing."""
    if not apart.samples:
        return ""
    runs = apart.finish(time.time())
    if not runs:
        return f"{apart.samples} samples, no run of {apart.lasting:g} s"
    return f"{apart.samples} samples, " + "; ".join(
        f"{run['actor']:X} {run['seconds']} s{' until no longer read' if run.get('lost') else ''} at {run['at'] - started:.1f} "
        f"(owner only {run['owner_only']}, copy only {run['copy_only']})"
        for run in runs)


# How often the watch looks again at who is loaded and alive: a graph that stops updating is read this long more.
GRAPH_PAIRS_REFRESH = 3.0


class GraphApart:
    """Owner against copy, both read live: the runs apart for `lasting` s or more. The action's GraphState would not do:
    it is the owner mid-transition (docs/re/systems/animation-replay-recovery.md, "Drift detector")."""

    def __init__(self, lasting=2.0, strict=False):
        self.lasting, self.samples, self.open, self.runs, self.strict = lasting, 0, {}, [], strict

    def observe(self, actor, owner, copy, now):
        """One reading of each game's active states; None for a graph not read: the run ends at its last reading apart, or
        with `strict` (an expect) stays open until a reading agrees: a missing reading is no agreement."""
        if owner is None or copy is None:
            if not self.strict:
                self.lose(actor)
            return
        self.samples += 1
        if owner == copy:
            self.close(actor, now)
        elif actor in self.open:
            self.open[actor]["last"] = now
        else:
            self.open[actor] = {"at": now, "last": now, "owner_only": sorted(owner - copy), "copy_only": sorted(copy - owner)}

    def keep_only(self, actors):
        """Actors no longer read (unloaded, dead: a graph nothing updates) end at their last reading apart."""
        for actor in set(self.open) - set(actors):
            self.lose(actor)

    def lose(self, actor):
        """Up to GRAPH_PAIRS_REFRESH of its end can be a graph that stopped: only what that cannot explain counts."""
        if run := self.open.get(actor):
            if run["last"] - run["at"] >= self.lasting + GRAPH_PAIRS_REFRESH:
                self.close(actor, run["last"], lost=True)
            else:
                del self.open[actor]

    def close(self, actor, now, lost=False):
        if (run := self.open.pop(actor, None)) and now - run["at"] >= self.lasting:
            self.runs.append({"actor": actor, "at": run["at"], "seconds": round(now - run["at"], 1), "owner_only": run["owner_only"][:6],
                              "copy_only": run["copy_only"][:6], **({"lost": True} if lost else {})})

    def finish(self, now):
        for actor in list(self.open):
            self.close(actor, now)
        return self.runs


def index_copies(worlds):
    """ActorIndex publishes a subject and a life per actor. Form numbers are local to each game."""
    copies, problems = {}, []
    for game, world in worlds.items():
        seen = {}
        copies[game] = {}
        for form, actor in world.items():
            subject = actor["mod"]["session_id"]
            if subject <= 0:
                if actor["role"] == "copy":
                    who = describe_actor(actor, form, game)
                    problems.append((f"{who} unlinked", f"{who}: copy without a party subject"))
                continue
            if subject in seen:
                who = describe_actor(actor, form, game)
                problems.append((f"{who} duplicate", f"{who}: duplicate subject on {game}, also {int(seen[subject]):08X}"))
            else:
                seen[subject] = form
            if actor["role"] == "copy":
                copies[game][subject] = form, actor
    return copies, problems


def actor_world(game, status):
    """The live snapshot has an entry for the local player even in an empty room."""
    world = status.get("world") if isinstance(status, dict) else None
    if not isinstance(world, dict) or "20" not in world:
        raise Missing(f"{game} has no local player in the world reading")
    for form, actor in world.items():
        if not isinstance(actor, dict) or actor.get("role") not in ("own", "copy"):
            raise Missing(f"{game} actor {form} has no readable role")
        link = actor.get("mod")
        if (not isinstance(link, dict) or type(link.get("session_id")) is not int or type(link.get("life")) is not int
                or type(actor.get("player")) is not bool or not isinstance(actor.get("identity"), dict)):
            raise Missing(f"{game} actor {form} has incomplete identity or subject and life")
        placement = actor.get("placement")
        for key in ("position", "rotation"):
            vector = placement.get(key) if isinstance(placement, dict) else None
            if (not isinstance(vector, list) or len(vector) != 3
                    or any(type(n) not in (float, int) or not math.isfinite(n) for n in vector)):
                raise Missing(f"{game} actor {form} has invalid {key}: {vector!r}")
    return world


def body_problems(snapshot, bones=True):
    """What looks wrong with a player's body as a person would see it (harness `pose`): floating or sunk feet, a
    skeleton lifted off its feet, or lying while it should stand. Nothing for NPCs, the dead, the knocked down,
    the seated, riders and swimmers. `bones` False: its 3D was not drawn when read, so its skeleton is its last drawn
    pose, which nobody sees (a copy knocked down out of the host's view read as lying after it stood)."""
    pose, state, placement = snapshot.get("pose"), snapshot.get("state") or {}, snapshot.get("placement") or {}
    water = (snapshot.get("mod") or {}).get("water") or {}
    if not snapshot.get("player") or not pose or state.get("dead") or state.get("knock") or state.get("sit_sleep"):
        return []
    if placement.get("riding") or placement.get("getting_on_off") or water.get("swimming"):
        return []
    problems = []
    if pose["floor_gap"] > FLOAT_TOLERANCE:
        problems.append(f"body: floats {pose['floor_gap']:.0f} units above the floor (passed {pose.get('skipped')})")
    elif pose["floor_gap"] < -FLOAT_TOLERANCE:
        problems.append(f"body: sunk {-pose['floor_gap']:.0f} units into the floor")
    if not bones:
        return problems
    pelvis = pose["pelvis"] - pose["floor_gap"]  # above its own feet
    if pelvis > RAISED_PELVIS:
        problems.append(f"body: skeleton lifted off its feet (pelvis {pelvis:.0f} above them, ~71 standing)")
    elif pelvis < LOW_PELVIS and not state.get("sneaking"):
        problems.append(f"body: lies or kneels while it should stand (pelvis {pelvis:.0f} above its feet)")
    return problems


def problem_kind(problem):
    """A problem's words without its measurements: the same problem in every sample of a desync check."""
    return re.sub(r"[-+]?\d+(\.\d+)?", "#", problem)


def body_report(snapshot):
    """One line on how an actor's body looks (harness `pose`)."""
    pose, state = snapshot.get("pose"), snapshot.get("state") or {}
    if not pose:
        return "no body reading (no 3D, no floor under it, or not a humanoid skeleton)"
    how = ", ".join(filter(None, ["dead" if state.get("dead") else "", f"knock {state['knock']}" if state.get("knock") else "",
                                  "sneaking" if state.get("sneaking") else "", f"seated {state['sit_sleep']}" if state.get("sit_sleep") else ""]))
    line = (f"feet {pose['floor_gap']:+.0f} from the floor, pelvis {pose['pelvis']:.0f}, head {pose['head']:.0f} above it"
            + (f" ({how})" if how else ""))
    if (ragdoll := snapshot.get("ragdoll")) and ragdoll.get("awake"):
        line += f", {ragdoll['awake']} of {ragdoll['bodies']} ragdoll bodies awake (fastest {ragdoll['fastest']:.0f} units/s)"
    problems = body_problems(snapshot)
    return line + ("; " + "; ".join(p.removeprefix("body: ") for p in problems).upper() if problems else "")


def describe_actor(snapshot, form_id, game):
    name = snapshot["identity"].get("name") or ("player" if snapshot["player"] else "?")
    return f"{name} [{game} {int(form_id):08X}, sid {snapshot['mod']['session_id']}]"


def on_trail(field, copy, owner, trail):
    """The copy stands or faces as its owner did a moment ago."""
    return field in ("placement.position", "placement.rotation") and any(
        compare_field(field, point[field.removeprefix("placement.")], copy, owner) is None for point in trail)


def owner_placements(worlds):
    """{(game, session id): placement} of each game's own actors, for a trail."""
    return {(game, owned["mod"]["session_id"]): owned["placement"]
            for game, world in worlds.items() for owned in world.values() if owned["role"] == "own"}


# How far back a copy may trail its owner's path (walkers 45-90 units behind, about half a second).
TRAIL_WINDOW = 0.5


def add_to_trails(trails, worlds, now, window=TRAIL_WINDOW):
    """Each owner's placement at `now` onto its trail, dropping points older than `window` seconds; returns
    {key: placements} for compare_actors. A copy is accepted up to window x speed + the tolerance behind."""
    for key, placement in owner_placements(worlds).items():
        trails.setdefault(key, []).append((now, placement))
    for key in trails:
        trails[key] = [(t, p) for t, p in trails[key] if now - t <= window]
    return {key: [p for _, p in points] for key, points in trails.items()}


def compare_actors(worlds, trails=None):
    """Compare already sampled actor worlds, without I/O or waits. `trails`: {(owner's game, session id): placements}
    of the owner earlier in the window; a copy that close to one is behind its owner (interpolation), not apart."""
    copies, problems = index_copies(worlds)
    paired = {game: set() for game in worlds}
    for game, world in worlds.items():
        other = "client" if game == "host" else "host"
        if "20" in world and (world["20"]["role"] != "own" or not world["20"]["player"]):
            problems.append((f"{game} local player", f"{game} does not own its player"))
        for form_id, owned in world.items():
            if owned["role"] != "own":
                continue
            who = describe_actor(owned, form_id, game)
            for problem in body_problems(owned):
                problems.append((f"{who} {problem_kind(problem)}", f"{who} (owned by {game}): {problem}"))
            sid = owned["mod"]["session_id"]
            if sid <= 0:
                problems.append((f"{who} unlinked", f"{who}: present on {game} but missing a party subject"))
                continue
            if sid not in copies[other]:
                problems.append((f"{who} missing", f"{who}: owned by {game}, but {other} has no copy"))
                continue
            copy_id, copy = copies[other][sid]
            paired[other].add(sid)
            life, other_life = owned["mod"]["life"], copy["mod"]["life"]
            if life <= 0 or other_life != life:
                problems.append((f"{who} life", f"{who}: owner life {life}, {other} copy life {other_life}"))
                continue
            for problem in body_problems(copy, bones=drawn(copy)):
                problems.append((f"{who} copy {problem_kind(problem)}", f"{who}: {other}'s copy {int(copy_id):08X} {problem}"))
            mine, theirs = flatten(owned), flatten(copy)
            for field in sorted(set(mine) | set(theirs)):
                # A culled actor's NiNode bones are its last drawn pose, not its current graph's
                # output (native camera control: head88 ->124, same JumpLand). Never use that
                # cache to diagnose replay. Visible poses and every other actor field still compare.
                # A player's own game reads its body as it stands; its copy is culled like any actor.
                if field.startswith("pose.") and not (drawn(copy) and (owned["player"] or drawn(owned))):
                    continue
                # Noise on a guest's copy is that game's own timer: a player's copy holds none (37711's hook), and an
                # NPC copy counts its replayed noise down on its own clock (CountDownNoise). Its one reader, 37774, runs
                # there only for the guest's head tracking; what the NPC looks at, its hostility and the eye are
                # compared or judged on the host (docs/re/systems/stealth.md, A player's noise). A guest player's copy
                # on the host is strict: the host's NPCs detect it.
                if field == "state.noise" and other != "host":
                    continue
                # A pool's regen delay (+0x1C/+0x20/+0x24) counts down only in 38461, which 38785 runs only for a living
                # actor the engine updates (kProcessMe): it freezes otherwise (docs/re/systems/actor-values.md).
                if field.startswith("values.") and field.endswith("_regen.delay") and (
                        mine.get("state.dead") or owned["mod"].get("process_me") is False):
                    continue
                # The mod leaves a dead body's hands as they are: NeedsDraw (sync/copy/rules/Representation.cpp).
                if field in ("state.weapon_drawn", "state.weapon_state") and mine.get("state.dead"):
                    continue
                # An ordinary NPC copy's stamina delay is its own game's: only 38461 counts it down, for 38459, which no
                # copy runs, and 42350 flashes it for the player's controlling actor (a player or a mount: compared).
                if field == "values.stamina_regen.delay" and ordinary_npc(owned) and ordinary_npc(copy):
                    if not (is_reading(mine.get(field)) and is_reading(theirs.get(field))):
                        problems.append((f"{who} {field}",
                                         f"{who} {field}: {game} (owner) {mine.get(field)!r} vs {other} copy "
                                         f"{theirs.get(field)!r} - not a number"))
                    continue
                reason = compare_field(field, mine.get(field), theirs.get(field), owned)
                if reason and on_trail(field, theirs.get(field), owned, (trails or {}).get((game, sid), ())):
                    reason = None
                if reason:
                    problems.append((f"{who} {field}",
                                     f"{who} {field}: {game} (owner) {mine.get(field)!r} vs {other} copy "
                                     f"{theirs.get(field)!r} - {reason}"))
    for game, by_sid in copies.items():
        for sid, (form_id, copy) in by_sid.items():
            if sid not in paired[game]:
                who = describe_actor(copy, form_id, game)
                problems.append((f"{who} orphan", f"{who}: copy in {game} with no owner in the other game"))
    return problems


def ordinary_npc(row):
    """Neither a player nor a mount, as the row itself says (a missing answer is neither)."""
    return row.get("player") is False and (row.get("identity") or {}).get("mount") is False


def is_reading(value):
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


def is_close( a, b, tolerance=1.0):
    return a is not None and b is not None and abs(a - b) <= tolerance


def refused_replays(lines, since):
    """The copies' replayed actions their graph refused (CopyAnimation's line) at or after `since`:
    {(copy form id, event or action id): count}."""
    counts = collections.Counter()
    for line in lines:
        if (match := LOG_LINE.match(line)) and (refused := REFUSED_REPLAY.search(match.group(3))) \
                and log_time(match.group(1)) >= since:
            counts[(int(refused.group(1), 16), refused.group(3) or refused.group(2))] += 1
    return counts


def dialogue_differences(host, guest, end, grace=DIALOGUE_GRACE):
    """Where two games' conversation records (DialogueTrace entries, "t" in microseconds) disagree while both menus
    are on the same speaker, for longer than `grace` seconds: [(seconds after the first entry, field, host's,
    guest's)], the first moment of each lasting difference."""
    times = sorted({e["t"] for e in host + guest} | {end})
    def state(entries, at):
        current = {"menu": False}
        for entry in entries:
            if entry["t"] > at:
                break
            current = entry
        return current
    found, since = [], {}
    for at, until in zip(times, times[1:]):
        h, g = state(host, at), state(guest, at)
        together = h.get("menu") and g.get("menu") and h.get("speaker", -1) >= 0 and h.get("speaker") == g.get("speaker")
        for field in DIALOGUE_FIELDS:
            # What a list holds matters while players see it: a hidden one (the NPC answering) only by being hidden.
            seen = field == "shown" or (h.get("shown") and g.get("shown"))
            if not together or not seen or h.get(field) == g.get(field):
                since.pop(field, None)
                continue
            start = since.setdefault(field, [at, h.get(field), g.get(field), False])
            if until - start[0] > grace * 1e6 and not start[3]:
                start[3] = True
                found.append(((start[0] - times[0]) / 1e6, field, start[1], start[2]))
    return found


# A walk moves the feet against the body about as far as the body goes (ratio ~1, a run ~0.7); sliding with no
# animation moves them not at all, slow motion too little.
SLIDE_DISTANCE, SLIDE_RATIO = 100.0, 0.35


def drawn(actor):
    """Whether the actor's 3D was drawn when read, so its bones are its current pose: the 3D's kNotVisible
    (pose_visibility.drawn); kWasInFrustum (was_in_frustum) goes stale for an actor ProcessTracking skips."""
    seen = actor.get("mod", {}).get("pose_visibility", {})
    return seen.get("drawn", seen.get("was_in_frustum", True))


def unwatched_games(walked):
    """The games whose gait readouts never showed a drawn walk ({game: farthest units}): their check saw nothing."""
    return [game for game in ("host", "client") if walked.get(game, 0.0) < SLIDE_DISTANCE]


# A playthrough's verdict (docs/design/playthrough-flows.md): what a player would see fails a step, the rest is reported.
SEEN_RANGE = 3000.0  # units: an actor further than this from every player is out of the picture
VISIBLE_FIELDS = ("state.dead", "state.bleeding_out", "state.sit_sleep", "state.weapon_drawn", "state.hands", "equipment", "visuals",
                  "identity.name", "identity.race", "identity.base", "identity.female", "identity.weight",
                  "placement.position", "values.health")  # not identity.level: nothing shows it
VISIBLE_KINDS = ("missing", "orphan", "unlinked")  # one game shows an actor the other doesn't
ACTOR_ID = re.compile(r"\[(host|client) ([0-9A-F]{8}), sid -?\d+\]")


def classify_problem(key, distance=None):
    """A desync key from compare_actors ("Faendal [host 0001348C, sid 5] state.dead") as "visible" or "cosmetic":
    visible when a player would notice it and the actor is within SEEN_RANGE (`distance`, None when unknown)."""
    if distance is not None and distance > SEEN_RANGE:
        return "cosmetic"
    found = ACTOR_ID.search(key)
    what = key[found.end():].strip() if found else key
    if what in VISIBLE_KINDS or "body:" in what:  # a body floating, sunk or lying, the owner's or its copy's
        return "visible"
    return "visible" if what.startswith(VISIBLE_FIELDS) else "cosmetic"


def actor_of(key):
    """(game, form id) a desync key names (the owner's game, or the copy's for an orphan), or None."""
    found = ACTOR_ID.search(key)
    return (found.group(1), int(found.group(2), 16)) if found else None
