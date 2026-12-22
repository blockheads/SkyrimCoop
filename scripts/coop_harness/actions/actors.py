"""Actions for the co-op harness."""
import math
import os
import time
from contextlib import contextmanager

from ..checks import Missing, actors
from ..checks.inventory import equals
from ..checks.visits import status_view
from ..common import CREATED_ID, STAGE_DEPTH
from ..comparisons import distance
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, sample, until
from ..game import between_visits
from .magic import reading


def copy_reading(ctx, game, form, key, **details):
    """A loaded game can answer that a copy is absent. A lost status cannot."""
    copies = ctx.actors_on(game, live=True)
    name = str(form)
    if name not in copies:
        return dict(form=form, present=False, **details)
    actor = copies[name]
    if not isinstance(actor, dict):
        raise Inconclusive(f"[{game or 'host'}] unreadable copy {form:X}")
    if key not in actor or actor[key] is None:
        raise Inconclusive(f"[{game or 'host'}] copy {form:X} has no {key} reading")
    return dict(form=form, present=True, copy=actor[key], **details)


def session_copy_reading(ctx, game, session, key):
    """The one loaded copy of a session on this game, read afresh each time: a new life (a revive, a raise) retires the
    old copy for a new form (ComparePopulation)."""
    copies = ctx.actors_on(game, live=True)
    if any(not isinstance(row, dict) or type(row.get("session_id")) is not int for row in copies.values()):
        raise Inconclusive(f"[{game or 'host'}] missing copy session id")
    matches = {form: row.get("has_3d") for form, row in copies.items() if row["session_id"] == session}
    problems = actors.loaded_copy(matches)
    if problems:
        return dict(form=session, present=True, copy=None, problems=problems)
    (form, _), = matches.items()
    actor = copies[form]
    if actor.get(key) is None:
        raise Inconclusive(f"[{game or 'host'}] copy {int(form):X} has no {key} reading")
    return dict(form=int(form), present=True, copy=actor[key], problems=[])


def wait_session_copy(ctx, description, session, key, problems, seconds):
    """Waits for one loaded copy of the session whose `key` passes; returns that copy's form."""
    row = until(ctx, description, lambda: session_copy_reading(ctx, "client", session, key),
                lambda row: row["problems"] or actors.absent(row) or problems(row["copy"]), seconds)
    return row["form"]


def wait_copy(ctx, description, form, key, problems, seconds, *, setup=False):
    def judge(row):
        return actors.absent(row) or problems(row["copy"])

    row = until(ctx, description, lambda: copy_reading(ctx, "client", form, key), judge, seconds, setup=setup)
    return row["copy"]


def bodies_loaded(ctx, npc, copy, description):
    def fades():
        return {"guest" if game else "host": (ctx.actor_state(game, form).get("mod") or {}).get("fade_state")
                for game, form in (("", npc), ("client", copy))}

    until(ctx, description, fades, actors.faded, 10)


def host_actors(ctx):
    rows = ctx.local_player("").get("local_actors")
    if not isinstance(rows, dict):
        raise Inconclusive("no list of the host's local actors")
    return rows


def left_stage(ctx, npc, description, *, setup=False):
    until(ctx, description, lambda: str(npc) in host_actors(ctx),
          lambda present: equals(present, False, f"{npc:X} still in local actors"), 10, setup=setup)


def matches_spawn(ctx, form, seen, wanted):
    """A leveled actor's temporary base must trace back to the requested NPC (14374)."""
    if form < CREATED_ID:
        return False
    if seen == wanted:
        return True
    if type(seen) is not int or seen < CREATED_ID:
        return False
    tpl = ctx.player_command("", {"cmd": "npc_templates", "actor": form})
    return tpl.get("original") == wanted or any(f.get("id") == wanted for f in tpl.get("forms") or ())


def spawn_actor(ctx, base):
    """Identify the result of one placeatme, including a temporary leveled base."""
    before = set(host_actors(ctx))
    wanted = int(base, 16) if isinstance(base, str) else int(base)
    ctx.console_on("", f"player.placeatme {wanted:08X} 1")  # the console reads a form id as hex
    added = {}

    def created():
        rows = ctx.local_player("").get("local_actors")
        if not isinstance(rows, dict):
            return None
        added.clear()
        added.update({form: (row.get("identity") or {}).get("base")
                      for form, row in rows.items() if form not in before and int(form) >= CREATED_ID})
        for form, seen in added.items():
            if seen == wanted:
                return int(form)
        for form, seen in added.items():
            if matches_spawn(ctx, int(form), seen, wanted):
                return int(form)

    try:
        npc = ctx.wait_for("[host] new NPC loaded", created, 15)
        sample(ctx, "spawned NPC", dict(base=wanted, form=npc, added=added))
        return npc
    except GameCrash:
        raise
    except TestFailure as error:
        raise Inconclusive(f"could not stage {wanted:X}, new bases {added}: {error}") from error


def spawn_session(ctx, npc):
    """Wait for the new registration. A zero id must not disappear in wait_for."""
    row = {}

    def assigned():
        row["session_id"] = ctx.host_npc_state(npc).get("session_id")
        return row["session_id"] is not None and not actors.assigned(row["session_id"])

    try:
        ctx.wait_for("[host] NPC has a session id", assigned, 10)
        return row["session_id"]
    except GameCrash:
        raise
    except (TestFailure, Missing) as error:
        raise Inconclusive(f"NPC {npc:X} has no session id: {row}") from error
    finally:
        sample(ctx, f"registration of {npc:X}", row)


def copy_on_stage(ctx, session_id, goal):
    copy = ctx.copy_of("client", session_id)

    def position():
        status = ctx.game("client").read_status(live=True) or {}
        copies = status.get("actors")
        if not isinstance(copies, dict):
            raise Missing("no guest copy list")
        entry = copies.get(str(copy))
        if entry is None:
            return {"absent": True}
        return dict(session_id=entry.get("session_id"), position=entry.get("actual"))

    until(ctx, f"[guest] copy {copy:X} on the stage", position,
          lambda row: actors.staged_copy(row, session_id, goal), 10)
    return copy


def stack_extras(ctx, game, holder, item):
    """The extra data types of each of the holder's stacks of that item."""
    reply = ctx.game(game).rpc({"cmd": "stack_extras", "object": holder, "item": item}, timeout=10) or {}
    if reply.get("ok") is not True or not isinstance(reply.get("stacks"), list):
        raise Missing(reply.get("error", "no stack_extras reply"))
    return [stack.get("types") if isinstance(stack, dict) else None for stack in reply["stacks"]]


def discard_spawn(ctx, npc):
    for operation in ("disable", "markfordelete"):
        with cleanup(ctx):
            ctx.console_on("", f"{npc:08X}.{operation}")


@contextmanager
def host_npc(ctx, base, **options):
    """One host NPC on the stage: its form on the host, session id and guest form. Every copy must match its owner before
    it goes, unless the run has already failed."""
    npc, session, copy = ctx.spawn_host_npc(base, **options)
    try:
        yield npc, session, copy
    except BaseException:
        discard_spawn(ctx, npc)
        raise
    ctx.remove_host_npc(npc)


class ActorsActions:
    def host_npc_state(ctx, npc):
        return ctx.local_player("").get("local_actors", {}).get(str(npc), {})


    def host_world(ctx, form_id):
        _game = ctx.game('')
        return ((_game.read_status() or {}).get("world") or {}).get(str(form_id)) or {}


    def copy_of(ctx, instance, session_id, timeout=15):
        """The loaded copy in this game of the given session actor."""
        def matches():
            status = ctx.game(instance).read_status(live=True) or {}
            copies = status.get("actors")
            if not isinstance(copies, dict) or not isinstance(status.get("player"), dict):
                raise Missing("no loaded player or copy list")
            if any(not isinstance(row, dict) or type(row.get("session_id")) is not int for row in copies.values()):
                raise Missing("missing copy session id")
            return {form: row.get("has_3d") for form, row in copies.items() if row["session_id"] == session_id}

        found = until(ctx, f"[{instance or 'host'}] shows actor {session_id:X}", matches, actors.loaded_copy, timeout)
        return int(next(iter(found)))

    def stage_spot(ctx):
        """Where scenarios put their NPC: the middle of the hall behind the host (the two home spots are
        in an archway, walls on both sides). The client then stands between the host and the NPC, so
        nothing is in its line of fire. (`placeatme` drops an NPC wherever the navmesh lets it, in
        QASmoke well out of sight.)"""
        host, client = ctx.load_home("")["position"], ctx.load_home("client")["position"]
        dx, dy = host[0] - client[0], host[1] - client[1]
        length = math.hypot(dx, dy) or 1.0
        return [host[0] + dx / length * STAGE_DEPTH, host[1] + dy / length * STAGE_DEPTH, host[2]]


    def spawn_host_npc(ctx, base, restrained=False, goal=None):
        """Spawn on the stage and return host form, session id and guest form. Its own AI cannot walk it off meanwhile."""
        npc = spawn_actor(ctx, base)
        try:
            session_id = spawn_session(ctx, npc)
            ctx.console_on("", f"{npc:08X}.setrestrained 1")
            goal = goal or ctx.stage_spot()
            start = check(ctx, f"[host] position of {npc:X}", ctx.host_npc_state(npc).get("position"),
                          actors.positioned, setup=True)
            ctx.place("", f"{npc:08X}", goal, start)
            until(ctx, "[host] NPC on the stage", lambda: ctx.host_npc_state(npc).get("position"),
                  lambda at: actors.staged(at, goal, vertical=True), 10, setup=True)
            copy = copy_on_stage(ctx, session_id, goal)
            if not restrained:
                ctx.console_on("", f"{npc:08X}.setrestrained 0")
            return npc, session_id, copy
        except BaseException:
            discard_spawn(ctx, npc)
            raise

    def spawn_beside_host(ctx, base):
        """Spawn beside the host in any cell and wait for the guest's copy."""
        npc = spawn_actor(ctx, base)
        try:
            ctx.copy_of("client", spawn_session(ctx, npc))
            return npc
        except BaseException:
            discard_spawn(ctx, npc)
            raise

    def freeze(ctx, instance, actor, frozen=True):
        """Freezes (or thaws) the actor in that game (a handle, or a form id): no AI, not pushed, players pass through it;
        it still takes hits."""
        ctx.player_command(instance, {"cmd": "freeze", "actor": ctx.resolve(actor, instance), "frozen": frozen})


    def stage_host_npc(ctx, npc, goal=None, frozen=True):
        """Brings one of the host's placed NPCs (wherever it is, in furniture or not) onto the stage (or to `goal`) and
        freezes it there (frozen=False: thawed once there); returns the client's copy. release_host_npc sends it back."""
        goal = goal or ctx.stage_spot()
        # Its own package can bring it into the cell elsewhere (an unloaded actor travelling to the player arrives at
        # the door): it is frozen once here, then moved within the cell.
        ctx.player_command("", {"cmd": "move_actor", "actor": npc, "position": goal})
        session_id = until(ctx, f"[host] {npc:X} is in the home cell",
                           lambda: ctx.host_npc_state(npc).get("session_id"), actors.assigned, 10, setup=True)
        ctx.freeze("", npc)
        ctx.player_command("", {"cmd": "move_actor", "actor": npc, "position": goal})
        until(ctx, f"[host] {npc:X} stands on the stage at {goal}", lambda: ctx.host_npc_state(npc).get("position"),
              lambda at: actors.staged(at, goal), 5, setup=True)
        ctx.freeze("", npc)  # again: its character controller exists now
        copy = copy_on_stage(ctx, session_id, goal)

        if not frozen:
            ctx.freeze("", npc, False)
        return copy


    def release_host_npc(ctx, npc):
        """Sends a staged NPC back where the game placed it and thaws it; the client's (its own reference, shown as a
        copy) follows the host's there. Thawed once there: an unloaded actor's AI walks it on in jumps."""
        ctx.player_command("", {"cmd": "move_actor", "actor": npc, "home": True})
        try:
            left_stage(ctx, npc, f"[host] {npc:X} has gone home")
            ctx.copy_follows_host(npc, "goes home with the host's")
        finally:
            with cleanup(ctx):
                ctx.freeze("", npc, False)

    def actor_place(ctx, instance, actor):
        """Loaded or unloaded reference. An explicit no-such-actor reply returns {}."""
        response = ctx.game(instance).rpc({"cmd": "actor_place", "actor": actor}) or {}
        if response.get("ok") is True:
            return response
        if response.get("error") == "no such actor":
            return {}
        raise Inconclusive(f"[{instance or 'host'}] actor_place {actor:X}: {response.get('error', 'no answer')}")

    def copy_follows_host(ctx, npc, what, timeout=10):
        """The guest's reference follows its owner, retires without a model or was collected."""
        row = until(ctx, f"[guest] its {npc:X} {what}",
                    lambda: dict(host=ctx.actor_place("", npc), guest=ctx.actor_place("client", npc)),
                    actors.follows_home, timeout)
        return row["guest"] or True

    def remove_host_npc(ctx, npc):
        """Takes a spawned NPC out of the scene for good, out of the follower slot first (a follower picked "Follow me").
        First every copy must match its owner: the run's own desync check comes after the scenario has removed its NPCs."""
        if not ctx.FAILING and (problems := ctx.check_desync()):
            raise ctx.failure(f"desync before removing {npc:08X}: " + " | ".join(problems))
        ctx.dismiss_follower(npc)
        ctx.console_on("", f"{npc:08X}.disable")
        ctx.console_on("", f"{npc:08X}.markfordelete")


    def hold_clip_loads(ctx, instance, held=True):
        """Stops (or restarts) that game's animation file job (63980, harness clip_loads): clip loads stay queued and no
        load's callback runs. unstage restarts it."""
        ctx.CLIP_LOADS_HELD = getattr(ctx, "CLIP_LOADS_HELD", set())
        if held:  # A missed reply can still leave the job held. Let unstage retry until release is confirmed.
            ctx.CLIP_LOADS_HELD.add(instance)
        reply = ctx.player_command(instance, {"cmd": "clip_loads", "hold": held})
        if reply.get("held") is not held:
            raise ctx.failure(f"[{instance or 'host'}] clip job did not confirm hold={held}")
        if not held:
            ctx.CLIP_LOADS_HELD.discard(instance)
        return held


    def heap_quarantine(ctx, megabytes=256):
        """The next duo boot's games poison freed engine memory and hold it back from reuse (SKYRIMCOOP_HEAP_QUARANTINE,
        HeapHistory.h): a use after free shows at once, and a lock in freed memory reads as held. 0 turns it off."""
        if megabytes:
            os.environ["SKYRIMCOOP_HEAP_QUARANTINE"] = str(megabytes)
        else:
            os.environ["SKYRIMCOOP_HEAP_QUARANTINE"] = "0"  # the default is on (game_env)
        return megabytes


    def count_double_frees(ctx, millions=2):
        """Both games count double frees from here on (HeapHistory.h): if they did not boot with the heap history, the
        duo is booted again with it (SKYRIMCOOP_HEAP_HISTORY), that boot only. True when it had to."""
        history = [reading(ctx, game, "heap").get("recording") for game in ("", "client")]
        if any(type(active) is not bool for active in history):
            raise Inconclusive("no heap recording status")
        if all(history):
            return False
        os.environ["SKYRIMCOOP_HEAP_HISTORY"] = str(millions)
        try:
            ctx.restart_duo()
        finally:
            os.environ.pop("SKYRIMCOOP_HEAP_HISTORY", None)
        return True


    def expect_stack_extra(ctx, instance, holder, item, extra, beside=None, timeout=15):
        """Some stack of `item` on `holder` in that game holds extra data of type `extra` (harness stack_extras; 22
        worn, 61 cannot wear, 142 outfit item), within `timeout`; with `beside`, another stack holds exactly
        those types (its twin once un-worn). Its stacks' types."""
        what = f" beside one of {beside}" if beside is not None else ""
        return until(ctx, f"[{instance or 'host'}] {holder:X}'s {item:X} has a stack with extra {extra}{what}",
                     lambda: stack_extras(ctx, instance, holder, item), lambda stacks: actors.stack_extra(stacks, extra, beside), timeout)

    def expect_no_double_free(ctx, instance):
        """Check the engine's history since boot, including the recording precondition."""
        check(ctx, f"[{instance or 'host'}] no double free", reading(ctx, instance, "heap"),
              actors.heap_history)
        return True

    def queued_clip_loads(ctx, instance):
        """That game's queued clip loads: stage (pending, loading, finished), kind (the clip set: 3 action, 4 instant,
        47 a movement idle's), live, process owner or private copy reader, lock and callback lifetime."""
        reply = reading(ctx, instance, "clip_loads")
        if type(reply.get("held")) is not bool or not isinstance(reply.get("loads"), list):
            raise Inconclusive(f"[{instance or 'host'}] no clip hold or queue observation")
        if instance in getattr(ctx, "CLIP_LOADS_HELD", ()) and not reply["held"]:
            raise ctx.failure(f"[{instance or 'host'}] animation file job resumed during the observation")
        return reply["loads"]


    def wait_clip_load(ctx, instance, kind=47, timeout=30, more_than=0):
        """Waits for more than `more_than` live clip loads of that set kind queued in that game (hold_clip_loads
        first); returns them."""
        return until(ctx, f"[{instance or 'host'}] a new queued clip load into set {kind}",
                     lambda: actors.live_loads(ctx.queued_clip_loads(instance), kind),
                     lambda loads: [] if len(loads) > more_than else [f"{len(loads)} live, expected over {more_than}"],
                     timeout)

    def copy_goes_while_turn_loads(ctx, base="000A2C8E"):
        """The host's NPC turns to walk and goes the moment the guest's copy queued that turn's clips through our held
        reader (an action set, kind 3, or a movement idle's, 47): spawned facing away from the host's player,
        force-greeted, then removed once the copy is gone in the guest's game. hold_clip_loads on the guest first.
        Returns the guest's copy."""
        npc, _, copy = ctx.spawn_host_npc(base, restrained=True)
        # Its owner on the graph stream: what the copy replays, the turn's load included.
        ctx.wait_for(f"[host] {npc:X} recorded on its graph stream", lambda: any(
            actor["form"] == npc and actor["role"] == "owner"
            for actor in ctx.graph_stream(ctx.game(""), {}).get("actors", [])), 15)
        local = ctx.local_player("")
        actor = local["local_actors"].get(str(npc), {}) if "local_actors" in local else ctx.host_npc_state(npc)
        player = check(ctx, "host facing the turn", local.get("position"), actors.positioned, setup=True)
        at = check(ctx, "NPC before turning", actor.get("position"), actors.positioned, setup=True)
        away = math.degrees(math.atan2(at[0] - player[0], at[1] - player[1])) % 360  # z: 0 north, 90 east
        ctx.console_on("", f"{npc:08X}.setangle z {away:.1f}")  # its back to the host's player

        def turns():
            return actors.turn_readers(ctx.queued_clip_loads("client"), copy)

        last_place = None

        def gone():
            nonlocal last_place
            row = ctx.game("client").rpc({"cmd": "actor_place", "actor": copy}) or {}
            if row.get("error") == "no such actor":
                last_place = {"absent": True}
                return True
            if row.get("ok") is not True or any(type(row.get(k)) is not bool for k in ("deleted", "has_3d")):
                last_place = None
                return False
            last_place = dict(deleted=row["deleted"], has_3d=row["has_3d"])
            return row["deleted"] and not row["has_3d"]

        # One outstanding reader per actor and slot. Let a spawn idle finish before asking for the turn.
        if turns():
            ctx.hold_clip_loads("client", False)
            ctx.wait_for("[client] the copy's initial movement idle loads", lambda: not turns(), 15)
            ctx.hold_clip_loads("client")
        ctx.console_on("", f"{npc:08X}.setrestrained 0")
        ctx.force_greet("", npc)
        readers = ctx.wait_for(f"[client] a turn reader for copy {copy:X}", turns, 30)
        ctx.remove_host_npc(npc)
        try:
            ctx.wait_for("[client] the copy is gone", gone, 10)
        except GameCrash:
            raise
        except TestFailure as error:
            if last_place is None:
                raise Inconclusive(f"unreadable placement of {copy:X} after deletion") from error
            raise
        finally:
            sample(ctx, f"guest copy {copy:X} after deletion", last_place)
        check(ctx, f"[guest] turn reader lifetime for {copy:X}",
              dict(before=readers, after=ctx.queued_clip_loads("client"), copy=copy),
              actors.retained_readers)
        return copy

    def expect_clip_loads_hold_live_locks(ctx, instance):
        """The manager takes the lock before the load callback (63997)."""
        check(ctx, f"[{instance or 'host'}] queued clip locks", ctx.queued_clip_loads(instance), actors.live_locks)
        return True

    def expect_instant_callbacks_held(ctx, instance, seconds=45, loads=2):
        """Watch both process slots and private copy readers until the job resumes."""
        start, seen = time.monotonic(), []
        label = f"[{instance or 'host'}] instant callbacks"
        while (elapsed := time.monotonic() - start) < seconds or len(seen) < loads:
            instant = actors.live_loads(ctx.queued_clip_loads(instance), 4)
            readers = sorted({load["reader"] for load in instant if "reader" in load})
            check(ctx, label, dict(elapsed=elapsed, loads=instant, previous=seen, readers=readers),
                  actors.instant_callbacks)
            seen = readers
            if elapsed > seconds + 120:
                raise Inconclusive(f"{label}: only {len(seen)} copy loads queued in {elapsed:.0f} s")
            frame = ctx.game_frame(instance)
            ctx.wait_for(f"[{instance or 'host'}] its game runs on", lambda: ctx.game_frame(instance) >= frame + 15, 10)
        ctx.hold_clip_loads(instance=instance, held=False)
        ctx.wait_for(f"{label} report back", lambda: not actors.live_loads(ctx.queued_clip_loads(instance), 4), 60)
        return {"instant_loads": len(seen)}

    def host_npc_health(ctx, npc):
        return ctx.host_npc_state(npc).get("health")


    def health_bar_shows(ctx, instance, target):
        """The attacker's HUD shows its target's health bar (hit feedback is the attacker's own; the
        owner applies the hit)."""
        until(ctx, f"[{instance or 'host'}] HUD shows {target:X}'s health bar",
              lambda: ctx.local_player(instance).get("enemy_health_target"),
              lambda shown: [] if shown == target else [f"HUD target {shown:X}, expected {target:X}"], 5)


    def visuals(ctx, instance, form_id):
        """The effect shaders and art the engine plays on that actor in that game."""
        _game = ctx.game(instance)
        return set((((_game.read_status() or {}).get("world") or {}).get(str(form_id)) or {}).get("visuals") or [])


    def game_state(ctx, instance):
        _game = ctx.game(instance)
        status = _game.read_status() or {}
        game = dict(status.get("game") or {})
        online = status.get("line", {}).get("online")
        if isinstance(online, bool):
            game.setdefault("online", online)
        if isinstance(status.get("menus"), list):
            game.setdefault("main_menu", "Main Menu" in status["menus"])
        return game


    def session_players(ctx, instance):
        """{player name: is host} for the other players this game lists."""
        return {p["name"]: p["host"] for p in ctx.game_state(instance).get("players", [])}


    def party_names(ctx):
        """Every name a player sees, on both games: each character's own, its copy on the other game, the rosters, the
        party panels, and each NPC copy against its owner (docs/re/systems/names.md)."""
        games = {"host": "", "guest": "client"}
        status = {label: ctx.game(instance).read_status(live=True) or {} for label, instance in games.items()}
        names = {}
        for label, instance in games.items():
            actors = status[label].get("actors")
            if not isinstance(actors, dict) or not isinstance((status[label].get("game") or {}).get("players"), list):
                raise Inconclusive(f"[{label}] missing copy list or roster")
            other = actors.get(str(ctx.other_player(actors)))
            state = status[label].get("game") or {}
            record = reading(ctx, instance, "player_record").get("record") or {}
            roster = [p.get("name") for p in state["players"]]
            panel = ctx.session_ui(instance).get("party")
            if not isinstance(panel, list) or any(not isinstance(n, str) for n in roster + panel):
                raise Inconclusive(f"[{label}] unreadable roster or party panel")
            names[label] = dict(character=record.get("name"), roster=sorted(roster), party_panel=sorted(panel),
                                other_copy=(other.get("identity") or {}).get("name") if other else "")

        copies = {c.get("session_id"): c for c in (status["guest"].get("actors") or {}).values() if not c.get("other_player")}
        npcs = {}
        for npc, owned in ((status["host"].get("player") or {}).get("local_actors") or {}).items():
            if copy := copies.get(owned.get("session_id")):
                npcs[f"{int(npc):08X}"] = [(owned.get("identity") or {}).get("name"), (copy.get("identity") or {}).get("name")]
        names["npcs"] = npcs
        return names


    def party_names_wrong(ctx, names, *, panels=("host", "guest")):
        return actors.names_wrong(names, panels=panels)

    def expect_names_agree(ctx, seconds=5.0, *, panels=("host", "guest")):
        """Every visible row must agree even on a quiet HUD."""
        def problems(names):
            return actors.names_wrong(names, panels=panels)

        if seconds <= 0:
            return check(ctx, "names disagree", ctx.party_names(), problems)
        return until(ctx, "party names agree", ctx.party_names, problems, seconds)

    def disconnect_client(ctx):
        """The client leaves the session like a player quitting."""
        ctx.player_command("client", {"cmd": "disconnect"})
        until(ctx, "[guest] back in the solo game or main menu", lambda: status_view(ctx.guest.read_status(live=True)),
              lambda row: [] if between_visits(row) else [f"still leaving: {row}"], 120)

    def status_table(ctx):
        """One row per character, as each game sees it: owner's values next to the copies'."""
        _game = ctx.game()
        games = {}
        for name in ("", "client"):
            _game = ctx.game(name)
            games[name or "host"] = _game.read_status() or {}
        host, client = games["host"], games["client"]
        lines = []
        if any("player_id" in game for game in games.values()):
            for who, game in (("host", host), ("guest", client)):
                session, line = game.get("session", {}), game.get("line", {})
                lines.append(f"{who}: {session.get('state', 'unavailable')} port={session.get('port')} "
                             f"world_ready={session.get('world_ready')} player_id={game.get('player_id')} "
                             f"online={line.get('online')} sent={line.get('sent')} received={line.get('received')} "
                             f"{session.get('error', '')}".rstrip())
        host_player = host["player"] if isinstance(host.get("player"), dict) else {}
        client_player = client["player"] if isinstance(client.get("player"), dict) else {}
        if not host_player and not client_player:
            return "\n".join(lines)
        rows = []

        def describe(entry):
            if not entry:
                return "-"
            hp = entry.get("health")
            parts = [f"hp {hp:5.0f}" if isinstance(hp, (int, float)) else "hp     ?"]
            if entry.get("dead"):
                parts.append("DEAD")
            if entry.get("weapon_drawn"):
                parts.append("drawn")
            if any(entry.get("casting") or []):
                parts.append("casting")
            return " ".join(parts)

        host_on_client = (client.get("actors") or {}).get(str(ctx.other_player(client.get("actors") or {})))
        client_on_host = (host.get("actors") or {}).get(str(ctx.other_player(host.get("actors") or {})))
        rows.append(("host's character", describe(host_player), describe(host_on_client)))
        rows.append(("client's character", describe(client_on_host), describe(client_player)))
        # Pair each host NPC with the client copy linked to the same server actor; anything left
        # unpaired on either side is a desync (a copy the host no longer has, or a missing copy).
        copies = {v.get("session_id"): v for v in (client.get("actors") or {}).values() if not v.get("other_player")}
        for npc, owned in sorted((host_player.get("local_actors") or {}).items()):
            copy = copies.pop(owned.get("session_id"), None)
            gap = f"  {distance(owned['position'], copy['actual']):.0f} apart" if copy and owned.get("position") else ""
            mine, theirs = owned.get("identity") or {}, (copy or {}).get("identity") or {}
            # Same name and race, or the copy is a different-looking actor (built from the wrong record).
            wrong = "" if not copy or (mine.get("name"), mine.get("race")) == (theirs.get("name"), theirs.get("race")) \
                else f" WRONG-ACTOR({theirs.get('name') or '?'})"
            label = f"NPC {mine.get('name') or ''} {int(npc):08X}".replace("  ", " ")[:20]
            rows.append((label, describe(owned), (describe(copy) + wrong if copy else "MISSING") + gap))
        for session_id, copy in copies.items():
            rows.append((f"NPC server {session_id}", "GONE on host", describe(copy)))
        lines.append(f"{'':20s} {'HOST game':24s} {'CLIENT game':24s}")
        lines += [f"{who:20s} {h:24s} {c:24s}" for who, h, c in rows]
        return "\n".join(lines)
