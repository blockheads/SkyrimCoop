"""Traps (docs/re/systems/traps.md): who a trap touched and hurt, in each game."""
import math
import time

from ..common import ON_GROUND
from ..comparisons import first_body


class TrapActions:
    def floor_under(ctx, instance, at, above=120.0, below=300.0):
        """The floor under `at` [x, y, z] in that game, as the character controller meets it (a ray down, layer 30):
        its point, or a failure naming what the ray found (nothing, a wall, a ceiling)."""
        x, y, z = at
        start = z + above
        for _ in range(6):  # a surface well above `at` (a beam's top) is passed under: the floor nearest `at`
            for _ in range(10):  # a frame's picks can be spent: the next frame's
                reply = ctx.game(instance).rpc({"cmd": "ray", "from": [x, y, start], "to": [x, y, z - below], "layer": 30}) or {}
                if reply.get("ok"):
                    break
                time.sleep(0.05)
            ray = reply.get("ray") or {}
            # A trigger (a plate's volume: characters pass it) or what no one stands on (a tripwire's rope): looked past.
            if ray.get("hit") and (ray.get("layer") == 12 or ray["normal"][2] < 0.7):
                start = ray["point"][2] - 0.5
                continue
            if not ray.get("hit") or ray["point"][2] < z + 60:
                break
            start = ray["point"][2] - 8
        if not ray.get("hit"):
            raise ctx.failure(f"[{instance or 'host'}] no floor within {below:.0f} below {at}: {reply}")
        if ray["normal"][2] < 0.7:
            raise ctx.failure(f"[{instance or 'host'}] what is under {at} is no floor (normal {ray['normal']}, ref {ray.get('ref', 0):X})")
        return ray["point"]

    def put_player(ctx, instance, at, gap=0.0):
        """That game's player at `at`: [x, y, z] on the floor a ray finds under it (fails if none, never a blind setpos),
        or a reference (hex string) it then stands `gap` units from on a floor the plugin checked with rays, facing it.
        Returns once it stands there, not falling."""
        if isinstance(at, str):
            ctx.player_command(instance, {"cmd": "place", "target": int(at, 16), "distance": gap or 1.0})
            return
        floor = ctx.floor_under(instance, at)
        moved = ctx.game_frame(instance)
        ctx.player_command(instance, {"cmd": "place", "position": [floor[0], floor[1], floor[2] + 2.0]})
        where = lambda: (ctx.actor_place(instance, 0x14) or {}).get("position") or [0, 0, -1e9]
        # The controller moves it a frame later: from a few frames on, on the ground and on that floor.
        ctx.wait_for(f"[{instance or 'host'}] stands on the floor at {[round(v) for v in floor]}",
                     lambda: ctx.game_frame(instance) >= moved + 3 and abs(where()[2] - floor[2]) <= 60
                     and ctx.local_player(instance).get("character_state") == ON_GROUND, 5,
                     explain=lambda: {"at": where(), "character_state": ctx.local_player(instance).get("character_state")})

    def trap_watch(ctx, host_at=None, guest_at=None, seconds=6.0, trap=None, full=True):
        """Both players placed (a place left out: where it is), then `seconds` watched: each game's trap contacts
        (the engine's TESTrapHitEvent, by target) and each player's health before, lowest and after.
        `trap` (hex): only its contacts."""
        games = {"host": "", "guest": "client"}
        if full:
            for instance in games.values():
                ctx.console_on(instance, "player.restoreav health 1000")
            time.sleep(0.5)
        since = {g: ctx.engine_events(i)[1] for g, i in games.items()}
        health = {g: [ctx.player_health(i)] for g, i in games.items()}
        for game, at in (("host", host_at), ("guest", guest_at)):
            if at:
                ctx.put_player(games[game], at)
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            for g, i in games.items():
                health[g].append(ctx.player_health(i))
            time.sleep(0.1)
        seen = {}
        for g, i in games.items():
            seen[g] = {}
            for e in ctx.engine_events(i, since[g])[0]:
                if e["kind"] == "trap_hit" and (trap is None or e["trap"] == int(trap, 16)):
                    key = f"{e['trap']:X} on {e['target']:X}"
                    row = seen[g].setdefault(key, {"start": 0, "stop": 0, "hit": 0, "velocity": e["velocity"], "motion": e["motion"]})
                    row[("start", "stop", "hit")[e["type"]]] += 1
        return {"contacts": seen, "health": {g: [round(v[0], 1), round(min(v), 1), round(v[-1], 1)] for g, v in health.items()}}

    def trap_rounds(ctx, who, at, away, rounds=4, seconds=6.0, health=1000, holder_at=None, gap=0.0, use=None, pull=None, walk_on=None, walk_within=60.0):
        """`walk_on` (a plate, hex): `who` walks onto it from `away` along the navmesh instead of being put on `at`. `pull` (a lever, hex): the other player walks up and pulls it once `who` stands at `at`. `who` (host or guest) put on `at` (a trap's plate) and back to `away`, `rounds` times, with `health` points: the
        hits it took each time (each loss of health between two looks)."""
        instance = "" if who == "host" else "client"
        other = "client" if instance == "" else ""
        ctx.console_on(instance, f"player.setav health {health}")
        # No regeneration while watched: a small hit landing during a walk (a dart's 0.8) is still there to read.
        ctx.console_on(instance, "player.modav healrate -0.7")
        try:
            results = []
            for _ in range(rounds):
                ctx.put_player(instance, away)
                if holder_at:  # off the trigger: it steps on again each round
                    ctx.put_player(other, [away[0] + 80, away[1], away[2]])
                time.sleep(3.0)
                ctx.console_on(instance, f"player.restoreav health {health}")
                time.sleep(0.5)
                # Read from before a walk: its trap may strike on the way in.
                since = {g: ctx.engine_events(g)[1] for g in ("", "client")}
                last, hits = ctx.player_health(instance), []
                samples = [last]  # health before, after the walk or pull, and the lowest: a miss explains itself
                if walk_on:  # along the navmesh, as go_to: a line by input caught on the room (191-615 units short)
                    ctx.reach(instance, walk_on, walk_within, False)  # how near: a plate's trigger can be narrower than 60
                    now = ctx.player_health(instance)
                    samples.append(now)
                    if now < last - 0.5:
                        hits.append(round(last - now, 1))
                    last = now
                else:
                    ctx.put_player(instance, at, gap)
                if holder_at:  # the other player holds the trap's trigger
                    ctx.put_player(other, holder_at)
                if not walk_on:
                    since = {g: ctx.engine_events(g)[1] for g in ("", "client")}
                    last = ctx.player_health(instance)
                    samples = [last]
                if use:  # a lever: `who` walks up and pulls it, by real input
                    ctx.name_handle("trap_lever", {"host": int(use, 16), "guest": int(use, 16)})
                    ctx.use(instance, "trap_lever")
                if pull:  # beside it first (a path from afar may not exist); its darts may land while the pull is confirmed
                    ctx.put_player(other, pull, 120.0)
                    ctx.name_handle("trap_lever", {"host": int(pull, 16), "guest": int(pull, 16)})
                    ctx.use(other, "trap_lever")
                end = time.monotonic() + seconds
                if use or pull:  # what landed meanwhile
                    now = ctx.player_health(instance)
                    samples.append(now)
                    if now < last - 0.5:
                        hits.append(round(last - now, 1))
                    last = now
                while time.monotonic() < end:  # a burn drains a little each frame: its loss adds up to a hit of 0.5 or more
                    now = ctx.player_health(instance)
                    if now < last - 0.5:
                        hits.append(round(last - now, 1))
                        last = now
                    elif now > last:
                        last = now
                    time.sleep(0.03)
                struck = lambda g: [f"{e['target']:X} by {e['cause']:X}" for e in ctx.engine_events(g, since[g])[0]
                                    if e["kind"] == "hit" and e["target"] in (0x14, ctx.other_player_form(g))][:8]
                kinds = lambda g: [f"{e['target']:X}:{('start', 'stop', 'hit')[e['type']]}" for e in ctx.engine_events(g, since[g])[0]
                                   if e["kind"] == "trap_hit"]
                place = (ctx.actor_place(instance, 0x14) or {}).get("position")
                samples.append(min(samples + [ctx.player_health(instance)]))
                results.append({"samples": samples, "hits": hits, "host": kinds("")[:12], "guest": kinds("client")[:12], "ended": place, "struck": {"host": struck(""), "guest": struck("client")}})
            ctx.put_player(instance, away)
        finally:
            ctx.console_on(instance, "player.modav healrate 0.7")
        ctx.console_on(instance, "player.setav health 100")
        return results

    def expect_trap_hurts(ctx, who, at, away, rounds=4, holder_at=None, gap=0.0, use=None, seconds=6.0, pull=None, health=1000, least=None, walk_on=None, walk_within=60.0):
        """`who` stepping on a trap's plate `rounds` times is hurt every time (or in `least` of them: a trap firing at
        random), on its own game (trap_rounds); fails naming
        the rounds it was not, with each game's contacts then."""
        results = ctx.trap_rounds(who, at, away, rounds, seconds=seconds, health=health, holder_at=holder_at, gap=gap, use=use, pull=pull, walk_on=walk_on, walk_within=walk_within)
        missed = [i for i, r in enumerate(results) if not r["hits"]]
        if rounds - len(missed) < (rounds if least is None else least):
            raise ctx.failure(f"[{who}] the trap hurt it in {rounds - len(missed)} of {rounds} rounds; missed {missed}: "
                              f"{[results[i] for i in missed]}")
        return results

    def body_readings(ctx, ids, motion=None):
        """The host's first body of each reference in `ids` (hex) now: {hex: {motion, position}}, for expect_bodies_as_host's
        `like` after a load; with `motion`, fails on a body of another motion type."""
        refs = ctx.world_state("", [int(i, 16) for i in ids])
        readings = {}
        for i in ids:
            body = first_body(refs.get(int(i, 16)))
            if not body:
                raise ctx.failure(f"{i} has no body in the host's game")
            if motion is not None and body["motion"] != motion:
                raise ctx.failure(f"{i} in the host's game: motion {body['motion']}, not {motion}")
            readings[i] = {"motion": body["motion"], "position": body["position"]}
        return readings

    def expect_bodies_as_host(ctx, ids, seconds=5.0, within=20.0, like=None):
        """Each reference in `ids` (hex) has on the guest the host's motion type and place, all through `seconds` (a rock
        the host keeps keyframed is not left to fall there); with `like` (body_readings from before), both games as those
        readings too. Fails naming the reference and the games' readings."""
        def apart(a, b):
            return a["motion"] != b["motion"] or math.dist(a["position"], b["position"]) > within
        def say(body):
            return f"motion {body['motion']} at {[round(v) for v in body['position']]}"
        end = time.monotonic() + seconds
        while True:
            host, guest = ctx.world_state("", [int(i, 16) for i in ids]), ctx.world_state("client", [int(i, 16) for i in ids])
            when = f"{seconds - (end - time.monotonic()):.1f} s in"
            for i in ids:
                h, g = first_body(host.get(int(i, 16))), first_body(guest.get(int(i, 16)))
                if not h or not g:
                    raise ctx.failure(f"{i} has no body in the {'host' if not h else 'guest'}'s game")
                if apart(h, g):
                    raise ctx.failure(f"{i} on the guest: {say(g)}, the host's: {say(h)} ({when})")
                if like and apart(h, like[i]):
                    raise ctx.failure(f"{i} in both games: {say(h)}, before: {say(like[i])} ({when})")
            if time.monotonic() >= end:
                return {i: first_body(host[int(i, 16)])["motion"] for i in ids}
            time.sleep(0.5)

    def rider_meets_trap(ctx, instance, horse, base="7144D", ahead=400.0, aside=500.0, seconds=4.0):
        """The guest's player, riding `horse`, rides onto a trap (`base`: a bear trap, which fires on OnTriggerEnter) the
        host placed `ahead` units before it (the host's player then `aside` units to the right): the guest's game takes
        exactly one hit with no actor cause on the horse (TESHitEvent) and its health drops, and the host's copy shows it; else fails naming
        each game's trap contacts and hits. Returns the health before and after."""
        if instance not in ("client", "guest"):
            raise ctx.failure(f"rider_meets_trap: the rider is the guest's player (the host's stages the trap), not {instance!r}")
        placement = ctx.player_snapshot("client").get("placement") or {}
        at, heading = placement["position"], placement["rotation"][2]
        # Skyrim's heading: 0 north (+y), clockwise.
        spot = [at[0] + ahead * math.sin(heading), at[1] + ahead * math.cos(heading), at[2]]
        ctx.put_player("", spot)
        trap = ctx.place_object(base)
        ctx.put_player("", [spot[0] + aside * math.cos(heading), spot[1] - aside * math.sin(heading), spot[2]])
        owner, copy = ctx.resolve(horse, "client"), ctx.resolve(horse, "")

        def health(game, form):
            value = (ctx.actor_state(game, form).get("values") or {}).get("health")
            if value is None:
                raise ctx.failure(f"[{game or 'host'}] no health read for the horse {form:X}")
            return value
        before = health("client", owner)
        since = {g: ctx.engine_events(g)[1] for g in ("", "client")}
        ctx.hold_key("client", "w", seconds)

        def events(game, kind):
            return [e for e in ctx.engine_events(game, since[game])[0] if e["kind"] == kind]
        hits = lambda: [e for e in events("client", "hit") if e["target"] == owner]
        def readout():
            causes = [f"by {e['cause']:X}" for e in hits()]
            contacts = {g or "host": [f"{e['trap']:X} on {e['target']:X}:{('start', 'stop', 'hit')[e['type']]}"
                                      for e in events(g, "trap_hit")][:6] for g in ("", "client")}
            return f"health {health('client', owner)} of {before}, trap {trap}, hits on the horse {causes}, contacts {contacts}"
        ctx.wait_for("[client] the trap hurts the horse", lambda: hits() and health("client", owner) < before - 0.5, 5, explain=readout)
        after = health("client", owner)
        ctx.wait_for("[host] its copy of the horse shows the hit", lambda: abs(health("", copy) - after) < 1, 5,
                     explain=lambda: f"copy {health('', copy)}, owner {after}")
        # Read after the copy's wait: a second hit by then shows. A trap's has no actor cause (DoTrap1 37509's HitData).
        if [e["cause"] for e in hits()] != [0]:
            raise ctx.failure(f"[client] the horse took {len(hits())} hits, not one with no actor cause: {readout()}")
        return {"before": before, "after": after}

    def world_projectiles(ctx, instance, reset=False):
        """How many projectiles of the world's objects (a dart trap) that game sent (the host) or launched (a guest)."""
        counters = (ctx.player_command(instance, {"cmd": "counters", "reset": reset}) or {}).get("counters") or {}
        return {name: c["count"] for name, c in counters.items() if name.startswith("world projectiles")}

    def other_player_form(ctx, instance):
        """That game's copy of the other player (0: none)."""
        try:
            return ctx.other_player(ctx.actors_on(instance)) or 0
        except Exception:
            return 0

    def player_effects(ctx, instance):
        """That game's player's active effects: spell, effect, caster, magnitude, elapsed of duration."""
        return [{k: (f"{v:X}" if isinstance(v, int) and k in ("spell", "effect", "caster") else v) for k, v in e.items()}
                for e in ctx.player_snapshot(instance).get("effects") or []]
