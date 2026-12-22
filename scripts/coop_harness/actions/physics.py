"""Actions for the co-op harness."""
import collections
from concurrent.futures import ThreadPoolExecutor
import contextlib
from itertools import chain
import json
import math
import time
from ..common import (
    BODY_TURN_TOLERANCE,
    BONE_APART,
    CREATED_ID,
    DOOR_CLOSING,
    DOOR_OPEN,
    DOOR_OPENING,
    DYNAMIC_MOTIONS,
    FORM_DELETED,
    FORM_DISABLED,
    FORM_TYPE_NAMES,
    IDLE_INTERVAL,
    IDLE_SAMPLES,
    INSTANCE,
    OBJECT_EVENTS,
    SCENERY_SCRIPTS,
    TRACES,
    WORLD_SETTLE,
    WORLD_WINDOW,
)
from ..checks import Missing, bodies, collisions
from ..checks.inventory import equals, point
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, observing, require_reading, sample, until
from ..comparisons import (
    CreatedKey,
    describe_world_differences,
    differing,
    first_body,
    near,
    persistent_static,
    reference_differences,
    world_differences,
    world_rows,
)
from ..utilities import log
from ..objects import FlightTrace


GAMES = tuple(INSTANCE.values())


@contextlib.contextmanager
def pressing(ctx, game, button):
    """The player holds a button until the block ends."""
    ctx.press(game, button)
    try:
        yield
    finally:
        with cleanup(ctx):
            ctx.release(game, button)


def engine_history(ctx, game, since):
    try:
        events, end = ctx.engine_events(game, since)
    except GameCrash:
        raise
    except (TestFailure, KeyError, TypeError, ValueError) as error:
        raise Inconclusive(f"[{game or 'host'}] engine events unavailable: {error}") from error
    if type(end) is not int or not isinstance(events, list):
        raise Inconclusive(f"[{game or 'host'}] unreadable engine event cursor")
    return events, end


def event_cursors(ctx):
    return {game: engine_history(ctx, game, 0)[1] for game in GAMES}


def events_since(ctx, game, since):
    # ScriptEvents keeps consecutive sequence numbers even when it evicts old entries.
    events, end = engine_history(ctx, game, since)
    if (type(since) is not int or len(events) != end - since
            or any(not isinstance(e, dict) or not e.get("kind") for e in events)):
        raise Inconclusive(f"[{game or 'host'}] incomplete engine events from {since} to {end}")
    return events


def player_position(ctx, game):
    with require_reading():
        return point(ctx.my_position(game), f"[{game or 'host'}] player position")


def place_before(ctx, game, target, gap, **options):
    try:
        return ctx.place_before(game, target, gap, **options)
    except GameCrash:
        raise
    except TestFailure as error:
        raise Inconclusive(f"[{game or 'host'}] blocked approach to {target}: {error}") from error


@contextlib.contextmanager
def record_bodies(ctx, name, refs, samples, *, filename="bodies.json", **metadata):
    """One reader for each draining buffer. Preserve partial recordings even when a start fails."""
    folder = TRACES / f"{time.strftime('%Y%m%d-%H%M%S')}-{name}"
    started, gaps = [], []

    def collect(game, **options):
        reply = ctx.game(game).rpc({"cmd": "body_trace", **options}, timeout=3 if "refs" in options else 10) or {}
        if not isinstance(reply, dict):
            gaps.append(f"[{game or 'host'}] unreadable body trace")
            return
        entries = reply.get("entries")
        if isinstance(entries, list) and "refs" not in options:
            samples[game].extend(entries)
        if (not reply.get("ok") or type(reply.get("dropped")) is not int or reply["dropped"] != 0
                or not isinstance(entries, list)):
            gaps.append(f"[{game or 'host'}] {reply.get('error', 'incomplete body trace')}, dropped {reply.get('dropped')}")

    def drain():
        for game in started:
            collect(game)

    try:
        for game, ids in refs.items():
            started.append(game)
            collect(game, refs=ids)
            if gaps:
                raise Inconclusive(gaps[0])
        yield folder, drain
    finally:
        for game in started:
            try:
                collect(game, stop=True)
            except Exception as error:
                gaps.append(f"[{game or 'host'}] cannot stop body trace: {error}")
                ctx.cleanup_errors.append(error)
        with cleanup(ctx):
            folder.mkdir(parents=True, exist_ok=True)
            data = dict(metadata, samples=samples) if metadata else samples
            (folder / filename).write_text(json.dumps(data))
        sample(ctx, name, dict(trace=str(folder / filename), gaps=gaps,
                               entries={g or "host": len(rows) for g, rows in samples.items()}))
    if gaps:
        raise Inconclusive(" | ".join(gaps))


def change_result(ctx, label, read, differences, seconds=3):
    """World changes report all failed fields and continue with the next change after restoration."""
    last, left, gap = None, {}, None
    deadline = time.monotonic() + seconds

    def settled():
        nonlocal last, left, gap
        try:
            row = read()
            found = differences(row)
        except (Inconclusive, Missing) as error:
            gap = str(error)
            return False
        if time.monotonic() > deadline:
            if not (left and found):
                gap = "late reading"
            return False
        last, left, gap = row, found, None
        return not left

    try:
        ctx.wait_for(label, settled, seconds)
    except (GameCrash, Inconclusive):
        raise
    except TestFailure as error:
        if str(error) != label and not str(error).startswith("Timed out after "):
            raise
        if gap or last is None:
            raise Inconclusive(f"{label}: {gap or 'no reading'}") from error
    finally:
        sample(ctx, label, last, [f"{k} {v}" for k, v in left.items()], gap=gap)
    return left


def ref_row(ctx, game, ref):
    row = ctx.world_state(game, [ref]).get(ref)
    if not row:
        raise Inconclusive(f"[{game or 'host'}] {ref:X} unavailable")
    return row


def door_state(ctx, game, ref, expected, reason):
    def compare(state):
        if type(state) is not int:
            raise Missing(f"no open state for {ref:X}")
        return {} if state == expected else {"open_state": f"{state}, expected {expected}"}

    label = f"[{game or 'host'}] {ref:X} {reason}"
    left = change_result(ctx, label, lambda: ref_row(ctx, game, ref).get("open_state"), compare)
    if left:
        raise Inconclusive(f"{label}: {left}")


def reopen(ctx, ref, name, differences):
    errors = []
    for game in GAMES:
        try:
            ctx.object_command(game, {"cmd": "door_open", "object": ref, "open": True, "snap": False})
        except GameCrash:
            raise
        except TestFailure as error:
            errors.append(str(error))
    for game in GAMES:
        try:
            door_state(ctx, game, ref, 1, f"reopened after {name}")
        except GameCrash:
            raise
        except TestFailure as error:
            errors.append(str(error))
    if not errors and (left := ctx.guest_matches(ref)):
        errors.append(describe_fields(left))
    if errors:
        differences["restore open"] = " | ".join(errors)


def describe_fields(fields):
    return "; ".join(f"{field} {text}" for field, text in fields.items())


# What a change must show on both games after it and after the undo, and how many times the host's player activated
# it there: that activation is the host's own input, which the guest's door never runs.
CHANGE_EVENTS = {"open": ((("open",), 1), (("open", "close"), 2))}


def own_activation_left_out(events):
    """The host's events less its own activations, each with the lock_changed straight after it: opening a door
    with lock data re-sets the lock, unchanged (form-state.md; 20261220-042804: activate, lock_changed, open)."""
    shared, after = [], False
    for kind in events:
        if kind != "activate" and not (after and kind == "lock_changed"):
            shared.append(kind)
        after = kind == "activate"
    return shared


def change_events(ctx, since, ref, name, expected=None):
    def read():
        return dict(host=ctx.object_events("", since[""], ref), guest=ctx.object_events("client", since["client"], ref))

    def compare(row):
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

    return change_result(ctx, f"[both] {ref:X} {name} events match", read, compare)


def undo_change(ctx, ref, before, undo, values, differences):
    # Only one undo. Repeating removeitem could debit the host twice.
    ctx.at_rest("", ref)
    for line in undo:
        ctx.console_on("", line.format(**values))
    left = change_result(ctx, f"[host] {ref:X} as before", lambda: ref_row(ctx, "", ref),
                         lambda row: restored_fields(before, row), 5)
    if left:
        differences["restore host"] = describe_fields(left)
    if left := ctx.guest_matches(ref):
        differences["put back"] = describe_fields(left)
        for line in undo:
            ctx.console_on("client", line.format(**values))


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


def compare_worlds(ctx, label):
    host, guest, *idle = ctx.sample_worlds()
    if not host or not guest:
        raise Inconclusive(f"{label}: missing world")
    differences = world_differences(host, guest, *idle)
    lines = describe_world_differences(differences)
    sample(ctx, label, dict(host=len(host), guest=len(guest), fields=differences), lines)
    return lines


def throw_while_walking(ctx, game, target, me, at):
    facing = math.degrees(math.atan2(at[0] - me[0], at[1] - me[1]))
    other = "" if game else "client"
    ctx.grab(game, target)
    ways = {facing + 180: "back", facing - 90: "strafe_left", facing + 90: "strafe_right"}
    way = ways[ctx.clear_way(game, list(ways), 250)]
    with pressing(ctx, game, way):
        until(ctx, f"[{game or 'host'}] carries it off ({way})", lambda: ctx.my_position(game),
              lambda pos: [] if math.dist(point(pos, "player")[:2], me[:2]) > 120 else [f"still within 120 of {me}"], 6)
        until(ctx, f"[{other or 'host'}] {target:X} follows the hold, held off here",
              lambda: dict(shown=ctx.body_of(other, target), held=ctx.body_of(game, target)),
              lambda row: bodies.follows_hold(row, DYNAMIC_MOTIONS), 5)
        ctx.tap(game, "activate")
        until(ctx, f"[{game or 'host'}] lets go of {target:X}", lambda: ctx.local_player(game).get("grabbed"),
              lambda held: equals(held, 0, "grabbed"), 3)
    # The thrower's game steers the others' bodies through the flight; its rest, sent one second after the body last
    # moved (ReadyPiles), ends that. So the fall comes first, as long as it takes, and then the rest.
    until(ctx, f"[{game or 'host'}] {target:X} lies still after the throw", lambda: ctx.body_of(game, target),
          bodies.asleep, 15)
    until(ctx, f"[{other or 'host'}] {target:X} is simulated again", lambda: ctx.body_of(other, target),
          lambda body: bodies.simulated(body, DYNAMIC_MOTIONS), 3)


def push_forward(ctx, game, target, start):
    with pressing(ctx, game, "forward"):
        for distance, seconds in ((10, 6), (40, 3)):
            until(ctx, f"[{game or 'host'}] pushes {target:X} past {distance}", lambda: ctx.body_of(game, target),
                  lambda body: bodies.displaced(body, start, distance), seconds)


def quiet_pair(ctx, target):
    since = None

    def read():
        nonlocal since
        try:
            pair = {game: ctx.body_of(game, target) for game in GAMES}
            for body in pair.values():
                bodies.position(body)
                bodies.asleep(body)
        except (Missing, Inconclusive):
            since = None
            raise
        now = time.monotonic()
        since = None if any(body["awake"] for body in pair.values()) else (since if since is not None else now)
        return dict(bodies=pair, seconds=0 if since is None else now - since)

    row = until(ctx, f"{target:X} rests in both games for 1.5 s", read,
                lambda r: [] if r["seconds"] >= 1.5 else [f"both asleep for {r['seconds']:.2f}s"], 30)
    return row["bodies"]


def ragdoll_read(ctx, game, actor):
    response = ctx.game(game).rpc({"cmd": "ragdoll", "actor": actor}) or {}
    if not isinstance(response, dict):
        raise Inconclusive(f"[{game or 'host'}] unreadable ragdoll reply")
    if not response.get("ok") or not isinstance(response.get("bodies"), list):
        raise Inconclusive(f"[{game or 'host'}] no ragdoll for {actor:X}: {response.get('error', 'no bodies')}")
    driver = response.get("driver") or {}
    return dict(parts=response["bodies"], driver={k: driver.get(k) for k in ("powered", "rigid_body", "tracks")})


def knock(ctx, game, actor):
    return (ctx.actor_snapshot(game, actor).get("state") or {}).get("knock")


def discard(ctx, game, ref):
    """Takes a created reference out of that game. The console deletes it in the game that typed the line alone."""
    for operation in ("disable", "markfordelete"):
        with cleanup(ctx):
            ctx.console_on(game, f"{ref:08X}.{operation}")


def dropping(ctx, ref, in_air):
    """Reads a dropped object on the host, waking it each second it sleeps `in_air`: a wake before its last setpos
    landed does nothing."""
    woken = time.monotonic()

    def read():
        nonlocal woken
        body = ctx.body_of("", ref)
        if body and body.get("awake") is False and in_air(body) and time.monotonic() > woken + 1:
            ctx.player_command("", {"cmd": "wake", "ref": ref})
            woken = time.monotonic()
        return body
    return read


def dead_flag(ctx, game, actor):
    """True, False or None when that game cannot say."""
    return (ctx.actor_snapshot(game, actor).get("state") or {}).get("dead")


def follow_fall(ctx, owner, actor, other, copy):
    history = collections.deque()
    last, compared = None, 0

    def read():
        nonlocal last, compared
        now = time.monotonic()
        down, shown = knock(ctx, owner, actor), knock(ctx, other, copy)
        if type(down) is not int or type(shown) is not int:
            raise Missing("lost knock state")
        while history and history[0][0] <= now - 0.6:
            history.popleft()
        if down:
            history.append((now, ctx.ragdoll_of(owner, actor)))
        if shown:
            lying = ctx.ragdoll_of(other, copy)
            for at, pose in history:
                if at >= now - 0.05:
                    break
                row = dict(age=now - at, owner=pose, copy=lying)
                try:
                    off = bodies.knockdown_pose(row)
                except Missing:
                    continue
                last = row
                compared += 1
                if not off:
                    break
        return dict(owner_knock=down, copy_knock=shown, pose=last, compared=compared)

    def pending(row):
        if not row["owner_knock"] and not row["copy_knock"]:
            return []  # Both up. The last comparison is final.
        if not row["pose"]:
            raise Missing("no overlapping knockdown poses")
        return bodies.knockdown_pose(row["pose"])

    ended = until(ctx, f"[{other or 'host'}] compare the copy during the fall", read, pending, 20)
    check(ctx, "copy lay as its owner did a moment earlier", ended["pose"], bodies.knockdown_pose)


def persistent_statics(ctx, game, world, other):
    """A plain save load can leave drawn walls under the world's persistent cell (Whiterun, 20261220-212027)."""
    missing = [i for i, ref in other.items() if i < CREATED_ID and i not in world and ref.get("has_3d")
               and FORM_TYPE_NAMES.get(ref["type"]) == "STAT"]
    if not missing:
        return {}
    found = ctx.world_state(game, missing, anywhere=True)
    return {i: ref for i, ref in found.items() if i in missing and persistent_static(ref)}


class PhysicsActions:
    def world_state(ctx, instance, ids=None, *, anywhere=False):
        """The references in that game's loaded cells (or only `ids`), actors aside (copies: `desync`): {id: fields}."""
        _game = ctx.game(instance)
        response = _game.rpc({"cmd": "world_state", "details": True, "scripts": list(SCENERY_SCRIPTS),
                              **({"ids": ids} if ids else {}), **({"anywhere": True} if anywhere and ids else {})},
                             timeout=20) or {}
        if not isinstance(response, dict):
            raise Inconclusive(f"[{instance or 'host'}] unreadable world_state reply")
        if not response.get("ok") or not isinstance(response.get("references"), list):
            raise Inconclusive(f"[{instance or 'host'}] world_state: {response.get('error', 'no references')}")
        refs = {}
        for row in response["references"]:
            if isinstance(row, dict) and row.get("actor"):
                continue
            with observing(f"[{instance or 'host'}] unreadable world reference"):
                bodies.reference(row)
            key = row["id"]
            if key in refs and key >= CREATED_ID and refs[key]["base"] != row["base"]:
                key = CreatedKey(row)  # a created id read twice: keep both rows
            refs[key] = row
        if not refs and not ids:
            raise Inconclusive(f"[{instance or 'host'}] empty world_state")
        return refs


    def sample_worlds(ctx, idle_samples=IDLE_SAMPLES):
        """Both games' worlds, and each again over a second: (host, guest, [host again], [guest again])."""
        with ThreadPoolExecutor(max_workers=2) as pool:
            def read_both():
                host_f = pool.submit(ctx.world_state, "")
                guest_f = pool.submit(ctx.world_state, "client")
                return host_f.result(), guest_f.result()
            host, guest = read_both()
            host_again, guest_again = [], []
            for _ in range(idle_samples):
                time.sleep(IDLE_INTERVAL)
                h, g = read_both()
                host_again.append(h)
                guest_again.append(g)
            return host, guest, host_again, guest_again


    def shared_world_rows(ctx, idle_samples=IDLE_SAMPLES):
        """world_rows over the cells both games have loaded (the exterior grids around two players differ)."""
        worlds = ctx.sample_worlds(idle_samples)
        cells = {r["cell"] for r in worlds[0].values()} & {r["cell"] for r in worlds[1].values()}
        if not cells:
            raise Inconclusive("no loaded cells in common for the world comparison")

        def cut(world):
            refs = {i: r for i, r in world.items() if r["cell"] in cells}
            if not refs:
                raise Inconclusive("empty shared world sample")
            return refs

        host, guest = cut(worlds[0]), cut(worlds[1])
        host.update(persistent_statics(ctx, "", worlds[0], guest))
        guest.update(persistent_statics(ctx, "client", worlds[1], host))
        # A chest the guest has open is compared item for item (it cannot say which, so all are).
        chests_open = "ContainerMenu" in ((ctx.game("client").read_status() or {}).get("menus") or [])
        return world_rows(host, guest, [cut(w) for w in worlds[2]], [cut(w) for w in worlds[3]], chests_open)


    def check_world(ctx, known=frozenset(), window=WORLD_WINDOW, settle=WORLD_SETTLE, host_moving=False, notes=None):
        """Compare shared cells. Ignore known fields and keep only differences lasting the full window. A body or node
        pose of a reference awake in either game says nothing about where it lies: it waits until the reference sleeps
        in both games, then is compared the same way. One still awake after `settle` seconds fails as still moving.
        host_moving (a scene Skyrim itself keeps in motion, asked for by the scenario): one still awake on the host
        then is noted instead; awake on the guest only, or asleep and apart, still fails.
        notes: takes what was left out and what the last reading compared loosely, each with the reason."""
        quick, readings, persistent, held, seen = None, [], None, {}, collections.defaultdict(list)
        not_compared, loosened = [], []

        def read(**options):
            rows = ctx.shared_world_rows(**options)
            loosened[:] = [f"{row.label} {', '.join(row.loosened)}" for row in rows if row.loosened]
            return differing(rows), {row.label: row.awake for row in rows}

        try:
            quick, awake = read(idle_samples=0)
            start = time.monotonic()
            streaks, held = bodies.settling(quick, known, awake, {}, start, first=True)
            while streaks or held:
                for ref in held:
                    seen[ref].append(awake.get(ref, (False, False)))
                current, awake = read()
                readings.append(current)
                now = time.monotonic()
                streaks, held = bodies.settling(current, known, awake, streaks, now, was_held=held)
                lasting = {key: text for key, (since, text) in streaks.items() if now > since + window}
                if held and now <= start + settle:
                    continue
                if held or len(lasting) == len(streaks):
                    for ref in held:
                        seen[ref].append(awake.get(ref, (False, False)))
                    persistent = collections.defaultdict(dict)
                    for (ref, field), (_, text) in streaks.items():
                        persistent[ref][field] = text
                    if host_moving:
                        not_compared = bodies.host_moving(held, seen)
                    moving = {ref: fields for ref, fields in held.items() if ref not in not_compared}
                    for ref, fields in bodies.still_moving(moving, seen, settle).items():
                        persistent[ref].update(fields)
                    persistent = dict(persistent)
                    return persistent
            persistent = {}
            return persistent
        finally:
            sample(ctx, "lasting shared world differences",
                   dict(quick=quick, readings=readings, known=sorted(known), persistent=persistent,
                        not_compared=not_compared, loosened=loosened,
                        held={ref: dict(fields=fields, awake=seen.get(ref)) for ref, fields in held.items()}),
                   describe_world_differences(persistent or {}))
            if notes is not None:
                for note in bodies.comparison_notes(not_compared, loosened):
                    log(note)
                    notes.append(note)

    def pick_reference(ctx, refs, type_name, nth=0, where=lambda r: True):
        """The nth reference of that base type the host shows (enabled, with 3D), lowest ids first."""
        type_id = next(i for i, name in FORM_TYPE_NAMES.items() if name == type_name)
        found = sorted(i for i, r in refs.items() if r["type"] == type_id and i < CREATED_ID and r["has_3d"]
                       and not r["flags"] & FORM_DISABLED and where(r))
        if len(found) <= nth:
            raise Inconclusive(f"no {type_name} #{nth} in the host's cell to change")
        return found[nth]


    def change_values(ctx, ref):
        z, angle = ref["position"][2], math.degrees(ref["rotation"][2]) % 360
        return {"z": f"{z:.2f}", "z_up": f"{z + 64:.2f}", "angle": f"{angle:.2f}", "turned": f"{(angle + 45) % 360:.2f}",
                "scale": f"{ref['scale']:.3f}", "level": (ref.get("lock") or {}).get("level", 0)}


    def at_rest(ctx, instance, ref, timeout=5):
        """Waits until the reference stops changing in that game (a door done swinging), as a player would before
        acting on it again."""
        last = None
        time.sleep(0.1)  # the console can run a frame later

        def read():
            nonlocal last
            previous, last = last, ctx.world_state(instance, [ref]).get(ref)
            return dict(previous=previous, current=last)

        def moving(row):
            if not row["previous"] or not row["current"]:
                raise Missing("need two reference readings")
            fields = reference_differences(row["previous"], row["current"])
            if row["current"].get("open_state") in (DOOR_OPENING, DOOR_CLOSING):
                fields["open_state"] = "still swinging"
            return [f"{k} {v}" for k, v in fields.items()]

        until(ctx, f"[{instance or 'host'}] {ref:X} at rest", read, moving, timeout, setup=True)


    def guest_matches(ctx, ref, timeout=3):
        def read():
            return dict(host=ref_row(ctx, "", ref), guest=ctx.world_state("client", [ref]).get(ref))

        def compare(row):
            if row["guest"] is None:
                return {"present": "host only"}
            return reference_differences(row["host"], row["guest"])

        return change_result(ctx, f"[guest] {ref:X} as the host's", read, compare, timeout)


    def object_events(ctx, instance, since, ref):
        """The object events since that number, by kind in order."""
        events = events_since(ctx, instance, since)
        return [e["kind"] for e in events if (e["kind"] in OBJECT_EVENTS and e.get("object") == ref)
                or (e["kind"] == "container_changed" and ref in (e.get("from"), e.get("to")))]


    def world_change_reaches_guest(ctx, name, pick, stage, change, undo, refs, during=None):
        """One host change, its ordered events, and restoration on both games. `during` reads more of the change
        before it is put back."""
        ref = ctx.pick_reference(refs, *pick)
        values = {"r": f"{ref:X}", **ctx.change_values(refs[ref])}
        differences = {}
        was_open = False
        try:
            try:
                for line in stage:
                    for game in GAMES:
                        ctx.console_on(game, line.format(**values))
                if name in ("lock", "open"):
                    for game in GAMES:
                        ctx.at_rest(game, ref)
                    original = ref_row(ctx, "", ref).get("open_state")
                    was_open = original in (1, 2)
                    if original is not None and original != 3:
                        for game in GAMES:
                            ctx.object_command(game, {"cmd": "door_open", "object": ref, "open": False})
                        door_state(ctx, "", ref, 3, f"closed before {name}")
                        if left := ctx.guest_matches(ref):
                            raise Inconclusive(f"[guest] {ref:X} did not close before {name}: {describe_fields(left)}")
                before = ref_row(ctx, "", ref)
                since = event_cursors(ctx)
            except GameCrash:
                raise
            except TestFailure as error:
                differences["stage"] = str(error)
                return differences

            try:
                changes = [change] if isinstance(change, str) else change
                for line in changes:
                    ctx.console_on("", line.format(**values))
                left = change_result(ctx, f"[host] {name}: {ref:X} changed", lambda: ref_row(ctx, "", ref),
                                     lambda row: host_change(name, before, row))
                if left:
                    differences.update(left)
                else:
                    differences.update(ctx.guest_matches(ref))
                    differences.update(change_events(ctx, since, ref, name, CHANGE_EVENTS.get(name, (None, None))[0]))
                    if during:
                        differences.update(during())
            except Inconclusive as error:
                differences["gap"] = str(error)
            finally:
                if undo:
                    with cleanup(ctx):
                        undo_change(ctx, ref, before, undo, values, differences)
                # Keep the undo's events in this window so they cannot enter the next change.
                with cleanup(ctx):
                    left = change_events(ctx, since, ref, "after restoration", CHANGE_EVENTS.get(name, (None, None))[1])
                    if left:
                        differences["restore events"] = left["events"]
            return differences
        finally:
            if was_open:
                with cleanup(ctx):
                    reopen(ctx, ref, name, differences)


    def settled(ctx, ref, still_for=1.0, timeout=30):
        """Waits until the host's physics object stays within half a unit and 0.005 rad of one spot for still_for
        seconds (HostEngine's rest rule)."""
        anchor = None
        since = None

        def read():
            nonlocal anchor, since
            try:
                obj = ref_row(ctx, "", ref)
            except Inconclusive:
                anchor = None
                raise
            now = time.monotonic()
            if (not anchor or not near(anchor["position"], obj["position"], 0.5)
                    or not near(anchor["rotation"], obj["rotation"], 0.005, angle=True)):
                anchor, since = dict(position=obj["position"], rotation=obj["rotation"]), now
            return dict(anchor=anchor, position=obj["position"], rotation=obj["rotation"], seconds=now - since)

        until(ctx, f"[host] {ref:X} comes to rest", read,
              lambda r: [] if r["seconds"] >= still_for else [f"still for {r['seconds']:.2f}s, expected {still_for}s"], timeout)


    def created_reaches_guest(ctx, refs, base):
        """Compare all created references after the new one settles. Remove only the newly staged objects."""
        before = {game: set(ctx.world_state(game)) for game in GAMES}
        ctx.console_on("", f"player.placeatme {base:X} 1")
        try:
            def created():
                return {i: r["base"] for i, r in ctx.world_state("").items() if i not in before[""]}

            new = until(ctx, "[host] the new object", created,
                        lambda ids: [] if base in ids.values() else [f"no new {base:X}"], 3, setup=True)
            for ref in new:
                ctx.settled(ref)
            made = [i for i in new if new[i] == base]

            def twins():
                host, guest = ctx.world_state(""), ctx.world_state("client")
                if any(ref not in host or host[ref]["flags"] & FORM_DELETED for ref in made):
                    raise Inconclusive("host lost the new object before comparison")
                fields = {k: describe_fields(v) for k, v in world_differences(host, guest).items() if k.startswith("created")}
                fresh = [i for i, r in guest.items() if i not in before["client"] and r["base"] == base
                         and not r["flags"] & FORM_DELETED]
                if len(fresh) != len(made):
                    fields["count"] = f"{len(made)} new on host vs {len(fresh)} on guest"
                return dict(host=made, guest=fresh, differences=fields)

            return change_result(ctx, "[guest] a twin of the host's new object", twins, lambda row: row["differences"])
        finally:
            for game in GAMES:
                with cleanup(ctx):
                    for ref in set(ctx.world_state(game)) - before[game]:
                        discard(ctx, game, ref)


    def body_of(ctx, instance, ref):
        return first_body(ctx.world_state(instance, [ref]).get(ref))


    def who_wakes(ctx, instance, refs, seconds=30.0):
        """Count wake transitions and rank callers when both Havok probes are available."""
        ids = [ctx.resolve(ref, instance) for ref in refs]
        woke, slept = collections.Counter(), collections.Counter()
        callers, through = collections.Counter(), collections.Counter()
        dropped, failed = 0, True

        def collect(reply):
            # Fold each drain immediately. A busy island can repeat the same long stack thousands of times.
            nonlocal dropped
            dropped += reply.get("dropped", 0)
            for event in reply["events"]:
                what = event["what"]
                if what in ("woke", "slept"):
                    counts = woke if what == "woke" else slept
                    counts[f"{event['ref']:X}"] += 1
                if "stack" in event:
                    callers[what, " < ".join(event["stack"])] += 1
                if body := event.get("through"):
                    through[f"{body['ref']:X} (base {body['base']:X}, motion {body['motion']})"] += 1

        try:
            started = ctx.player_command(instance, {"cmd": "activate_watch", "refs": ids})
            disabled = started.get("disabled_hooks", "")
            collect(started)
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                time.sleep(1.0)
                collect(ctx.player_command(instance, {"cmd": "activate_watch"}))
            failed = False
        finally:
            # The start reply can time out after sampling began. Keep the first failure if cleanup also fails.
            try:
                collect(ctx.player_command(instance, {"cmd": "activate_watch", "stop": True}))
            except Exception:
                if not failed:
                    raise
        result = {"woke": dict(woke), "slept": dict(slept), "dropped": dropped,
                  "hooks_left_out": len(disabled.split(",")) if disabled else 0}
        if not started.get("callers_available"):
            return {**result, "calls": None, "through": None, "callers": None,
                    "callers_error": "Havok caller probes 60849 and 61525 are unavailable"}
        return {**result, "calls": sum(callers.values()), "through": dict(through),
                "callers": [{"what": what, "count": count, "stack": stack} for (what, stack), count in callers.most_common(8)]}


    def resting_clutter_on_both(ctx, refs, guest_refs):
        """A filter for clutter both games have, one body, in the physics world, at rest on the host."""
        def resting(ref):
            host, guest = first_body(ref), first_body(guest_refs.get(ref["id"]))
            return (host and guest and len(ref["collision"]) == 1 and host["in_world"] and guest["in_world"]
                    and host["motion"] in DYNAMIC_MOTIONS and not host["awake"])
        return resting


    def moves_and_watches(ctx, instance, target=None, how="throw", name="moved"):
        """`instance`'s player moves the loose `target` as a player would (`how`: "throw", grabbed, carried and let go
        while walking; "push", walked into) and both games trace it each frame (body_trace) until it rests. Names it
        `name` and keeps what the checks need: the mover's rest (expect at_rest_of) and its frames' snaps (expect
        steady: physics-sync.md, "The mover's until its rest"). Returns both, failing only if it could not move it."""
        instance = "client" if instance in ("client", "guest") else ""
        mover = instance or "host"
        if target is None:
            refs, guest_refs = ctx.world_state(""), ctx.world_state("client")
            target = ctx.pick_reference(refs, "MISC", 0, ctx.resting_clutter_on_both(refs, guest_refs))
        else:
            target = ctx.resolve(target, instance)
        ctx.staged().append(("put_back", ctx.where_now([target])))
        place_before(ctx, instance, target, 90 if how == "throw" else 140)
        ctx.face(instance, target)
        ctx.wait_until_settled(target, instance, timeout=15)
        me = player_position(ctx, instance)
        start = check(ctx, "loose body before moving", ctx.body_of(instance, target), bodies.located, setup=True)
        trace = FlightTrace(ctx, f"{how}-{target:X}", [target])
        with record_bodies(ctx, trace.name, {g: trace.refs for g in GAMES}, trace.samples) as (trace.folder, drain):
            if how == "throw":
                throw_while_walking(ctx, instance, target, me, start["position"])
            else:
                push_forward(ctx, instance, target, start["position"])
            rests = quiet_pair(ctx, target)
            drain()
        with observing(trace.folder):
            for game in GAMES:
                collisions.paths(trace.samples[game], [target], game or "host", minimum=4)
        path = trace.path(instance, target)
        snaps = FlightTrace.snaps(path)
        rest = rests[instance]["position"]
        sample(ctx, f"[{mover}] {target:X} {how}", dict(frames=len(path), snaps=snaps, rest=rest, trace=str(trace.folder)))
        log(f"[{mover}] {target:X} ({how}): {len(path)} frames, snaps {snaps[:6]}, rests at "
            f"{[round(x) for x in rest]}; {trace.report(target)}")
        ctx.name_handle(name, {"host": target, "guest": target})
        whose = "guest" if instance else "host"
        if not hasattr(ctx, "REPRO_RESTS"):
            ctx.REPRO_RESTS = {}
        ctx.REPRO_RESTS[(name, whose)] = rest
        ctx.REPRO_SNAPS = {**getattr(ctx, "REPRO_SNAPS", {}), (name, whose): snaps}
        return {"object": f"{target:X}", "rest": [round(x, 1) for x in rest], "snaps": snaps[:6]}

    def where_now(ctx, ids):
        """The host's references' positions and rotations, to put back after (put_back)."""
        ids = list(ids)
        if not ids:
            raise Inconclusive("no objects to put back")
        refs = ctx.world_state("", ids)
        if absent := set(ids) - set(refs):
            raise Inconclusive(f"cannot stage missing host objects: {sorted(absent)}")
        return {i: (refs[i]["position"], refs[i]["rotation"]) for i in ids}


    def put_back(ctx, starts):
        """The host puts each physics object back where `starts` had it (the console's SetAngle, then SetPos, which
        updates its 3D; both games get the move), so the next scenario finds the clutter where the cell has it."""
        if not starts:
            raise Inconclusive("no saved objects to put back")
        for ref, (position, rotation) in starts.items():
            for axis, value in zip("xyz", rotation):
                ctx.console_on("", f"{ref:X}.setangle {axis} {math.degrees(value):.2f}")
            for axis, value in zip("xyz", position):
                ctx.console_on("", f"{ref:X}.setpos {axis} {value:.2f}")
        def back():
            now = ctx.world_state("", list(starts))
            return {f"{i:X}": dict(start=p, position=now.get(i, {}).get("position"), body=first_body(now.get(i)))
                    for i, (p, _) in starts.items()}

        def both():
            host, guest = (ctx.world_state(game, list(starts)) for game in GAMES)
            return {f"{i:X}": dict(host=first_body(host.get(i)), guest=first_body(guest.get(i))) for i in starts}

        until(ctx, f"[host] {len(starts)} objects back where they were", back, bodies.put_back, 30)
        until(ctx, "[guest] shows them back", both, lambda rows: bodies.put_back(rows, BODY_TURN_TOLERANCE), 5)


    def ragdoll_of(ctx, instance, actor):
        """Native ragdoll parts in skeleton order. A standing actor can have no active bodies."""
        return ragdoll_read(ctx, instance, actor)["parts"]


    def ragdoll_contacts(ctx, instance, actor):
        """What the actor's ragdoll bodies are paired with in Havok (harness `ragdoll_contacts`), counted by partner:
        "own bone" for another body of this ragdoll, else layer, group (hex), motion (-1 a phantom) and reference."""
        actor = ctx.resolve(actor, instance)
        response = ctx.game(instance).rpc({"cmd": "ragdoll_contacts", "actor": actor}) or {}
        if not response.get("ok"):
            raise ctx.failure(f"[{instance or 'host'}] no contacts for {actor:X}: {response.get('error', 'no answer')}")
        counts = {}
        for c in response["contacts"]:
            key = (f"own bone (group {c['group']:X})" if c["ragdoll_index"] >= 0 else
                   f"layer {c['layer']} group {c['group']:X} motion {c['motion']} ref {c['ref']:X} {c.get('node', '')}")
            counts[key] = counts.get(key, 0) + 1
        return dict(sorted(counts.items(), key=lambda kv: -kv[1]))


    def ragdoll_lies_as_owner(ctx, owner, actor, other, copy, trace=None):
        """Once the owner's game's ragdoll of `actor` comes to rest, the other game's copy lies as it, bone by bone.
        `trace`: a RagdollTrace kept from filling while it waits. `actor`, `copy`: form ids or a handle name."""
        actor, copy = ctx.resolve(actor, owner), ctx.resolve(copy, other)
        def read(game, form):
            if trace:
                trace.take()
            return dict(ragdoll_read(ctx, game, form), dead=dead_flag(ctx, game, form))

        history = []
        def lies():
            row = read(owner, actor)
            return dict(row, still=bodies.lay_still(history, time.monotonic(), row["parts"])) if row.get("parts") else row

        rest = until(ctx, f"[{owner or 'host'}] the ragdoll of {actor:X} comes to rest",
                     lies, lambda row: bodies.ragdoll_rest(row, DYNAMIC_MOTIONS), 30)
        owners = chain([rest], iter(lies, None))
        until(ctx, f"[{other or 'host'}] copy {copy:X} lies as the owner's body",
              lambda: dict(rest=next(owners), copy=read(other, copy)),
              lambda row: bodies.lying_now(row, len(rest["parts"]), DYNAMIC_MOTIONS, BONE_APART), 10)


    def ragdoll_apart(ctx, host, guest, units=2.0, turn=0.05):
        try:
            return "; ".join(bodies.ragdoll_apart(host, guest, units, turn))
        except Missing as error:
            return str(error)


    def script_stacks_of(ctx, instance, script):
        """That game's stacks running a function of that script, one line each: id, state (0 running, 3 in a latent
        call, 4 waiting on another stack to call, 5-6 to return), and each frame with the stack inside its object."""
        prefix = script.lower() + "."
        return [f"{stack['id']} state {stack.get('state')}: " + " < ".join(
                    f"{frame}[{holder or '-'}]" for frame, holder in zip(stack["frames"], stack.get("holders") or [0] * len(stack["frames"])))
                for stack in ctx.player_command(instance, {"cmd": "script_stacks"})["stacks"]
                if any(frame.lower().startswith(prefix) for frame in stack["frames"])]
