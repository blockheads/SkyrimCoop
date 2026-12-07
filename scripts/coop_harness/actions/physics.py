"""Actions for the co-op harness."""
import collections
from concurrent.futures import ThreadPoolExecutor
import contextlib
import math
import time
from ..common import (
    BODY_TURN_TOLERANCE,
    BONE_APART,
    BONE_ON_BODY,
    CREATED_ID,
    DOOR_CLOSING,
    DOOR_OPENING,
    DYNAMIC_MOTIONS,
    FORM_DISABLED,
    FORM_TYPE_NAMES,
    IDLE_INTERVAL,
    IDLE_SAMPLES,
    OBJECT_EVENTS,
    PLAYER_WEREWOLF_QUEST,
    SCENERY_SCRIPTS,
    WORLD_WINDOW,
)
from ..errors import TestFailure
from ..comparisons import (
    first_body,
    near,
    reference_differences,
    same_turn,
    show_value,
    world_differences,
)
from ..utilities import log
from ..objects import FlightTrace


class PhysicsActions:
    def world_state(ctx, instance, ids=None):
        """The references in that game's loaded cells (or only `ids`), actors aside (copies: `desync`): {id: fields}."""
        _game = ctx.game(instance)
        response = _game.rpc({"cmd": "world_state", "details": True, "scripts": list(SCENERY_SCRIPTS),
                              **({"ids": ids} if ids else {})}, timeout=20) or {}
        if not response.get("ok"):
            raise ctx.failure(f"[{instance or 'host'}] world_state refused: {response.get('error', 'no answer')}")
        return {r["id"]: r for r in response["references"] if not r.get("actor")}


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


    def shared_world_differences(ctx, idle_samples=IDLE_SAMPLES):
        """world_differences over the cells both games have loaded (the exterior grids around two players differ)."""
        worlds = ctx.sample_worlds(idle_samples)
        cells = {r["cell"] for r in worlds[0].values()} & {r["cell"] for r in worlds[1].values()}
        def cut(world):
            return {i: r for i, r in world.items() if r["cell"] in cells}
        return world_differences(cut(worlds[0]), cut(worlds[1]), [cut(w) for w in worlds[2]], [cut(w) for w in worlds[3]])


    def check_world(ctx, known=frozenset(), window=WORLD_WINDOW):
        """The world differences that last the whole window, without the (reference, field) pairs in `known` (already
        different before): {reference: {field: 'host vs guest'}}."""
        def new(differences):
            return any((label, f) not in known for label, fields in differences.items() for f in fields)
        # One quick look first: the idle samples only take differences away, so none here is none.
        if not new(ctx.shared_world_differences(idle_samples=0)):
            return {}
        deadline = time.monotonic() + window
        persistent = None
        while True:
            current = {label: {f: t for f, t in fields.items() if (label, f) not in known}
                       for label, fields in ctx.shared_world_differences().items()}
            if persistent is not None:
                current = {label: {f: t for f, t in fields.items() if f in persistent.get(label, {})}
                           for label, fields in current.items()}
            persistent = {label: fields for label, fields in current.items() if fields}
            if not persistent or time.monotonic() > deadline:
                return persistent


    def pick_reference(ctx, refs, type_name, nth=0, where=lambda r: True):
        """The nth reference of that base type the host shows (enabled, with 3D), lowest ids first."""
        type_id = next(i for i, name in FORM_TYPE_NAMES.items() if name == type_name)
        found = sorted(i for i, r in refs.items() if r["type"] == type_id and i < CREATED_ID and r["has_3d"]
                       and not r["flags"] & FORM_DISABLED and where(r))
        if len(found) <= nth:
            raise ctx.failure(f"no {type_name} #{nth} in the host's cell to change")
        return found[nth]


    def change_values(ctx, ref):
        z, angle = ref["position"][2], math.degrees(ref["rotation"][2]) % 360
        return {"z": f"{z:.2f}", "z_up": f"{z + 64:.2f}", "angle": f"{angle:.2f}", "turned": f"{(angle + 45) % 360:.2f}",
                "scale": f"{ref['scale']:.3f}", "level": (ref.get("lock") or {}).get("level", 0)}


    def at_rest(ctx, instance, ref, timeout=5):
        """Waits until the reference stops changing in that game (a door done swinging), as a player would before
        acting on it again."""
        last = {}
        time.sleep(0.1)  # a console line's engine call can run a frame later
        def still():
            now = ctx.world_state(instance, [ref]).get(ref) or {}
            settled = last and not reference_differences(last, now) and now.get("open_state") not in (DOOR_OPENING, DOOR_CLOSING)
            last.clear()
            last.update(now)
            return settled
        ctx.wait_for(f"[{instance or 'host'}] {ref:X} at rest", still, timeout)


    def guest_matches(ctx, ref, timeout=3):
        """Waits for the client's reference to match the host's; the fields that still differ, or none."""
        differences = {}
        def matches():
            host, guest = ctx.world_state("", [ref]).get(ref), ctx.world_state("client", [ref]).get(ref)
            differences.clear()
            differences.update(reference_differences(host, guest) if guest else {"present": "host only"})
            return not differences
        with contextlib.suppress(TestFailure):
            ctx.wait_for(f"[client] {ref:X} as the host's", matches, timeout)
        return differences


    def object_events(ctx, instance, since, ref):
        """The object events that game raised on the reference since that number, by kind in order."""
        events, _ = ctx.engine_events(instance, since)
        return [e["kind"] for e in events if (e["kind"] in OBJECT_EVENTS and e.get("object") == ref)
                or (e["kind"] == "container_changed" and ref in (e.get("from"), e.get("to")))]


    def put_back_left(ctx, before, ref):
        """What still differs from `before` in the host's reference, but its change record: a state put back can leave
        its flag (the engine's bookkeeping; the client must still match it)."""
        return {f: t for f, t in reference_differences(before, ctx.world_state("", [ref])[ref]).items() if f != "changes"}


    def world_change_reaches_guest(ctx, name, pick, stage, change, undo, refs):
        """Makes one change on the host and puts it back in both games: what the client got wrong, or none. The
        events each game raised on the reference must match too: they are the change's side effects on scripts."""
        ref = ctx.pick_reference(refs, *pick)
        values = {"r": f"{ref:X}", **ctx.change_values(refs[ref])}
        for line in stage:
            for game in ("", "client"):
                ctx.console_on(game, line.format(**values))
        differences = {}
        if name in ("lock", "open"):
            try:
                for game in ("", "client"):
                    ctx.at_rest(game, ref)
            except TestFailure as error:
                differences["stage"] = str(error)
                return differences
        original_open = (ctx.world_state("", [ref]).get(ref) or {}).get("open_state") if name in ("lock", "open") else None
        needs_close = original_open is not None and original_open != 3
        was_open = original_open in (1, 2)
        try:
            if needs_close:
                # Cmd_Lock (0x140358cd2) snaps an open door shut silently; snap both games closed at rest first.
                try:
                    for game in ("", "client"):
                        ctx.object_command(game, {"cmd": "door_open", "object": ref, "open": False})
                    ctx.wait_for(f"[host] {ref:X} closed before {name}",
                                 lambda: (ctx.world_state("", [ref]).get(ref) or {}).get("open_state") == 3, 3)
                except TestFailure as error:
                    differences["stage"] = str(error)
                    return differences
                if left := ctx.guest_matches(ref):
                    differences["stage"] = f"[client] {ref:X} did not close before {name}: " + "; ".join(f"{f} {t}" for f, t in left.items())
                    return differences
            before = ctx.world_state("", [ref])[ref]
            since = {game: ctx.engine_events(game)[1] for game in ("", "client")}
            try:
                changes = [change] if isinstance(change, str) else change
                for line in changes:
                    ctx.console_on("", line.format(**values))
                try:
                    ctx.wait_for(f"[host] {name}: {ref:X} changed", lambda: reference_differences(before, ctx.world_state("", [ref])[ref]), 3)
                except TestFailure:
                    differences = {"test": f"the host's `{'; '.join(changes).format(**values)}` changed nothing it reads"}
                    return differences
                differences = ctx.guest_matches(ref)
                with contextlib.suppress(TestFailure):
                    ctx.wait_for(f"[both] {ref:X}'s {name} events match",
                                 lambda: ctx.object_events("", since[""], ref) == ctx.object_events("client", since["client"], ref), 3)
                host_events, guest_events = (ctx.object_events(game, since[game], ref) for game in ("", "client"))
                if host_events != guest_events:
                    differences["events"] = f"{host_events} vs {guest_events}"
                return differences
            finally:
                # Put back on the host: the client must follow that too (a state back to its default is a change as well).
                # Repaired in the client only where it did not (its own change would be proposed).
                # A door ignores a SetOpenState while it swings: the host is put back at rest, and checked against how it was.
                for attempt in range(2 if undo else 0):
                    ctx.at_rest("", ref)
                    for line in undo:
                        ctx.console_on("", line.format(**values))
                    with contextlib.suppress(TestFailure):
                        ctx.wait_for(f"[host] {ref:X} as before", lambda: not ctx.put_back_left(before, ref), 5)
                        break
                else:
                    if undo:
                        differences["test"] = "the host's put-back left " + "; ".join(f"{f} {t}" for f, t in ctx.put_back_left(before, ref).items())
                if undo and (left := ctx.guest_matches(ref)):
                    differences["put back"] = "; ".join(f"{f} {t}" for f, t in left.items())
                    for line in undo:
                        ctx.console_on("client", line.format(**values))
                # The put-back's events, raised a frame apart in each game, stay in this kind's window, not the next's.
                with contextlib.suppress(TestFailure):
                    ctx.wait_for(f"[both] {ref:X}'s events alike", lambda: ctx.object_events("", since[""], ref) == ctx.object_events("client", since["client"], ref), 3)
        finally:
            if was_open:
                reopen_error = None
                for game in ("", "client"):
                    try:
                        ctx.object_command(game, {"cmd": "door_open", "object": ref, "open": True, "snap": False})
                    except TestFailure as error:
                        reopen_error = reopen_error or str(error)
                for game in ("", "client"):
                    try:
                        ctx.wait_for(f"[{game or 'host'}] {ref:X} reopened after {name}",
                                     lambda g=game: (ctx.world_state(g, [ref]).get(ref) or {}).get("open_state") == 1, 3)
                    except TestFailure as error:
                        reopen_error = reopen_error or str(error)
                if reopen_error:
                    differences.setdefault("restore open", reopen_error)
                elif left := ctx.guest_matches(ref):
                    differences.setdefault("restore open", "; ".join(f"{f} {t}" for f, t in left.items()))


    def settled(ctx, ref, still_for=1.0, timeout=30):
        """Waits until the host's physics object stays within half a unit and 0.005 rad of one spot for still_for
        seconds (HostEngine's rest rule)."""
        anchor = {}
        def still():
            now = ctx.world_state("", [ref]).get(ref)
            if now is None:
                return False
            if not anchor or not near(anchor["position"], now["position"], 0.5) or not near(anchor["rotation"], now["rotation"], 0.005, angle=True):
                anchor.update(position=now["position"], rotation=now["rotation"], since=time.monotonic())
                return False
            return time.monotonic() - anchor["since"] >= still_for
        ctx.wait_for(f"[host] {ref:X} comes to rest", still, timeout)


    def created_reaches_guest(ctx, refs, base):
        """The host places a new object: the client shows one like it. Deleted again in both games."""
        before = {game: set(ctx.world_state(game)) for game in ("", "client")}
        ctx.console_on("", f"player.placeatme {base:X} 1")
        try:
            made = ctx.wait_for("[host] the new object", lambda: set(ctx.world_state("")) - before[""], 3)
            # It drops and rolls (a ladle rocks for 20s): compared where the host's comes to rest (each game simulates
            # the fall, the host's rest goes out).
            for ref in made:
                ctx.settled(ref)
            missing = {}
            def twin_shown():
                host, guest = ctx.world_state(""), ctx.world_state("client")
                missing.clear()
                missing.update({label: fields for label, fields in world_differences(host, guest).items() if label.startswith("created")})
                return not missing
            with contextlib.suppress(TestFailure):
                ctx.wait_for("[client] a twin of the host's new object", twin_shown, 3)
            return {label: "; ".join(f"{f} {t}" for f, t in fields.items()) for label, fields in missing.items()}
        finally:
            for game in ("", "client"):
                for ref in set(ctx.world_state(game)) - before[game]:
                    ctx.console_on(game, f"{ref:X}.disable")
                    ctx.console_on(game, f"{ref:X}.markfordelete")


    def body_of(ctx, instance, ref):
        return first_body(ctx.world_state(instance, [ref]).get(ref))


    def who_wakes(ctx, instance, refs, seconds=30.0):
        """Watches these references' bodies for `seconds` in that game (harness activate_watch: hkpEntity::Activate 60849,
        markIslandActive 61525): how often each woke, and the callers that woke them, by call stack, most first."""
        ids = [ctx.resolve(ref, instance) for ref in refs]
        disabled = ctx.player_command(instance, {"cmd": "activate_watch", "refs": ids}).get("disabled_hooks", "")
        events, dropped, failed = [], 0, True
        try:
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                time.sleep(1.0)
                reply = ctx.player_command(instance, {"cmd": "activate_watch"})
                events += reply["events"]
                dropped += reply.get("dropped", 0)
            failed = False
        finally:
            # Always stopped (a watch left on hooks every activation); a failed stop never hides the first error.
            try:
                reply = ctx.player_command(instance, {"cmd": "activate_watch", "stop": True})
                events += reply["events"]
                dropped += reply.get("dropped", 0)
            except Exception:
                if not failed:
                    raise
        woke = collections.Counter(f"{e['ref']:X}" for e in events if e["what"] == "woke")
        callers = collections.Counter((e["what"], " < ".join(e["stack"])) for e in events if "stack" in e)
        through = collections.Counter(f"{e['through']['ref']:X} (base {e['through']['base']:X}, motion {e['through']['motion']})"
                                      for e in events if "through" in e)
        return {"woke": dict(woke), "calls": sum(callers.values()), "through": dict(through), "dropped": dropped,
                "hooks_left_out": len(disabled.split(",")) if disabled else 0,
                "callers": [{"what": what, "count": count, "stack": stack} for (what, stack), count in callers.most_common(8)]}


    def resting_clutter_on_both(ctx, refs, guest_refs):
        """A filter for clutter both games have, one body, in the physics world, at rest on the host."""
        def resting(ref):
            host, guest = first_body(ref), first_body(guest_refs.get(ref["id"]))
            return (host and guest and len(ref["collision"]) == 1 and host["in_world"] and guest["in_world"]
                    and host["motion"] in DYNAMIC_MOTIONS and not host["awake"])
        return resting


    def guest_own_lies_as_host(ctx, target, start, how, moved=5):
        """After the client's player moved `target` (`how`): the client's moved `moved` units off `start` by its own
        physics, which decides where it lands (physics-sync.md, "The mover's until its rest"): once the client's rests,
        the host's lies there, and the client's stays where it stopped, simulated."""
        seen = []
        def own():
            body = ctx.body_of("client", target)
            seen.append(f"motion {body['motion']}, {math.dist(body['position'], start):.0f} from where it was")
            return body["motion"] in DYNAMIC_MOTIONS and not near(body["position"], start, moved)
        try:
            ctx.wait_for(f"[client] {target:X} {how} by its own physics", own, 5)
        except TestFailure as failure:
            changes = [s for i, s in enumerate(seen) if i == 0 or s != seen[i - 1]]
            raise ctx.failure(f"{failure}: the client's was " + "; then ".join(changes[-6:])) from None
        ctx.wait_for(f"[client] {target:X} comes to rest", lambda: not ctx.body_of("client", target)["awake"], 30)
        rest = ctx.body_of("client", target)
        def lies_as_client():
            body = ctx.body_of("", target)
            return near(body["position"], rest["position"], 1.0) and same_turn(body["rotation"], rest["rotation"])
        ctx.wait_for(f"[host] {target:X} lies where the client's does, at {show_value('position', rest['position'])}", lies_as_client, 5)
        ctx.wait_for(f"[host] {target:X} is simulated again", lambda: ctx.body_of("", target)["motion"] in DYNAMIC_MOTIONS, 2)
        if not near(ctx.body_of("client", target)["position"], rest["position"], 1.0):
            raise ctx.failure(f"[client] {target:X} moved from where it rested: another game's rest placed it")


    def moves_and_watches(ctx, instance, target=None, how="throw", name="moved"):
        """`instance`'s player moves the loose `target` as a player would (`how`: "throw", grabbed, carried and let go
        while walking; "push", walked into) and both games trace it each frame (body_trace) until it rests. Names it
        `name` and keeps what the checks need: the mover's rest (expect at_rest_of) and its frames' snaps (expect
        steady: physics-sync.md, "The mover's until its rest"). Returns both, failing only if it could not move it."""
        mover = instance or "host"
        if target is None:  # loose clutter resting in both games (ids are the plugins': the same every run)
            refs, guest_refs = ctx.world_state(""), ctx.world_state("client")
            target = ctx.pick_reference(refs, "MISC", 0, ctx.resting_clutter_on_both(refs, guest_refs))
        else:
            target = ctx.resolve(target, instance)
        starts = ctx.where_now([target])
        ctx.staged().append(("put_back", starts))  # unstage puts it back, however the moves below end
        ctx.place_before(instance, target, 90 if how == "throw" else 140)
        ctx.face(instance, target)
        ctx.wait_until_settled(target, instance or "", timeout=15)  # its copy reaches the other game after the teleport
        me, at = ctx.my_position(instance), first_body(ctx.world_state(instance, [target])[target])["position"]
        facing = math.degrees(math.atan2(at[0] - me[0], at[1] - me[1]))
        with FlightTrace(ctx, f"{how}-{target:X}", [target]) as trace:
            if how == "throw":
                ctx.grab(instance, target)
                ways = {facing + 180: "back", facing - 90: "strafe_left", facing + 90: "strafe_right"}
                way = ways[ctx.clear_way(instance, list(ways), 250)]
                ctx.press(instance, way)
                try:
                    ctx.wait_for(f"[{mover}] carries it off ({way})",
                                 lambda: math.dist(ctx.my_position(instance)[:2], me[:2]) > 120, 6)
                    # Held, it is the mover's alone: the other game's is keyframed on its hand (physics-sync.md, "Exclusive holds").
                    other = "" if instance else "client"
                    ctx.wait_for(f"[{other or 'host'}] {target:X} follows the hold, keyframed", lambda: (
                        ctx.body_of(other, target)["motion"] not in DYNAMIC_MOTIONS
                        and near(ctx.body_of(other, target)["position"], ctx.body_of(instance, target)["position"], 10)), 5)
                    ctx.tap(instance, "activate")  # let go while still walking: it flies on with the hand's motion
                    ctx.wait_for(f"[{mover}] lets go of {target:X}", lambda: not ctx.local_player(instance).get("grabbed"), 3)
                    ctx.wait_for(f"[{other or 'host'}] {target:X} is simulated again",
                                 lambda: ctx.body_of(other, target)["motion"] in DYNAMIC_MOTIONS, 3)
                finally:
                    ctx.release(instance, way)
            else:
                ctx.press(instance, "forward")
                try:
                    ctx.wait_for(f"[{mover}] pushes {target:X}", lambda: not near(ctx.body_of(instance, target)["position"], at, 10), 6)
                    ctx.wait_for(f"[{mover}] pushes {target:X} on", lambda: not near(ctx.body_of(instance, target)["position"], at, 40), 3)
                finally:
                    ctx.release(instance, "forward")
            # At rest in both games and staying so: a late rest that moves it lands in the trace.
            asleep = lambda: all(not ctx.body_of(g, target)["awake"] for g in ("", "client"))
            ctx.wait_for(f"{target:X} rests in both games for 1.5 s", ctx.comes_true_for(asleep, 1.5), 30)
            trace.take()
        path = trace.path(instance, target)
        if len(path) < 3:
            raise ctx.failure(f"[{mover}] no trace of {target:X}")
        snaps = FlightTrace.snaps(path)
        rest = ctx.body_of(instance, target)["position"]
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
        return {i: (r["position"], r["rotation"]) for i, r in ctx.world_state("", list(ids)).items()}


    def put_back(ctx, starts):
        """The host puts each physics object back where `starts` had it (the console's SetAngle, then SetPos, which
        updates its 3D; both games get the move), so the next scenario finds the clutter where the cell has it."""
        for ref, (position, rotation) in starts.items():
            for axis, value in zip("xyz", rotation):
                ctx.console_on("", f"{ref:X}.setangle {axis} {math.degrees(value):.2f}")
            for axis, value in zip("xyz", position):
                ctx.console_on("", f"{ref:X}.setpos {axis} {value:.2f}")
        def back():
            now = ctx.world_state("", list(starts))
            return all(near(now[i]["position"], p, 3) and not first_body(now[i])["awake"] for i, (p, _) in starts.items() if i in now)
        ctx.wait_for(f"[host] {len(starts)} objects back where they were", back, 30)
        def client_too():
            host, guest = ctx.world_state("", list(starts)), ctx.world_state("client", list(starts))
            return all(i in guest and near(first_body(guest[i])["position"], first_body(host[i])["position"], 1.0)
                       and same_turn(first_body(guest[i])["rotation"], first_body(host[i])["rotation"], BODY_TURN_TOLERANCE) for i in host)
        ctx.wait_for("[client] shows them back", client_too, 5)


    def stage_on_floor_before(ctx, instance, target, ahead=150):
        """The host puts `target` on the floor `ahead` units in front of that game's player (the console's setpos, a
        move both games get), away from the other player; returns where it rests once both show it there."""
        me, other = ctx.my_position(instance), ctx.other_player_position(instance)
        away = [me[0] - other[0], me[1] - other[1]]
        length = math.hypot(*away)
        away = [away[0] / length, away[1] / length] if length > 1 else [1.0, 0.0]
        spot = [me[0] + away[0] * ahead, me[1] + away[1] * ahead, me[2] + 20]
        for axis, value in zip("xyz", spot):
            ctx.console_on("", f"{target:X}.setpos {axis} {value:.0f}")
        def rests_there():
            body = ctx.body_of("", target)
            return not body["awake"] and math.dist(body["position"][:2], spot[:2]) < 30
        ctx.wait_for(f"[host] {target:X} rests on the floor at ({spot[0]:.0f}, {spot[1]:.0f})", rests_there, 10)
        rest = ctx.body_of("", target)["position"]
        ctx.wait_for(f"[client] shows {target:X} there", lambda: near(ctx.body_of("client", target)["position"], rest, 2), 5)
        return rest


    def ragdoll_of(ctx, instance, actor):
        """The actor's ragdoll bodies in order (harness `ragdoll`): motion, awake, position, rotation, velocity."""
        _game = ctx.game(instance)
        response = _game.rpc({"cmd": "ragdoll", "actor": actor}) or {}
        if not response.get("ok"):
            raise ctx.failure(f"[{instance or 'host'}] no ragdoll for {actor:X}: {response.get('error', 'no answer')}")
        return response["bodies"]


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
        who, where = owner or "host", other or "host"
        def owner_rests():
            if trace:
                trace.take()
            bodies = ctx.ragdoll_of(owner, actor)
            return any(b["motion"] in DYNAMIC_MOTIONS for b in bodies) and not any(b["awake"] for b in bodies)
        ctx.wait_for(f"[{who}] the ragdoll of {actor:X} comes to rest", owner_rests, 30)
        rest = ctx.ragdoll_of(owner, actor)
        apart = {}
        owner_dead = ctx.is_dead(ctx.actor_snapshot(owner, actor))
        def lies_as_owner():
            if trace:
                trace.take()
            # Against the owner's bones now: a resting ragdoll's powered joints can still turn one a few degrees, and
            # another game's rest (a drag's) can move it (duo 2026-12-06: bone 13 turned 3 degrees after its rest).
            now = ctx.ragdoll_of(owner, actor)
            if any(b["awake"] for b in now):
                apart["now"] = "the owner's ragdoll woke again"
                return False
            bodies = ctx.ragdoll_of(other, copy)
            # Both ragdolls whole and the owner's simulated, or there is nothing to compare.
            if len(now) != len(rest) or len(bodies) != len(rest) or not any(b["motion"] in DYNAMIC_MOTIONS for b in now):
                apart["now"] = f"ragdolls not readable: the owner's {len(now)} bones, the copy's {len(bodies)}, of {len(rest)}"
                return False
            if owner_dead and not ctx.is_dead(ctx.actor_snapshot(other, copy)):
                apart["now"] = "the owner's actor is dead and the copy lives"
                return False
            # What a person sees too: each bone on its body, and the bones where the owner's lie.
            apart["now"] = "; ".join(filter(None, [ctx.ragdoll_apart(now, bodies), ctx.bones_off_bodies(bodies, "the copy's"),
                                                    ctx.bones_apart(now, bodies)]))
            return not apart["now"]
        try:
            ctx.wait_for(f"[{where}] the copy {copy:X} lies as the {who}'s body ({len(rest)} bones)", lies_as_owner, 10)
        except TestFailure:
            def driver(instance, form):
                found = (ctx.game(instance).rpc({"cmd": "ragdoll", "actor": form}) or {}).get("driver") or {}
                return {key: found.get(key) for key in ("powered", "rigid_body", "tracks")}
            since = ctx.ragdoll_apart(rest, ctx.ragdoll_of(owner, actor)) or "none"
            raise ctx.failure(f"[{where}] the copy {copy:X} does not lie as the {who}'s body: {apart.get('now')}; "
                              f"the owner's own bones moved since its rest: {since}; "
                              f"drivers: owner {driver(owner, actor)}, copy {driver(other, copy)}") from None


    def bones_off_bodies(ctx, bodies, whose):
        """The bones not on their bodies, as text: the skeleton a person sees is not where the physics lies."""
        off = [(i, math.dist(b["bone"], b["position"])) for i, b in enumerate(bodies) if b.get("bone")]
        off = [(i, d) for i, d in off if d > BONE_ON_BODY]
        return (f"{whose} visible body is not on its ragdoll: {len(off)} bones off their bodies, up to "
                f"{max(d for _, d in off):.0f} units (bone {max(off, key=lambda x: x[1])[0]})") if off else ""


    def bones_apart(ctx, owner, copy):
        """The copy's bones away from the owner's, as text."""
        pairs = [(i, math.dist(a["bone"], b["bone"])) for i, (a, b) in enumerate(zip(owner, copy)) if a.get("bone") and b.get("bone")]
        off = [(i, d) for i, d in pairs if d > BONE_APART]
        return (f"the copy's visible body lies {max(d for _, d in off):.0f} units from the owner's ({len(off)} of {len(pairs)} bones)"
                if off else "")


    def ragdoll_apart(ctx, host, guest, units=2.0, turn=0.05):
        """The bones where two ragdolls differ, as text (empty: alike within `units` and `turn` radians)."""
        if len(host) != len(guest):
            return f"{len(host)} bones vs {len(guest)}"
        def turned(a, b):  # degrees between two quaternions
            return math.degrees(2 * math.acos(min(1.0, abs(sum(x * y for x, y in zip(a, b))))))
        apart = [f"bone {i} at {show_value('position', a['position'])} vs {show_value('position', b['position'])}"
                 f" ({math.dist(a['position'], b['position']):.1f} units, {turned(a['rotation'], b['rotation']):.0f} deg"
                 f"{', awake' if b.get('awake') else ''})"
                 for i, (a, b) in enumerate(zip(host, guest))
                 if not near(a["position"], b["position"], units) or not same_turn(a["rotation"], b["rotation"], turn)]
        return "; ".join(apart[:4]) + (f" (+{len(apart) - 4} more)" if len(apart) > 4 else "")


    def knocked_down_together(ctx, owner, actor, other, copy, knock_down):
        """Physics sync's owners, living knockdowns (docs/design/physics-sync.md): `knock_down()` knocks the owner's `actor`
        down. The other game's copy goes down with it, its ragdoll moved by the owner's frames, lies as the owner's does,
        and gets up with it."""
        who, where = owner or "host", other or "host"
        def knock(instance, form):
            return (ctx.actor_snapshot(instance, form).get("state") or {}).get("knock", 0)
        knock_down()
        ctx.wait_for(f"[{who}] {actor:X} is knocked down", lambda: knock(owner, actor), 3)
        ctx.wait_for(f"[{where}] its copy {copy:X} goes down with it", lambda: knock(other, copy), 3)
        # The owner's gets up once still, so the copy is compared with where the owner's lay a moment before (the copy
        # plays the owner's frames 100 ms behind, blended: within 4 units and 0.2 rad of one of them, not at a rest; a
        # copy left to its own physics lies meters off).
        owner_poses, closest = [], {"apart": "never compared while both lay"}
        def lies_as_owner():
            now = time.monotonic()
            if knock(owner, actor):
                owner_poses.append((now, ctx.ragdoll_of(owner, actor)))
            if knock(other, copy):
                lying = ctx.ragdoll_of(other, copy)
                for at, pose in owner_poses:
                    if now - 0.6 < at < now - 0.05:
                        if not (apart := ctx.ragdoll_apart(pose, lying, 4.0, 0.2)):
                            closest["alike"] = True
                        closest["apart"] = apart or closest["apart"]
            return not knock(owner, actor) and not knock(other, copy) or closest.get("alike")
        ctx.wait_for(f"[{where}] the copy lies as the {who}'s body lay a moment before", lies_as_owner, 20)
        if not closest.get("alike"):
            raise ctx.failure(f"[{where}] the copy never lay as the {who}'s body: {closest['apart']}")
        ctx.wait_for(f"[{who}] {actor:X} is up again", lambda: not knock(owner, actor), 20)
        ctx.wait_for(f"[{where}] the copy is up with it", lambda: not knock(other, copy), 3)


    def player_knocked_down_together(ctx, instance):
        """That game's player is pushed down (pushactoraway on itself): the other game's copy of it lies as it lies
        and both get up again (knocked_down_together)."""
        other = "" if instance else "client"
        copy = ctx.player_copy(other)
        ctx.knocked_down_together(instance, 0x14, other, copy,
                                  lambda: ctx.console_on(instance, "player.pushactoraway player 5"))


    def script_running(ctx, instance, script):
        """A stack in that game's VM runs a function of that script (harness script_stacks), waiting ones too."""
        prefix = script.lower() + "."
        return any(frame.lower().startswith(prefix) for stack in ctx.player_command(instance, {"cmd": "script_stacks"})["stacks"]
                   for frame in stack["frames"])


    def script_stacks_of(ctx, instance, script):
        """That game's stacks running a function of that script, one line each: id, state (0 running, 3 in a latent
        call, 4 waiting on another stack to call, 5-6 to return), and each frame with the stack inside its object."""
        prefix = script.lower() + "."
        return [f"{stack['id']} state {stack.get('state')}: " + " < ".join(
                    f"{frame}[{holder or '-'}]" for frame, holder in zip(stack["frames"], stack.get("holders") or [0] * len(stack["frames"])))
                for stack in ctx.player_command(instance, {"cmd": "script_stacks"})["stacks"]
                if any(frame.lower().startswith(prefix) for frame in stack["frames"])]


    def werewolf_running(ctx, instance):
        _game = ctx.game(instance)
        return bool((_game.rpc({"cmd": "quest", "quest": PLAYER_WEREWOLF_QUEST}) or {}).get("flags", 0) & 1)

