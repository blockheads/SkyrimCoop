"""Actions for the co-op harness."""
import contextlib
import math
import os
import time
from ..comparisons import is_close
from ..common import CREATED_ID, STAGE_DEPTH
from ..errors import TestFailure
from ..evidence import until
from ..game import between_visits
from ..comparisons import distance


class ActorsActions:
    def host_npc_state(ctx, npc):
        return ctx.local_player("").get("local_actors", {}).get(str(npc), {})


    def host_world(ctx, form_id):
        _game = ctx.game('')
        return ((_game.read_status() or {}).get("world") or {}).get(str(form_id)) or {}


    def copy_of(ctx, instance, session_id, timeout=15):
        """The form id of the copy, in that game, of the actor with this session id."""
        return ctx.wait_on(instance, f"shows server actor {session_id:X}",
                       lambda actors: next((int(a) for a, s in actors.items()
                                            if s.get("session_id") == session_id and s.get("has_3d")), None), timeout)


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
        """The host spawns an NPC on the stage (or at `goal`): (host ref id, session id, the client's copy).
        Restrained, it stays there (an NPC otherwise walks up to greet the players)."""
        before = set(ctx.local_player("").get("local_actors", {}))
        wanted_base = int(base, 16) if isinstance(base, str) else int(base)
        ctx.console_on("", f"player.placeatme {base} 1")
        def created():
            actors = ctx.local_player("").get("local_actors", {})
            added = [int(k) for k in actors if k not in before and int(k) >= CREATED_ID]
            exact = [aid for aid in added if (actors[str(aid)].get("identity") or {}).get("base") == wanted_base]
            if exact:
                return exact
            # Leveled bases (e.g. LvlBanditBoss 0x3DF17) resolve to a temporary TESNPC base (>= CREATED_ID); verify via npc_templates.
            matched = []
            for aid in added:
                if (actors[str(aid)].get("identity") or {}).get("base", 0) < CREATED_ID:
                    continue
                tpl = ctx.player_command("", {"cmd": "npc_templates", "actor": aid}) or {}
                if tpl.get("original") == wanted_base or any(f.get("id") == wanted_base for f in tpl.get("forms") or ()):
                    matched.append(aid)
            return matched
        npc = int(next(iter(ctx.wait_for("[host] new NPC loaded", created, 15))))
        try:
            # Unassigned, it reads -1.
            session_id = ctx.wait_for("[host] NPC has a session id",
                                  lambda: (sid := ctx.host_npc_state(npc).get("session_id")) is not None and sid >= 0 and (sid,), 10)[0]
            if restrained:
                ctx.console_on("", f"{npc:08X}.setrestrained 1")
            goal = goal or ctx.stage_spot()
            ctx.place("", f"{npc:08X}", goal, ctx.host_npc_state(npc)["position"])
            ctx.wait_for("[host] NPC on the stage", lambda: distance(ctx.host_npc_state(npc)["position"][:2], goal[:2]) < 40
                     and abs(ctx.host_npc_state(npc)["position"][2] - goal[2]) < 60, 10)
            copy = ctx.copy_of("client", session_id)
            ctx.wait_on("client", "its copy on the stage",
                    lambda actors: distance((actors.get(str(copy), {}).get("actual") or [1e9, 1e9])[:2], goal[:2]) < 60, 10)
            return npc, session_id, copy
        except BaseException:
            with contextlib.suppress(TestFailure):
                ctx.console_on("", f"{npc:08X}.disable")
                ctx.console_on("", f"{npc:08X}.markfordelete")
            raise


    def spawn_beside_host(ctx, base):
        """The host spawns an NPC where it stands, in any cell (spawn_host_npc's stage is the home cell's); returns it once
        it has a session id and the client shows its copy."""
        before = set(ctx.local_player("").get("local_actors", {}))
        ctx.console_on("", f"player.placeatme {base} 1")
        npc = int(next(iter(ctx.wait_for("[host] the new NPC spawns", lambda: set(ctx.local_player("").get("local_actors", {})) - before, 15))))
        session_id = ctx.wait_for("[host] the new NPC gets a session id",
                              lambda: (sid := ctx.host_npc_state(npc).get("session_id")) is not None and sid >= 0 and (sid,), 10)[0]
        ctx.copy_of("client", session_id)
        return npc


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
        ctx.wait_for(f"[host] {npc:X} is in the home cell", lambda: ctx.host_npc_state(npc).get("session_id", -1) >= 0, 10)
        ctx.freeze("", npc)
        ctx.player_command("", {"cmd": "move_actor", "actor": npc, "position": goal})
        try:
            ctx.wait_for(f"[host] {npc:X} stands on the stage", lambda: distance(ctx.host_npc_state(npc)["position"][:2], goal[:2]) < 40, 5)
        except TestFailure:
            raise ctx.failure(f"[host] {npc:X} is not on the stage {[round(x) for x in goal]}: {ctx.host_world(npc).get('placement')}")
        ctx.freeze("", npc)  # again: its character controller exists now
        copy = ctx.copy_of("client", ctx.host_npc_state(npc)["session_id"])
        ctx.wait_on("client", f"its copy of {npc:X} on the stage",
                lambda actors: distance((actors.get(str(copy), {}).get("actual") or [1e9, 1e9])[:2], goal[:2]) < 60, 10)
        if not frozen:
            ctx.freeze("", npc, False)
        return copy


    def release_host_npc(ctx, npc):
        """Sends a staged NPC back where the game placed it and thaws it; the client's (its own reference, shown as a
        copy) follows the host's there. Thawed once there: an unloaded actor's AI walks it on in jumps."""
        ctx.player_command("", {"cmd": "move_actor", "actor": npc, "home": True})
        ctx.wait_for(f"[host] {npc:X} has gone home", lambda: not ctx.host_npc_state(npc), 10)
        try:
            ctx.copy_follows_host(npc, "goes home with the host's")
        finally:
            ctx.freeze("", npc, False)


    def actor_place(ctx, instance, actor):
        """Where that game has the actor, loaded or not ({} if it has none): cell, worldspace, position, has_3d,
        disabled, deleted, and whether it is a copy there."""
        _game = ctx.game(instance)
        response = _game.rpc({"cmd": "actor_place", "actor": actor}) or {}
        return response if response.get("ok") else {}


    def copy_follows_host(ctx, npc, what, timeout=10):
        """The client's reference of the host's NPC is where the host's is (its cell, within 64 units) and as enabled,
        and still a copy; or it has gone: collected by its engine, or hidden where the client still has that place.
        Never left behind as the client's own (copy-contract.md, "When the owner's actor goes away")."""
        def follows():
            host, client = ctx.actor_place("", npc), ctx.actor_place("client", npc)
            if host and not client:
                return True
            if host and client["copy"] and client["disabled"] and not client["has_3d"]:
                return client
            return (host and client and client["copy"] and client["cell"] == host["cell"]
                    and distance(client["position"], host["position"]) < 64 and client["disabled"] == host["disabled"]
                    and client)
        try:
            return ctx.wait_for(f"[client] its {npc:X} {what}", follows, timeout)
        except TestFailure:
            raise ctx.failure(f"[client] its {npc:X} did not follow the host's ({what}): host {ctx.actor_place('', npc)}, "
                              f"client {ctx.actor_place('client', npc)}")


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
        if all(ctx.player_command(instance, {"cmd": "heap"})["recording"] for instance in ("", "client")):
            return False
        os.environ["SKYRIMCOOP_HEAP_HISTORY"] = str(millions)
        try:
            ctx.restart_duo()
        finally:
            os.environ.pop("SKYRIMCOOP_HEAP_HISTORY", None)
        return True


    def expect_stack_extra(ctx, instance, holder, item, extra, beside=None, timeout=15):
        """Some stack of `item` on `holder` in that game holds extra data of type `extra` (harness stack_extras; 22
        worn, 61 cannot wear, 142 leveled item base), within `timeout`; with `beside`, another stack holds exactly
        those types (its twin once un-worn). Its stacks' types."""
        def held():
            reply = ctx.game(instance).rpc({"cmd": "stack_extras", "object": holder, "item": item}, timeout=10) or {}
            stacks = [stack["types"] for stack in reply.get("stacks", [])]
            with_extra = [types for types in stacks if extra in types]
            twin = beside is None or any(sorted(types) == sorted(beside) for types in stacks if extra not in types)
            return with_extra and twin and stacks
        what = f" beside one of {beside}" if beside is not None else ""
        return ctx.wait_for(f"[{instance or 'host'}] {holder:X}'s {item:X} has a stack with extra {extra}{what}", held, timeout)


    def expect_no_double_free(ctx, instance):
        """That game freed no engine block twice since boot (harness heap; HeapHistory::DoubleFree). The games must
        have booted counting them: count_double_frees first (or duo_start heap_history=2)."""
        heap = ctx.player_command(instance, {"cmd": "heap"})
        if not heap["recording"]:
            raise ctx.failure(f"[{instance or 'host'}] the heap history is off: call count_double_frees first")
        if heap["double_frees"]:
            raise ctx.failure(f"[{instance or 'host'}] {heap['double_frees']} engine block(s) freed twice "
                              "(the plugin log's DOUBLE FREE lines name both frees)")
        return True


    def queued_clip_loads(ctx, instance):
        """That game's queued clip loads: stage (pending, loading, finished), kind (the clip set: 3 action, 4 instant,
        47 a movement idle's), live, process owner or private copy reader, lock and callback lifetime."""
        reply = ctx.player_command(instance, {"cmd": "clip_loads"})
        if instance in getattr(ctx, "CLIP_LOADS_HELD", ()) and not reply["held"]:
            raise ctx.failure(f"[{instance or 'host'}] animation file job resumed during the observation")
        return reply["loads"]


    def wait_clip_load(ctx, instance, kind=47, timeout=30, more_than=0):
        """Waits for more than `more_than` live clip loads of that set kind queued in that game (hold_clip_loads
        first); returns them."""
        def queued():
            loads = [load for load in ctx.queued_clip_loads(instance) if load["live"] and load["kind"] == kind]
            return len(loads) > more_than and loads
        return ctx.wait_for(f"[{instance or 'host'}] a new queued clip load into set {kind}", queued, timeout)


    def copy_goes_while_turn_loads(ctx, base="000A2C8E"):
        """The host's NPC turns to walk (its movement idle's clips, kind 47: NPC_TurnToWalk...) and goes the moment the
        guest's copy queued that load: spawned facing away from the host's player, force-greeted, then removed once the
        copy is gone in the guest's game. hold_clip_loads on the guest first. Returns the guest's copy."""
        npc, _, copy = ctx.spawn_host_npc(base, restrained=True)
        # Its owner on the graph stream: what the copy replays, the turn's load included.
        ctx.wait_for(f"[host] {npc:X} recorded on its graph stream", lambda: any(
            actor["form"] == npc and actor["role"] == "owner"
            for actor in ctx.graph_stream(ctx.game(""), {}).get("actors", [])), 15)
        player, at = ctx.local_player("")["position"], ctx.host_npc_state(npc)["position"]
        away = math.degrees(math.atan2(at[0] - player[0], at[1] - player[1])) % 360  # z: 0 north, 90 east
        ctx.console_on("", f"{npc:08X}.setangle z {away:.1f}")  # its back to the host's player

        def turns():
            return {load["reader"] for load in ctx.queued_clip_loads("client")
                    if load["live"] and load["kind"] == 47 and load.get("copy") == copy
                    and load["owner_gone"] is False and load["callback_held"] is True}

        def gone():
            # actor_place() collapses a missed reply and a collected actor to the same empty result.
            row = ctx.game("client").rpc({"cmd": "actor_place", "actor": copy}) or {}
            return row.get("error") == "no such actor" or (row.get("ok") and row["deleted"] and not row["has_3d"])

        # One outstanding reader per actor and slot. Let a spawn idle finish before asking for the turn.
        if turns():
            ctx.hold_clip_loads("client", False)
            ctx.wait_for("[client] the copy's initial movement idle loads", lambda: not turns(), 15)
            ctx.hold_clip_loads("client")
        ctx.console_on("", f"{npc:08X}.setrestrained 0")
        ctx.force_greet("", npc)
        readers = ctx.wait_for(f"[client] a turn reader for copy {copy:X}", turns, 30)
        ctx.remove_host_npc(npc)
        ctx.wait_for("[client] the copy is gone", gone, 10)
        if not readers <= turns():
            raise ctx.failure(f"[client] copy {copy:X} lost its queued turn reader on deletion")
        return copy


    def expect_clip_loads_hold_live_locks(ctx, instance):
        """No queued clip load in that game holds a gone actor's lock: the manager takes it before the load's callback
        (63997), and a lock in freed memory spins its job forever (the guest's freeze of 2026-11-16)."""
        gone = [load for load in ctx.queued_clip_loads(instance) if load["live"] and load["owner_gone"]]
        if gone:
            raise ctx.failure(f"[{instance or 'host'}] queued clip loads hold a released lock: "
                              + ", ".join(f"set {x['kind']} of {x.get('copy') or x['owner']:X} ({x['stage']})" for x in gone))
        return True


    def expect_instant_callbacks_held(ctx, instance, seconds=45, loads=2):
        """Watch instant callbacks until at least 'loads' copy readers have been queued and 'seconds' elapsed.
        A replaced callback is freed by 39731 and called by 63997 when the job resumes. Check process slots too."""
        start, seen = time.monotonic(), set()
        while (elapsed := time.monotonic() - start) < seconds or len(seen) < loads:
            instant = [load for load in ctx.queued_clip_loads(instance) if load["live"] and load["kind"] == 4]
            for load in instant:
                if load["callback_held"] is None:
                    raise ctx.failure(f"[{instance or 'host'}] could not identify a queued instant callback's owner")
                if not load["callback_held"]:
                    owner = load.get("copy") or load["owner"]
                    raise ctx.failure(f"[{instance or 'host'}] {elapsed:.0f} s in, {owner:X} lost a queued instant callback")
            readers = {load["reader"] for load in instant if "reader" in load}
            if seen - readers:
                raise ctx.failure(f"[{instance or 'host'}] a queued instant reader disappeared while held")
            seen = readers
            if elapsed > seconds + 120:
                raise ctx.failure(f"[{instance or 'host'}] only {len(seen)} instant copy loads queued in {elapsed:.0f} s")
            frame = ctx.game_frame(instance)  # the next sample a few game frames on
            ctx.wait_for(f"[{instance or 'host'}] its game runs on", lambda: ctx.game_frame(instance) >= frame + 15, 10)
        ctx.hold_clip_loads(instance=instance, held=False)
        ctx.wait_for(f"[{instance or 'host'}] every queued instant clip load reports back", lambda: not any(
            load["live"] and load["kind"] == 4 for load in ctx.queued_clip_loads(instance)), 60)
        return {"instant_loads": len(seen)}


    def host_npc_health(ctx, npc):
        return ctx.host_npc_state(npc).get("health")


    def hit_lands(ctx, npc, before, what, timeout=2.0):
        """The host's real NPC loses health within `timeout`: the hit landed and its owner applied it."""
        return ctx.wait_for(f"[host] {what} lands", lambda: (h := ctx.host_npc_health(npc)) is not None and h < before - 0.5 and h,
                        timeout)


    def copy_health_matches(ctx, npc, copy):
        ctx.wait_on("client", "the copy shows the host NPC's health",
                lambda actors: is_close(actors.get(str(copy), {}).get("health"), ctx.host_npc_health(npc)), 5)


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
        status = {label: ctx.game(instance).read_status() or {} for label, instance in games.items()}
        names = {}
        for label, instance in games.items():
            actors = status[label].get("actors") or {}
            other = actors.get(str(ctx.other_player(actors))) or {}
            state = status[label].get("game") or {}
            names[label] = {"character": ctx.player_command(instance, {"cmd": "player_record"})["record"]["name"],
                            "other_copy": (other.get("identity") or {}).get("name"),
                            "roster": sorted(p["name"] for p in state.get("players") or []),
                            "party_panel": sorted(ctx.session_ui(instance)["party"])}
        copies = {c.get("session_id"): c for c in (status["guest"].get("actors") or {}).values() if not c.get("other_player")}
        npcs = {}
        for npc, owned in ((status["host"].get("player") or {}).get("local_actors") or {}).items():
            if copy := copies.get(owned.get("session_id")):
                npcs[f"{int(npc):08X}"] = [(owned.get("identity") or {}).get("name"), (copy.get("identity") or {}).get("name")]
        names["npcs"] = npcs
        return names


    def party_names_wrong(ctx, names, *, panels=("host", "guest")):
        """What `party_names` shows wrongly: a copy or list that disagrees with the character's real name."""
        wrong = []
        for label, other in (("host", "guest"), ("guest", "host")):
            character = names[other]["character"]
            if not character:
                wrong.append(f"the {other}'s character has no name")
            seen = names[label]
            if (seen["other_copy"] or "").lower() != character.lower():
                wrong.append(f"the {other}'s copy on the {label} shows {seen['other_copy']!r}, its character is {character!r}")
            if seen["roster"] != [character]:
                wrong.append(f"the {label}'s roster lists {seen['roster']}, the {other}'s character is {character!r}")
            if (label in panels or seen["party_panel"]) and seen["party_panel"] != [character]:
                wrong.append(f"the {label}'s party panel shows {seen['party_panel']}, the {other}'s character is {character!r}")
        wrong += [f"NPC {npc} is {owner!r} on the host, {copy!r} on the guest"
                  for npc, (owner, copy) in names["npcs"].items() if (owner or "").lower() != (copy or "").lower()]
        return wrong


    def expect_names_agree(ctx, seconds=5.0, *, panels=("host", "guest")):
        """Require the panels woken by this event. Every visible row must agree even on a quiet HUD."""
        ended = time.monotonic() + seconds
        while wrong := ctx.party_names_wrong(names := ctx.party_names(), panels=panels):
            if time.monotonic() >= ended:
                raise ctx.failure("names disagree: " + "; ".join(wrong))
            time.sleep(0.2)
        return names


    def disconnect_client(ctx):
        """The client leaves the session like a player quitting."""
        ctx.player_command("client", {"cmd": "disconnect"})
        ctx.wait_for("[guest] back in the solo game or main menu",
                     lambda: between_visits(ctx.guest.read_status() or {}), 120)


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

