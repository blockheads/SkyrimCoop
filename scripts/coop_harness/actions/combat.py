"""Actions for the co-op harness."""
import json
import math
import re
import time
from contextlib import contextmanager, nullcontext
from pathlib import Path

from .. import probes
from ..checks import Missing, combat, death, magic
from ..evidence import check, observing, require_reading, sample, until
from ..game import player_loaded
from .actors import copy_reading, discard_spawn
from .magic import counters, frame, reading, status
from .physics import GAMES, dead_flag, pressing
from ..checks.actors import staged
from ..checks.pairs import KILL_MOVE_APART
from ..common import (
    CAMERA_STATES,
    CHARACTER_LAYER,
    FIREBOLT,
    IRON_SWORD,
    KILL_MOVE_ALIGN_S,
    KILL_MOVE_BLOW_WINDOW,
    KILL_MOVE_SETTLE_S,
    TRUNK_BONES,
    MELEE_GAP,
    ON_GROUND,
    TEST_HOME,
    UNRELENTING_FORCE,
    UNRELENTING_FORCE_WORDS,
    TURN_UN_DISINTEGRATE,
    WOLF,
)
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..comparisons import body_problems
from ..utilities import log
from ..objects import AnimTrace, DYNAMIC_MOTIONS, RagdollTrace

# The kill move table (scripts/re/kill_moves.py --rows) and the weapons its rows name; dual wield is left out:
# kill_move_on equips one hand.
KILL_MOVE_TABLE = json.loads((Path(__file__).resolve().parents[1] / "kill_moves.json").read_text())
KILL_MOVE_LOG = TEST_HOME / "kill-moves.jsonl"
KILL_MOVE_WEAPONS = {"hands": 0, "dagger": 0x1397E, "sword": IRON_SWORD, "war axe": 0x13790, "mace": 0x13982,
                     "greatsword": 0x1359D, "battleaxe": 0x13980, "warhammer": 0x13981}
BODY_LAYERS = (CHARACTER_LAYER, 32)  # characters and lying bodies


def kill_blow(trace, game, who="victim"):
    """The victim's blow on that game: its clip's KillActor, or its KillMoveEnd for a clip without one (vanilla
    pa_KillMove2HMSlash: KillMoveEnd's handler 38614 queues the kill; kill-moves.md)."""
    return trace.find(game, who, "KillActor") or trace.find(game, who, "KillMoveEnd")


def ragdoll_fall(bodies, game, actor, blow):
    """kill_move_ragdoll's numbers for one game: the traced ragdoll from its clip's KillActor (`blow`)."""
    frames = bodies.frames(game, actor)
    if not blow or not frames:
        return {"blow": bool(blow), "frames": len(frames)}
    t0 = blow["time"]
    after = [(f["t"] / 1e6 - t0, f) for f in frames if f["t"] / 1e6 >= t0]
    first = lambda test: next((round(t, 2) for t, f in after if test(f)), None)
    pelvis = [(t, f["pelvis"]) for t, f in after if f.get("pelvis")]
    out = {"dead_s": first(lambda f: f.get("dead")),
           "dynamic_s": first(lambda f: any((b or {}).get("motion") in DYNAMIC_MOTIONS for b in f["bodies"]))}
    if pelvis:
        out["still_s"] = next((round(t, 2) for t, p in pelvis if math.dist(p, pelvis[0][1]) > 1.0), None)
        early = [math.dist(a[1], b[1]) for a, b in zip(pelvis, pelvis[1:]) if b[0] < 1.0]
        out["jump"] = round(max(early, default=0.0), 1)
        out["travel"] = round(math.dist(pelvis[0][1], pelvis[-1][1]), 1)
    out["speed"] = round(max((math.hypot(*b["velocity"]) for _, f in after for b in f["bodies"] if b and b.get("velocity")), default=0.0))
    measure = bodies.measure(game, actor)
    if measure:
        out["flickers"] = sum(len(v["flickers"]) for v in measure["series"].values())
        out["turns"] = max(v["worst"] for v in measure["series"].values())
        out["stray"] = round(measure["stray"], 1)
    asleep = [not any((b or {}).get("awake") for b in f["bodies"]) for _, f in after]
    out["rest_s"] = next((round(after[i][0], 1) for i in range(len(after)) if after[i][1].get("dead") and all(asleep[i:])), None)
    return out


def kill_move_apart(trace, attacker, other):
    """Compare simultaneous poses by each game's own clip time, after the slide or, for a short clip, through it."""
    blows = {g: kill_blow(trace, g) for g in (attacker, other)}
    return combat.separation(trace.entries, blows, attacker, other, KILL_MOVE_ALIGN_S, KILL_MOVE_SETTLE_S)


class CombatActions:

    def equip_weapon(ctx, instance, item):
        """That game's player gets `item` (a form id) and holds it in its hand; 0 is bare hands."""
        if item:
            ctx.equip_in_hand(instance, [f"player.additem {item:08X} 1", f"player.equipitem {item:08X}"], item, "holds the weapon")
            return
        def hands():
            return (ctx.player_snapshot(instance).get("state") or {}).get("hands")

        held = hands()
        if not isinstance(held, list) or len(held) != 2:
            raise Inconclusive(f"[{instance or 'host'}] no hands in snapshot: {held}")
        if any(held) and not (ctx.game(instance).rpc({"cmd": "lower_hands"}) or {}).get("ok"):
            raise Inconclusive(f"[{instance or 'host'}] lower_hands refused")
        until(ctx, f"[{instance or 'host'}] both hands are empty", hands,
              lambda pair: combat.expected(combat.ids(pair, "hands", 2), [0, 0], "hands"), 5, setup=True)


    def kill_move_exchange(ctx, copies, first=None):
        """Run both swings: {crossed, paired}. Crossed or not, one pair plays out on both games and one player wins;
        with one pair (R2) its attacker. No pair at all fails."""
        until(ctx, "both players are up", lambda: down_states(ctx), death.both_up, 40, setup=True)
        for game in GAMES:
            ctx.console_on(game, "player.restoreav health 10000")
            ctx.draw(game)
        ctx.place_before("", copies[""], MELEE_GAP + 40)
        for game in GAMES:
            ctx.console_on(game, f"player.damageav health {player_health(ctx, game) - 3:.3f}")
        for game in GAMES:
            copy_near_death(ctx, game, copies[game], 10, 5)
        actors = {g: {0x14: "player", copies[g]: "other"} for g in GAMES}
        with AnimTrace(ctx, "kill-moves-cross", actors, video=False) as trace:
            paired, problems = combat.exchange(cross_swings(ctx, trace, copies, first) or {})
            if problems:
                raise ctx.failure("the two swings: " + "; ".join(problems))
            down = watch_exchange(ctx)
            winner, loser = sorted(GAMES, key=down.get)
            check(ctx, "the only pair's attacker wins" if len(paired) == 1 else "one of the crossed pairs wins",
                  dict(paired=paired, winner=winner), lambda row: combat.exchange_winner(row["paired"], row["winner"]))
            trace.wait_state(loser, "player", "kill_move", True, 1, after=trace.start)
            until(ctx, "the winner's copy stands where the winner does",
                  lambda: winner_positions(ctx, winner, loser, copies),
                  lambda row: combat.together(row, KILL_MOVE_APART), 3)
            check_bodies(ctx, "copy after crossed kill moves", copies)
        return dict(crossed=len(paired) == len(GAMES), paired=[game or "host" for game in paired])


    def kill_move_on(ctx, attacker, base, weapon, behind=False, watch=6.0, strict=False, rest=True, at=None, bearing=None, perks=(), fighting=False, healthy=False):
        """One swing from the kill move table. Preserve measurements even for a plain swing. `healthy`: the victim keeps its
        health and the blow is made strong enough to kill it."""
        other = "client" if attacker == "" else ""
        npc, _, copy = ctx.spawn_host_npc(base, restrained=not fighting, goal=at)
        victims = {"": npc, "client": copy}
        report = dict(attacker=attacker or "host", weapon=f"{weapon:X}", behind=behind, action=None, problems=[])
        added, armed, strong = [], False, False
        try:
            if fighting:
                ctx.god_mode(attacker, True)
                ctx.console_on("", f"{npc:08X}.startcombat {0x14 if attacker == '' else ctx.client_on_host():X}")
            killers = {attacker: 0x14, other: player_copy(ctx, other)}
            for perk in perks:
                ctx.console_on(attacker, f"player.addperk {perk}")
                added.append(perk)
            ctx.sheathe(attacker)
            ctx.equip_weapon(attacker, weapon)
            armed = bool(weapon)
            if healthy:
                strong = True
                ctx.console_on(attacker, f"player.modav attackdamagemult {FATAL_BLOW}")
            ctx.draw(attacker)
            stage_pair(ctx, report, attacker, other, victims, bearing, behind, healthy)
            trace_pair(ctx, report, attacker, other, killers, victims, watch)
            if rest:
                survey_ragdolls(ctx, report, victims)
            walk_after_pair(ctx, report, attacker)
        except (Missing, Inconclusive) as error:
            if report["problems"]:
                raise ctx.failure(" | ".join(report["problems"] + [str(error)])) from error
            lost = Inconclusive(f"kill move {report['action']}: {error}")
            lost.action = report["action"]  # None: the swing was never staged
            raise lost from error
        finally:
            if fighting:
                with cleanup(ctx):
                    ctx.god_mode(attacker, False)
            if strong:
                with cleanup(ctx):
                    ctx.console_on(attacker, f"player.modav attackdamagemult -{FATAL_BLOW}")
            for perk in added:
                with cleanup(ctx):
                    ctx.console_on(attacker, f"player.removeperk {perk}")
            if armed:
                with cleanup(ctx):
                    ctx.console_on(attacker, f"player.removeitem {weapon:08X} 1")
            discard_spawn(ctx, npc)
        if strict:
            check(ctx, f"kill move with {weapon:X}", report, combat.strict_pair)
        return report


    def kill_move_ragdoll(ctx, attacker, base, weapon, behind=False, alone=False, seconds=12.0):
        """A kill move on a restrained NPC (`attacker` "" the host, "client" the guest), its victim's ragdoll traced every
        frame on each game: how it falls, against the same in one game with no session (`alone`, after
        vanilla_start(plugin=true): our hooks load but no session runs). Per game, from the victim's clip's KillActor:
        dead_s, dynamic_s (first frame a ragdoll body is dynamic), still_s (how long the pelvis then stayed within a unit),
        jump (its most in one frame in the first second), speed (body peak, units/s), flickers, turns (worst second),
        stray, rest_s and travel (pelvis, blow to rest)."""
        games = ("",) if alone else ("", "client")
        if alone:
            npc = spawn_alone(ctx, base)
            ctx.console_on("", f"{npc:08X}.setrestrained 1")
            victim = {"": npc}
        else:
            npc, _, copy = ctx.spawn_host_npc(base, restrained=True)
            victim = {"": npc, "client": copy}
        report = {"attacker": "alone" if alone else attacker or "host", "weapon": f"{weapon:X}", "action": None}
        try:
            ctx.sheathe(attacker)
            ctx.equip_weapon(attacker, weapon)
            ctx.draw(attacker)
            health = measured((ctx.actor_snapshot("", npc).get("values") or {}).get("health"), "victim health")
            ctx.console_on("", f"{npc:08X}.damageav health {health - 3:.0f}")
            def wounded():
                actor = ctx.actor_snapshot(attacker, victim[attacker])
                return dict(health=(actor.get("values") or {}).get("health"),
                            rotation=(actor.get("placement") or {}).get("rotation"))

            victim_row = until(ctx, "the victim is one hit from death on the attacker's game", wounded,
                               lambda row: combat.nearly_dead(row["health"], 5, strict=True), 5, setup=True)
            facing = heading(victim_row)

            ctx.place_before(attacker, victim[attacker], MELEE_GAP, facing + (180 if behind else 0))
            if not alone:
                ctx.place_before("client" if attacker == "" else "", victim["client" if attacker == "" else ""], 300, 90)
            until(ctx, "a blow now is a kill move", lambda: kill_opportunity(ctx, attacker, victim[attacker]),
                  combat.ready_to_kill, 5, setup=True)

            watched = {game: {victim[game]: "victim"} for game in games}
            watched[attacker][0x14] = "attacker"
            with AnimTrace(ctx, "kill-move-ragdoll", watched, video=False) as trace, \
                    RagdollTrace(ctx, "kill-move-ragdoll", {game: {victim[game]: "victim"} for game in games}) as bodies:
                with pressing(ctx, attacker, "right"):
                    started = trace.wait_state(attacker, "attacker", "kill_move", True, 3)
                action = trace.action_before(started)
                report["action"] = action and action["event"]
                until(ctx, "the victim dies on every game", lambda: {g: dead_flag(ctx, g, victim[g]) for g in games},
                      combat.both_dead, 12)
                end = time.monotonic() + seconds
                while time.monotonic() < end:
                    bodies.take()
                    trace.take()
                    if all((f := bodies.frames(g, victim[g])) and f[-1].get("dead") and not any((b or {}).get("awake") for b in f[-1]["bodies"])
                           for g in games):
                        break
                    time.sleep(0.2)
                trace.take()
            for game in games:
                report[game or "host"] = ragdoll_fall(bodies, game, victim[game], kill_blow(trace, game))
            return report
        finally:
            if weapon:
                with cleanup(ctx):
                    ctx.console_on(attacker, f"player.removeitem {weapon:08X} 1")
            discard_spawn(ctx, npc)

    def kill_move_table(ctx, attacker, victims=(), tries=2):
        """`attacker`'s player ("" the host, "client") swings through the kill move table (kill_moves.json, made by
        scripts/re/kill_moves.py --rows: the kill moves a normal swing can pick per victim, weapon and side) with
        kill_move_on, `victims` (names) or all. A row is swung until each of its kill moves played, `tries` swings per
        kill move at most; each swing's report is appended to build/coop-test/kill-moves.jsonl. Returns {played: {event: [each time's problems]}, unpaired: rows that never paired, missed:
        kill moves never picked}."""
        played, unpaired = {}, []
        KILL_MOVE_LOG.parent.mkdir(parents=True, exist_ok=True)
        rows = [row for row in KILL_MOVE_TABLE if row["weapon"] in KILL_MOVE_WEAPONS and (not victims or row["victim"] in victims)]
        rows.sort(key=lambda row: -len(row["events"]))  # the rows with most kill moves first: fewer rows left to swing
        for row in rows:
            what = f"{row['victim']}, {row['weapon']}{' from behind' if row['behind'] else ''}{' with perks' if row['perks'] else ''}"
            swung = 0
            while any(event not in played for event in row["events"]) and swung < tries * len(row["events"]):
                swung += 1
                try:
                    report = ctx.kill_move_on(attacker=attacker, base=row["base"], weapon=KILL_MOVE_WEAPONS[row["weapon"]],
                                              behind=row["behind"], perks=row["perks"])
                except (Inconclusive, GameCrash):
                    raise
                except TestFailure as failure:  # one row's stop is said with the rest, not the table's end
                    unpaired.append(f"{what}: {failure}")
                    ctx.unstage()
                    break
                log(f"[{report['attacker']}] {what}: {report['action'] or 'no kill move'}, apart {report.get('apart')}, "
                    f"problems {report['problems']}")
                with KILL_MOVE_LOG.open("a") as out:  # each swing kept, also when the run is cut short
                    out.write(json.dumps({"row": what, **report}) + "\n")
                if report["action"]:
                    played.setdefault(report["action"], []).append([f"{what}: {problem}" for problem in report["problems"]])
                elif swung >= len(row["events"]) and not any(event in played for event in row["events"]):
                    unpaired.append(f"{what} (check {report.get('check')})")
                    break
        missed = sorted({event for row in rows for event in row["events"]} - set(played))
        return {"played": played, "unpaired": unpaired, "missed": missed}

    def combat_watch(ctx, npc, seconds=5.0, every=0.33, sight=None):
        """An NPC of the host's in a fight, over time: its gap to its target, how far the target's predicted place (what its
        close movement reads) is off the target's real one, the target's path follower and the close movement branch.
        `sight` (an actor): also its sight of that one each row (harness `sight`): angle off its facing, LOS location,
        level."""
        actor = ctx.resolve(npc, "host")
        rows = []
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            world = status(ctx, "").get("world") or {}
            place = (world.get(str(actor), {}).get("placement") or {}).get("position")
            rows.append(combat_sample(ctx, actor, place, end - seconds))
            if sight is not None:
                seen = reading(ctx, "", "sight", actor=actor, target=ctx.resolve(sight, "host"))
                rows[-1]["sight"] = (round(seen["angle"]), seen.get("los"), seen.get("level"))
            time.sleep(every)
        return rows

    def sight_watch(ctx, npc, target=0x14, seconds=5.0, every=0.5):
        """An NPC of the host's sight of a target over time (harness `sight`, stealth.md "Line of sight"): its combat
        target, the angle off its facing, CalculateLOS's location (0 none), CalculateDetection's level and terms, and per
        probe ray (torso, head, feet; 37770, not the engine's own) what it meets: '-' nothing, 'T' the target, else the
        reference:node and cast layer."""
        actor, aim = ctx.resolve(npc, "host"), ctx.resolve(target, "host")
        rows = []
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            read = ctx.player_command("", {"cmd": "sight", "actor": actor, "target": aim})
            rays = []
            for ray in read.get("rays", []):
                if not ray["hit"]:
                    rays.append("-")
                elif ray["sees"]:
                    rays.append("T")
                else:
                    rays.append(f"{ray['hit_ref']}:{ray['hit_node']}/L{ray['cast_layer']}")
            rows.append({"t": round(seconds - (end - time.monotonic()), 1), "combat_target": read.get("combat_target"),
                         "distance": round(read.get("distance", 0)), "angle": round(read.get("angle", 0)),
                         "los": read.get("los"), "level": read.get("level"), "in_view": read.get("in_view"),
                         "sound": round(read.get("sound", 0), 1), "sight": round(read.get("sight", 0), 1),
                         "noise": (read.get("target_noise"), round(read.get("target_noise_timer", 0), 1)), "rays": rays})
            time.sleep(every)
        return rows

    def host_death_watch(ctx, npc=0x13486, seconds=20.0, guest_offset=-80, dies="host"):
        """The half-stop's setup: the NPC fights both players, the host dies, the guest stands still; then combat_watch.
        Returns the guest's place at the death, the longest stall (same gap past close range, in combat) and the rows'
        gaps. Use after a checkpoint in the inn; retry between rounds (the NPC stays hostile to the copy). dies="guest" is
        the comparison: the host's player is the one left standing."""
        npc = ctx.resolve(npc, "host")
        copy = ctx.client_on_host()
        targets = lambda: reading(ctx, "", "combat_targets", actor=npc)
        ctx.console_on("", f"{npc:X}.resurrect")
        ctx.god_mode("client", True)
        ctx.god_mode("", True)
        ctx.console_on("", f"player.moveto {npc:X} 80 0 0")
        ctx.console_on("client", f"player.moveto {npc:X} {guest_offset} 0 0")
        ctx.console_on("", f"{npc:X}.startcombat 14")
        until(ctx, "the NPC fights the host", lambda: targets().get("controller_target"),
              lambda value: combat.expected(value, 0x14, "controller target"), 15, setup=True)
        ctx.console_on("", f"{npc:X}.startcombat {copy:X}")
        until(ctx, "both players are the NPC's targets", lambda: targets().get("candidates"),
              lambda rows: combat.candidates(rows, copy), 15, setup=True)
        dying, left = ("", "client") if dies == "host" else ("client", "")
        ctx.god_mode(dying, False)
        ctx.console_on(dying, "player.kill")
        wait_down(ctx, dying, f"the {dies} is down", 15)

        guest_at = [round(v) for v in (ctx.actor_snapshot("", copy).get("placement", {}).get("position") or [])]
        rows = ctx.combat_watch(npc, seconds=seconds, every=0.5, sight=copy if dies == "host" else 0x14)
        ctx.god_mode(left, False)
        stall, run, last = 0, 0, None
        for row in rows:
            held = (row["state"] == 1 and row["gap"] is not None and row["range"] is not None
                    and row["gap"] > row["range"] and row["gap"] == last)
            run = run + 1 if held else 0
            stall = max(stall, run)
            last = row["gap"]
        return {"guest_at": guest_at, "stall_s": round(stall * 0.5, 1),
                "search_s": round(sum(r["state"] == 2 for r in rows) * 0.5, 1),
                "gaps": " ".join(f"{r['gap']}{'' if r['state'] == 1 else 's'}" for r in rows),
                "sight": " ".join(f"{a}/{l}/{v}" for a, l, v in (r["sight"] for r in rows))}

    def console_watch(ctx, reads, seconds=10.0, every=1.0, instance=""):
        """Console reads over time ({name: line}, e.g. {"state": "13486.getcombatstate"}): the numbers each line prints, also in
        the vanilla stand-in (no harness readouts there), to compare a fight with the bare game."""
        rows, start = [], time.monotonic()
        while time.monotonic() - start < seconds:
            row = {"t": round(time.monotonic() - start, 1)}
            for name, line in reads.items():
                printed = (ctx.console_on(instance, line) or [""])[-1]
                numbers = [float(n) for n in re.findall(r"-?\d+(?:\.\d+)?", printed.split(">>")[-1].split(":")[-1])]
                row[name] = numbers[0] if len(numbers) == 1 else numbers or None
            rows.append(row)
            time.sleep(every)
        return rows

    def counter(ctx, instance, name):
        """Read an observed native outcome, including a genuine zero before its first use."""
        return probes.value(ctx, instance, name)

    def actor_snapshot(ctx, instance, actor):
        return ((ctx.game(instance).read_status() or {}).get("world") or {}).get(str(actor), {})


    def death_state(ctx, instance):
        return ctx.game_state(instance).get("death", {})


    def is_dead(ctx, snapshot):
        dead = (snapshot.get("state") or {}).get("dead")
        if type(dead) is not bool:
            raise Inconclusive("missing actor death state")
        return dead


    def effect_spells(ctx, instance):
        return effect_ids(ctx.player_snapshot(instance))


    def hit_lands(ctx, npc, before, what, timeout=2.0):
        """The host's real NPC loses health within `timeout`: the hit landed and its owner applied it."""
        return until(ctx, f"[host] {what} lands", lambda: ctx.host_npc_health(npc), lambda h: combat.hit(h, before), timeout)

    def copy_health_matches(ctx, npc, copy):
        def pair():
            return copy_reading(ctx, "client", copy, "health", owner=ctx.host_npc_health(npc))

        until(ctx, f"[guest] {copy:X} shows {npc:X}'s health", pair, combat.health_matches, 5)

    def player_health(ctx, instance):
        return (ctx.player_snapshot(instance).get("values") or {}).get("health")


    def kill_player(ctx, attacker):
        """Stage an open floor for the subsequent drag. Both bodies must die."""
        victim = "client" if attacker == "" else ""
        copy = player_copy(ctx, attacker)
        stage = ctx.stage_spot()
        spot = ctx.open_spot(victim, stage, away=[stage])
        ctx.put_player(victim, spot)
        until(ctx, f"[{attacker or 'host'}] the copy of the victim stands in the hall",
              lambda: (ctx.actor_place(attacker, copy) or {}).get("position"),
              lambda at: [] if math.dist(combat.point(at)[:2], spot[:2]) < 40 else [f"copy at {at}, expected near {spot}"],
              5, setup=True)
        ctx.give_sword(attacker)
        wound_player(ctx, victim)
        copy_near_death(ctx, attacker, copy, 3.5, 5)
        # A swing takes the killer's combat target before anyone nearer (47272), so the wolf on the stage stays at its back.
        to_stage = math.degrees(math.atan2(stage[0] - spot[0], stage[1] - spot[1])) % 360
        placed = ctx.place_before(attacker, copy, MELEE_GAP, bearing=to_stage)
        check(ctx, f"[{attacker or 'host'}] stands with its back to the stage", placed.get("bearing"),
              lambda bearing: combat.back_to_stage(bearing, to_stage), setup=True)
        ctx.draw(attacker)
        ctx.attack(attacker)
        actor_dead(ctx, victim, 0x14, f"[{victim or 'host'}] the blow kills the victim", 5)
        actor_dead(ctx, attacker, copy, f"[{attacker or 'host'}] the copy dies with it", 5)
        ctx.sheathe(attacker)
        return copy


    def floor_beneath(ctx, instance, x, y, near_z, span=150.0):
        """The floor's height under (x, y) within `span` of `near_z`, by a ray down that goes on through characters
        (layer 30) and bodies (32); None when there is none."""
        top = near_z + span
        for _ in range(16):  # a lying ragdoll's bones overlap: 6 units past each
            hit = layer_ray(ctx, instance, [x, y, top], [x, y, near_z - span])
            if not hit.get("hit") or hit.get("layer") not in BODY_LAYERS:
                return hit["point"][2] if hit.get("hit") else None
            top = hit["point"][2] - 6
        return None


    def open_spot(ctx, instance, around, radius=400.0, step=100.0, need=160.0, away=()):
        """A floor spot near `around`, on its floor, with `need` units clear in 8 directions at body and waist height
        (a body falls and is dragged there without meeting a wall or a table), `away`'s points 150 units off. The most
        open found, once per session (static geometry)."""
        cached = getattr(ctx, "_open_spot", None)
        if cached:
            return cached
        level = ctx.floor_beneath(instance, around[0], around[1], around[2] + 40)
        if level is None:
            raise Inconclusive(f"[{instance or 'host'}] no floor under {[round(v) for v in around]}")
        best, best_clear = None, -1.0
        n = int(radius // step)
        for i in range(-n, n + 1):
            for j in range(-n, n + 1):
                x, y = around[0] + i * step, around[1] + j * step
                if math.hypot(i * step, j * step) > radius or any(math.dist((x, y), p[:2]) < 150 for p in away):
                    continue
                floor = ctx.floor_beneath(instance, x, y, level)
                if floor is None or abs(floor - level) > 10:
                    continue
                clear = need + 40
                for bearing in range(0, 360, 45):
                    clear = min(clear, clear_way(ctx, instance, [x, y, floor], bearing, need + 40, past=BODY_LAYERS))
                    if clear < need:
                        break
                if clear >= need and clear > best_clear:
                    best, best_clear = [x, y, floor], clear
        if best is None:
            raise Inconclusive(f"[{instance or 'host'}] no floor within {radius:.0f} of {[round(v) for v in around]} "
                              f"with {need:.0f} units clear all round")
        log(f"[{instance or 'host'}] open spot {[round(v) for v in best]} ({best_clear:.0f} units clear)")
        ctx._open_spot = best
        return best


    def open_bearing(ctx, instance, at, reach=260.0, bearings=None):
        """The bearing (0 north, 90 east) from `at` with the most open floor: rays at body and waist height in 8
        directions (or `bearings`), the shortest of the two counted. Returns (bearing, clear units)."""
        best = (0.0, -1.0)
        for bearing in bearings if bearings is not None else range(0, 360, 45):
            clear = clear_way(ctx, instance, at, bearing, reach)
            if clear > best[1]:
                best = (float(bearing), clear)
        return best


    def drags_dead_player(ctx, dragger, back=1.0):
        """`dragger`'s player, beside the other player's dead body, holds E on it and walks back with it for `back`
        seconds, then lets go: the dead player's own body (on its game) moved with the drag, and every copy lies as
        it does once it rests."""
        victim = "client" if dragger == "" else ""
        copy = player_copy(ctx, dragger)
        check(ctx, "the victim is down before dragging", ctx.death_state(victim).get("down"),
              lambda down: combat.expected(down, True, "victim down"), setup=True)
        ctx.ragdoll_lies_as_owner(owner=victim, actor=0x14, other=dragger, copy=copy)
        before = pelvis(ctx, victim, 0x14)
        lying = [body["position"] for body in body_parts(ctx, dragger, copy)]
        held_from, along = lying[0], trunk_bearing(lying)
        tries = drag_attempts(ctx, dragger, held_from, along)
        picked, picks = aim_at_trunk(ctx, dragger, copy, held_from, along, tries)
        check(ctx, "the crosshair finds a trunk bone", dict(picked=picked, attempts=picks),
              lambda row: [] if row["picked"] in TRUNK_BONES else [f"last pick {row['picked']}, prior picks {row['attempts']}"],
              setup=True)

        try:
            with grabbing(ctx, dragger, copy):
                stood = position(ctx.player_snapshot(dragger))
                trace = RagdollTrace(ctx, "drag-dead-player", {dragger: {copy: "the dragger's copy"}, victim: {0x14: "the dead player"}})
                try:
                    with trace:
                        ctx.carry(instance=dragger, held=copy, buttons=["back"], seconds=back)
                except TestFailure:
                    log(f"the dragged bodies: {trace.report()}; samples {trace.folder}")
                    raise
                local = status(ctx, dragger)
                walked = math.dist(stood, position((local.get("world") or {}).get("20", {})))
                held = (local.get("player") or {}).get("grabbed") == copy
                dragged = math.dist(held_from, pelvis(ctx, dragger, copy))
                contacts = ctx.ragdoll_contacts(dragger, copy) if dragged < 5 else {}
        finally:
            with cleanup(ctx):
                ctx.sneak(dragger, False)
        check(ctx, f"[{dragger or 'host'}] the dragged copy moved",
              dict(dragged=dragged, walked=walked, held=held, picked=picked, contacts=contacts), combat.drag_started)
        ctx.ragdoll_lies_as_owner(owner=victim, actor=0x14, other=dragger, copy=copy)
        moved = math.dist(before, pelvis(ctx, victim, 0x14))
        check(ctx, f"[{victim or 'host'}] the dead player's own body moved",
              dict(moved=moved, dragged=dragged, down=ctx.death_state(victim).get("down")), combat.dragged)
        return moved


    def lift_measure(ctx, instance, body, seconds=1.0):
        """Holding `body`, `instance`'s player looks up (pitch -20) and holds it there `seconds`, traced: how high its
        bones rose at most, and whether the grab held."""
        trace = RagdollTrace(ctx, "lift", {instance: {body: "the lifted body"}})
        held = True
        with trace:
            try:
                ctx.turn_to(instance=instance, pitch=-20, rate=20, keep=[{"holding": body}])
                ctx.act(instance, {"name": "holds it up", "ready": ["takes_input"], "until": [{"for": seconds}],
                                   "seconds": seconds + 2, "keep": [{"holding": body}]})
            except (Inconclusive, GameCrash):
                raise
            except TestFailure as error:
                if "holding broke" not in str(error):
                    raise
                held = False
        frames = trace.frames(instance, body)
        if not frames or not frames[0].get("bodies"):
            raise Inconclusive("lift trace has no bodies")
        start = [b["position"][2] for b in frames[0]["bodies"]]
        rose = max(b["position"][2] - start[i] for f in frames for i, b in enumerate(f["bodies"]) if i < len(start))
        return {"held": held, "rose": round(rose, 1)}


    def drag_once(ctx, dragger="", back=1.0, lift=False):
        """`dragger`'s player, standing beside the other player, kills it (its own game's damage) and at once grabs its
        body by the pelvis and walks back for `back` s, traced: how far the dragged copy's pelvis moved and for how long
        the grab held (the respawn 10 s after is left to come)."""
        victim = "client" if dragger == "" else ""
        copy = player_copy(ctx, dragger)
        ctx.place_before(dragger, copy, MELEE_GAP)
        ctx.console_on(victim, "player.damageav health 100000")
        # Its death makes a new copy: found again once dead.
        def dead_copy():
            row = status(ctx, dragger)
            form = ctx.other_player(row.get("actors") or {})
            actor = (row.get("world") or {}).get(str(form)) or {}
            return dict(form=form, dead=(actor.get("state") or {}).get("dead"))

        copy = until(ctx, f"[{dragger or 'host'}] the copy dies", dead_copy,
                     lambda row: combat.expected(row["dead"], True, "copy dead"), 5)["form"]
        body_asleep(ctx, victim, 0x14, 8)

        ctx.turn_to(instance=dragger, face=pelvis(ctx, dragger, copy))
        with grabbing(ctx, dragger, copy):
            if lift:
                return ctx.lift_measure(dragger, copy)
            held, frames = carry_body(ctx, dragger, copy, back, "drag-once", "the dragged copy")
        return {"held": held, "pelvis_moved": round(pelvis_travel(frames), 1)}


    def drag_npc_corpse(ctx, base="00013BA1", back=1.0, dragger="", lift=False, alone=False, strip=False):
        """drag_once's baseline on a host NPC: the host spawns one of `base` beside the host's player and kills it; after
        its fall `dragger`'s player (the host's own corpse, or the guest's copy of it) grabs it by the pelvis and walks
        back for `back` s, traced: how far the pelvis moved and for how long the grab held. `alone`: the same in one game
        with no session (vanilla_start(plugin=true)). `strip`: its armor and weapons taken first."""
        if alone:
            npc = spawn_alone(ctx, base)
        else:
            npc = ctx.spawn_host_npc(base, restrained=True)[0]
        try:
            if strip:
                ctx.console_on("", f"{npc:X}.removeallitems")
            ctx.console_on("", f"{npc:X}.kill")
            actor_dead(ctx, "", npc, f"[host] {npc:X} dies", 5)
            body = npc if dragger == "" else ctx.copy_of(dragger, ctx.host_npc_state(npc)["session_id"])
            actor_dead(ctx, dragger, body, f"[{dragger or 'host'}] its body is dead", 5)
            body_asleep(ctx, dragger, body, 15)
            ctx.place_before(dragger, body, MELEE_GAP)
            ctx.turn_to(instance=dragger, face=pelvis(ctx, dragger, body))
            with grabbing(ctx, dragger, body):
                if lift:
                    return ctx.lift_measure(dragger, body)
                held, frames = carry_body(ctx, dragger, body, back, "drag-npc", "the dragged corpse")
                moved = pelvis_travel(frames)
                mass = reading(ctx, dragger, "ragdoll", actor=body).get("mass")
                if not isinstance(mass, dict):
                    raise Inconclusive("missing corpse mass")
                result = dict(held=held, pelvis_moved=round(moved, 1), mass=mass)
                if moved < 5:  # still held: what its bones meet
                    result["contacts"] = ctx.ragdoll_contacts(dragger, body)
                return result
        finally:
            with cleanup(ctx):
                ctx.console_on("", f"{npc:X}.disable")


    def drag_rounds(ctx, dragger="", rounds=3, back=1.0, lift=False):
        """`rounds` of drag_once, each after the victim is up again: what each moved and how long it held."""
        victim = "client" if dragger == "" else ""
        results = []
        for _ in range(rounds):
            wait_down(ctx, victim, f"[{victim or 'host'}] the victim is up", 30, False)
            results.append(ctx.drag_once(dragger=dragger, back=back, lift=lift))
        return results


    def body_report(ctx, instance):
        """That game's player's body, as both games show it: where the actor stands, how its skeleton stands over the
        floor (pose), its ragdoll's bodies, its knock state and death; then its copy's on the other game."""
        other = "" if instance else "client"
        def part(snapshot):
            placement, state, mod = (snapshot.get(key) or {} for key in ("placement", "state", "mod"))
            return {"position": placement.get("position"), "pose": snapshot.get("pose"), "ragdoll": snapshot.get("ragdoll"),
                    "knock": state.get("knock"), "dead": state.get("dead"), "alpha": state.get("alpha"),
                    "body_hidden": mod.get("body_hidden"), "visuals": snapshot.get("visuals"), "has_3d": placement.get("has_3d"),
                    "shown": {k: mod.get(k) for k in ("visuals_shown", "fade_state", "pose_visibility")}}
        return {"own": part(ctx.player_snapshot(instance)), "copy": part(copy_snapshot(ctx, other))}


    def alpha_trace(ctx, victim, seconds=30.0):
        """The victim's player's alpha (state.alpha, Papyrus SetAlpha's) on its own game and on its copy in the other,
        with its death, every half second for `seconds`: one line per change."""
        other = "" if victim else "client"
        lines, last, end = [], None, time.time() + seconds
        while time.time() < end:
            own = ctx.player_snapshot(victim).get("state") or {}
            mirror = copy_snapshot(ctx, other).get("state") or {}
            now = own.get("alpha"), own.get("dead"), mirror.get("alpha")
            if now != last:
                lines.append(f"{seconds - (end - time.time()):5.1f}s own alpha {now[0]} dead {now[1]}, copy alpha {now[2]}")
                last = now
            time.sleep(0.5)
        return lines


    def active_spells(ctx, instance, actor):
        """The spells of the actor's active effects in that game."""
        return set(effect_ids(ctx.actor_snapshot(instance, actor)))

    def cell_objects(ctx, instance):
        """An unavailable cell is different from a cell with no doors."""
        objects = reading(ctx, instance, "objects").get("objects")
        if not isinstance(objects, list) or any(not isinstance(o, dict) or type(o.get("id")) is not int
                                               or type(o.get("load_door")) is not bool for o in objects):
            raise Inconclusive(f"[{instance or 'host'}] invalid cell references")
        return {o["id"]: o for o in objects}


    def inner_door(ctx):
        """A door in the host's cell that is not a load door (QASmoke has two), closed."""
        doors = [o for o in ctx.cell_objects("").values() if o["door"] and not o["load_door"]]
        if not doors:
            raise Inconclusive("no door in the host's cell that stays in it")
        return min(doors, key=lambda o: o["id"])["id"]


    def object_command(ctx, instance, request):
        """{"cmd": "activate"/"lock", ...} in that game; the player does it, as by hand."""
        ctx.player_command(instance, request)
        log(f"[{instance or 'host'}] {request['cmd']} {request['object']:X}")


    def activate_on(ctx, instance, door):
        ctx.object_command(instance, {"cmd": "activate", "object": door})


    def lock_on(ctx, instance, door, locked, level=0):
        ctx.object_command(instance, {"cmd": "lock", "object": door, "locked": locked, "level": level})


    def door_state(ctx, instance, door):
        return ctx.cell_objects(instance).get(door, {}).get("open_state")


    def door_lock(ctx, instance, door):
        o = ctx.cell_objects(instance).get(door, {})
        return (o.get("locked"), o.get("lock_level")) if o.get("has_lock") else (False, None)


def combat_sample(ctx, actor, place, start):
    read = reading(ctx, "", "combat_targets", actor=actor)
    target, at = read.get("controller_target"), read.get("target_position")
    if type(target) is not int:
        raise Inconclusive(f"missing controller target for {actor:X}")
    predicted = read.get("target_predicted")
    reach, margin = read.get("close_range"), read.get("margin")
    close = next((node for node in read.get("behavior", []) if "CloseMovement" in node), "")
    candidates = [(f"{c['actor']:X}", c["detection"], c["flags"], round(c["light"]) if "light" in c else None,
                   round(c["raw_light"]) if "raw_light" in c else None, c.get("line_of_sight")) for c in read["candidates"]]
    return dict(t=round(time.monotonic() - start, 1), target=f"{target:X}",
                gap=round(math.dist(place[:2], at[:2])) if place and at else None,
                predicted_off=round(math.dist(at[:2], predicted[:2])) if at and predicted else None,
                range=round(reach + margin) if reach is not None and margin is not None else None,
                path_state=read.get("target_path_state"), path_points=read.get("target_path_points"),
                branch=close.rsplit(" > ", 2)[-2:], state=read.get("combat_state"),
                lost=read.get("target_lost"), detected=read.get("detected"), candidates=candidates)


def measured(value, label):
    if type(value) not in (float, int) or not math.isfinite(value):
        raise Inconclusive(f"missing or invalid {label}: {value!r}")
    return value


def count_item(ctx, game, form):
    count = ctx.item_count(game, 0x14, form)
    if type(count) is not int:
        raise Inconclusive(f"[{game or 'host'}] missing item count for {form:X}")
    return count


@contextmanager
def party_held_in_combat(ctx, standing):
    """A frozen host wolf on the stage fights `standing`'s player, so a downed player stays down (HostDeath)."""
    target, stage = 0x14 if standing == "" else ctx.client_on_host(), ctx.stage_spot()
    with host_unseen(ctx) if standing else nullcontext():
        npc, _, _ = ctx.spawn_host_npc(WOLF)  # free: a restrained one never enters combat
        try:
            # It picks its own target first (Lydia, on the stage): a new combat on the standing player.
            ctx.console_on("", f"{npc:X}.stopcombat")
            ctx.console_on("", f"{npc:X}.startcombat {target:X}")

            def engagement():
                wolf, fighter = ctx.host_world(npc), ctx.host_world(target)
                return dict(position=(wolf.get("placement") or {}).get("position"),
                            target=(wolf.get("ai") or {}).get("combat_target"),
                            wolf_combat=(wolf.get("ai_state") or {}).get("combat"),
                            in_combat=(fighter.get("ai_state") or {}).get("in_combat"))

            until(ctx, "the wolf fights the standing player", engagement,
                  lambda row: combat.respawn_hold(row, target), 5, setup=True)
            ctx.freeze("", npc)
            # It ran at its target meanwhile. setpos leaves its fight alone; every MoveTo stops it (56626, 37313).
            for axis, value in zip("xyz", stage):
                ctx.console_on("", f"{npc:X}.setpos {axis} {value:.0f}")
            until(ctx, "the frozen wolf still fights, back on the stage", engagement,
                  lambda row: combat.respawn_hold(row, target) + staged(row["position"], stage, vertical=True), 5, setup=True)
        except BaseException:
            release_combat(ctx, npc)
            raise
    try:
        yield
    finally:
        release_combat(ctx, npc)


def release_combat(ctx, npc):
    discard_spawn(ctx, npc)
    with cleanup(ctx):
        ctx.console_on("", "player.stopcombat")


@contextmanager
def host_unseen(ctx):
    """The wolf takes the guest while the closer host is invisible."""
    invisible = ctx.player_command("", {"cmd": "skill", "actor": 0x14, "index": 54})["level"]
    ctx.console_on("", "player.setav invisibility 1")
    try:
        yield
    finally:
        with cleanup(ctx):
            ctx.console_on("", f"player.setav invisibility {invisible}")


def player_copy(ctx, game):
    copy = ctx.other_player(ctx.actors_on(game))
    if not copy:
        raise Inconclusive(f"[{game or 'host'}] no copy of the other player")
    return copy


def player_health(ctx, game):
    return measured(ctx.player_health(game), f"[{game or 'host'}] health")


def npc_health(ctx, npc):
    return measured(ctx.host_npc_health(npc), f"host NPC {npc:X} health")


def position(row):
    with require_reading():
        return combat.point((row.get("placement") or {}).get("position"))


def heading(row):
    values = row.get("rotation")
    if not isinstance(values, list) or len(values) != 3:
        raise Inconclusive(f"missing rotation: {values}")
    return math.degrees(measured(values[2], "heading"))


def copy_near_death(ctx, game, copy, limit, seconds, *, strict=False):
    def read():
        actor = ctx.actors_on(game).get(str(copy)) or {}
        return dict(health=actor.get("health"), rotation=actor.get("rotation"))

    return until(ctx, f"[{game or 'host'}] copy {copy:X} is one hit from death", read,
                 lambda actor: combat.nearly_dead(actor["health"], limit, strict=strict), seconds, setup=True)


def wound_player(ctx, victim, remaining=3):
    health = player_health(ctx, victim)
    if health > remaining:
        ctx.console_on(victim, f"player.damageav health {health - remaining:.6f}")


def wait_down(ctx, game, label, seconds, down=True):
    return until(ctx, label, lambda: ctx.death_state(game).get("down"),
                 lambda value: combat.expected(value, down, f"[{game or 'host'}] down"), seconds)


def actor_dead(ctx, game, actor, label, seconds):
    return until(ctx, label, lambda: dead_flag(ctx, game, actor),
                 lambda value: combat.expected(value, True, f"{actor:X} dead"), seconds)


def graph_flag(ctx, game, name):
    reply = reading(ctx, game, "graph_bool", actor=0x14, names=[name])
    value = (reply.get("values") or {}).get(name)
    if reply.get("missing") != [] or type(value) is not bool:
        raise Inconclusive(f"[{game or 'host'}] missing graph variable {name}")
    return value


def walk(ctx, game, label, minimum):
    start = ctx.my_position(game)
    with pressing(ctx, game, "forward"):
        until(ctx, label, lambda: ctx.my_position(game),
              lambda now: combat.moved(now, start, minimum, horizontal=True), 5)


def camera(ctx, game, label, *, third=False):
    mode = CAMERA_STATES.index("third person") if third else None
    return check(ctx, f"[{game or 'host'}] {label}", reading(ctx, game, "camera"),
                 lambda view: death.camera(view, CHARACTER_LAYER, mode))


def comes_to_rest(ctx, label, position_of, seconds, *, setup=False):
    anchor = None
    since = None

    def read():
        nonlocal anchor, since
        at = combat.point(position_of())
        now = time.monotonic()
        if anchor is None or math.dist(at, anchor) > 2:
            anchor, since = at, now
        return dict(position=at, anchor=anchor, still=now - since)

    return until(ctx, label, read, lambda row: combat.elapsed(row["still"], seconds), 10, setup=setup)["position"]


def kill_opportunity(ctx, game, victim):
    reply = reading(ctx, game, "kill_move_check", victim=victim)
    return dict(victim=victim, **{k: reply.get(k) for k in ("should_attack_kill", "attack_target", "killable")})


def asked_damage(ctx, game):
    value = (counters(ctx, game).get("health asked") or {}).get("sum")
    if type(value) is not int:
        raise Inconclusive(f"[{game or 'host'}] missing requested damage counter")
    return value


FIRE_DAMAGE = 0x12F03


def firebolt_start(ctx, attacker, victim):
    effect = reading(ctx, victim, "spell_effect", spell=FIREBOLT, effect=FIRE_DAMAGE)
    caster = player_copy(ctx, victim)
    return dict(effect=effect, caster=caster, cursors={g: ctx.engine_events(g)[1] for g in (attacker, victim)})


def observe_hit(ctx, attacker, victim, copy, weapon, before, initial, *, effect=None, caster=None, cursors=None):
    label = f"[{victim or 'host'}]"
    try:
        until(ctx, f"{label} the victim takes the {weapon}", lambda: ctx.player_health(victim),
              lambda health: combat.hit(health, before), 3)
    except TestFailure:
        for game, since in (cursors or {}).items():
            with cleanup(ctx):  # each game's hits since the blow: missed there, or lost on the way
                events, _ = ctx.engine_events(game, since, strict=True)
                sample(ctx, f"[{game or 'host'}] hits since the {weapon}",
                       [e for e in events if e.get("kind") in ("hit", "container_changed")])
        raise
    matched = until(ctx, "the attacker's copy shows the victim's health",
                    lambda: copy_reading(ctx, attacker, copy, "health", owner=ctx.player_health(victim)), combat.health_matches, 5)
    start = time.monotonic()

    def read():
        snapshot = ctx.player_snapshot(victim)
        return dict(after=(snapshot.get("values") or {}).get("health"), target=(snapshot.get("ai") or {}).get("combat_target"),
                    settled=matched["owner"], elapsed=time.monotonic() - start)

    def observed(row):
        if weapon != "firebolt" and combat.number(row["after"], "victim health") < row["settled"] - 0.5:
            return []  # Stop immediately and judge the second drop with the hit counter.
        return combat.elapsed(row["elapsed"], 1)

    final = until(ctx, f"{label} one second with no second hit", read, observed, 2)
    if weapon == "firebolt":
        for game in (victim, attacker):
            events, _ = ctx.engine_events(game, cursors[game], strict=True)
            trace = [e for e in events if e["kind"] in ("hit", "magic_effect_apply", "spell_cast")]
            sample(ctx, f"[{game}] Firebolt on {victim}", trace, [])
            if game == victim:
                applies = [e for e in trace if e["kind"] == "magic_effect_apply"
                           and e.get("effect") == FIRE_DAMAGE and e.get("target") == 0x14]
                final.update(effect=effect, applications=len(applies), caster=caster,
                             sources=[e.get("caster") for e in applies])
    asked = (asked_damage(ctx, attacker) - initial) / 100
    check(ctx, f"{label} one {weapon} hit", dict(final, weapon=weapon, before=before, asked=asked), combat.single_hit)


def effect_ids(snapshot):
    with require_reading():
        return sorted(magic.active_spells(snapshot.get("effects")))


def strike_wolf(ctx, npc, copy, guest, weapon, hit):
    before = npc_health(ctx, npc)

    def outcome():
        wolf = ctx.host_world(npc)
        dead = (wolf.get("state") or {}).get("dead")
        # KillMove reports the lead's flag and requires two distinct loaded actors.
        paired = None if dead is True else reading(ctx, "", "kill_move_check", attacker=npc, victim=guest).get("in_kill_move")
        return dict(health=(wolf.get("values") or {}).get("health"), dead=dead, paired=paired)

    if weapon == "spell":
        ctx.cast_spell("client", copy, FIREBOLT)
    else:
        ctx.attack("client")
    row = until(ctx, f"[host] {weapon} hit {hit} lands" + (" or starts a kill move" if weapon == "melee" else ""),
                outcome, lambda state: combat.wolf_hit(state, before, spell=weapon == "spell"), 3)
    return row["dead"] or row["paired"]


def shout_settings(ctx, attacker):
    recovery = measured(ctx.actor_value(attacker, 0x14, 86), "shout recovery")
    words = {(game, word): ctx.word_state(game, word) for game in GAMES for word in UNRELENTING_FORCE_WORDS}
    return recovery, words


def learn_force(ctx, attacker):
    for word in UNRELENTING_FORCE_WORDS:
        ctx.console_on(attacker, f"player.teachword {word:X}")
        ctx.console_on(attacker, f"player.unlockword {word:X}")
    ctx.console_on(attacker, f"player.addshout {UNRELENTING_FORCE:X}")
    ctx.console_on(attacker, f"player.equipshout {UNRELENTING_FORCE:X}")
    ctx.console_on(attacker, "player.setav shoutrecoverymult 0")


def restore_force(ctx, attacker, saved):
    recovery, words = saved
    with cleanup(ctx):
        ctx.console_on(attacker, f"player.setav shoutrecoverymult {recovery:g}")
    for (game, word), (known, unlocked) in words.items():
        with cleanup(ctx):
            ctx.player_command(game, {"cmd": "form_known", "form": word, "known": known, "unlocked": unlocked})


def black_book(ctx, game):
    lines = ctx.console_on(game, "show DLC2BlackBookReward3")
    if not lines or not any("=" in line for line in lines):
        raise Inconclusive("Black Book reward not reported")
    return any("= 1" in line for line in lines)


def stage_shout(ctx, attacker, victim, copy):
    cell = ctx.player_cell(victim)
    if not cell:
        raise Inconclusive("missing victim cell")
    if cell != 0x32AE7:
        ctx.place_before(attacker, copy, 300)
        return
    start = frame(ctx, victim)
    spot = [700.0, 2048.0, 6978.0]
    ctx.player_command(victim, {"cmd": "place", "position": spot})

    def read():
        row = status(ctx, victim)
        return dict(frame=(row.get("frames") or {}).get("frames"), footing=(row.get("player") or {}).get("character_state"),
                    jumping=graph_flag(ctx, victim, "bInJumpState"), copy=position(ctx.actor_snapshot(attacker, copy)))

    until(ctx, "the victim stands on QASmoke's clear hall floor", read,
          lambda row: magic.staged(row, start, spot, ON_GROUND), 5, setup=True)
    ctx.place_before(attacker, copy, 300, bearing=270)


def knock_state(ctx, game, actor, label, seconds, *, lying=True, alive=False, setup=False):
    def read():
        state = ctx.actor_snapshot(game, actor).get("state") or {}
        return dict(knock=state.get("knock"), dead=state.get("dead"))

    until(ctx, f"[{game or 'host'}] {label}", read,
          lambda row: magic.knocked(row, lying=lying, alive=alive), seconds, setup=setup)


def visibility(actor):
    state = actor.get("state") or {}
    return dict(dead=state.get("dead"), alpha=state.get("alpha"), hidden=(actor.get("mod") or {}).get("body_hidden"),
                has_3d=(actor.get("placement") or {}).get("has_3d"))


def disintegrates(ctx, victim):
    until(ctx, "the disintegration shader plays on the victim", lambda: ctx.player_snapshot(victim).get("visuals"),
          lambda seen: magic.visuals(seen, [TURN_UN_DISINTEGRATE]), 5)
    actor_dead(ctx, victim, 0x14, "the shout kills the lying victim", 5)
    until(ctx, "the dead victim's body is hidden", lambda: visibility(ctx.player_snapshot(victim)),
          lambda row: combat.expected(row["hidden"], True, "body hidden"), 10)


def layer_ray(ctx, game, start, end):
    ray = reading(ctx, game, "ray", **{"from": start, "to": end, "layer": 30}).get("ray")
    if not isinstance(ray, dict) or type(ray.get("hit")) is not bool:
        raise Inconclusive(f"no ray from {start} to {end}")
    if ray["hit"]:
        with require_reading():
            combat.point(ray.get("point"), "hit point")
            combat.require(ray.get("layer"), "hit layer", int)
    return ray


def toward(at, bearing, units):
    """The point that far from `at` on a bearing (0 north, 90 east), at the same height."""
    angle = math.radians(bearing)
    return [at[0] + math.sin(angle) * units, at[1] + math.cos(angle) * units, at[2]]


def clear_way(ctx, game, at, bearing, reach, *, past=()):
    """Units open from `at` at body and waist height. The rays go through the layers in `past`."""
    clear = reach
    for lift in (15.0, 60.0):
        start = [at[0], at[1], at[2] + lift]
        hit = layer_ray(ctx, game, start, toward(start, bearing, reach))
        if hit.get("hit") and hit.get("layer") not in past:
            clear = min(clear, math.dist(start, hit["point"]))
    return clear


def chest_ray(anchor, start):
    with require_reading():
        a, b = combat.point(anchor), combat.point(start)
    way = [b[i] - a[i] for i in range(2)]
    length = math.hypot(*way) or 1.0
    # Start past the standing player's capsule.
    return [a[0] + way[0] / length * 40, a[1] + way[1] / length * 40, a[2] + 100], [*b[:2], b[2] + 100]


def possessions(actor):
    with require_reading():
        hands = combat.ids((actor.get("state") or {}).get("hands"), "hands", 2)
    return dict(magicka=measured((actor.get("values") or {}).get("magicka"), "magicka"),
                effects=effect_ids(actor), hands=hands)


def copy_snapshot(ctx, game):
    row = ctx.game(game).read_status(live=True) or {}
    copy = ctx.other_player(row.get("actors") or {})
    return (row.get("world") or {}).get(str(copy)) or {}


def life(actor):
    return dict(dead=(actor.get("state") or {}).get("dead"), health=(actor.get("values") or {}).get("health"))


def recovered_player(ctx, game):
    row = status(ctx, game)
    own = (row.get("world") or {}).get("20") or {}
    menus = row.get("menus")
    if not isinstance(menus, list) or type(row.get("kill_camera")) is not bool:
        raise Inconclusive("missing menus or kill camera")
    ready = player_loaded(row) and not row["kill_camera"] and set(menus) <= {"HUD Menu", "LoadWaitSpinner"}
    return dict(life(own), knock=(own.get("state") or {}).get("knock"),
                footing=(row.get("player") or {}).get("character_state"), input=ready)


def down_states(ctx):
    return {game: ctx.death_state(game).get("down") for game in GAMES}


def winner_positions(ctx, winner, loser, copies):
    return dict(owner=position(ctx.player_snapshot(winner)), copy=position(ctx.actor_snapshot(loser, copies[loser])))


def cross_swings(ctx, trace, copies, first):
    held = []

    def hold(game, button):
        ctx.player_command(game, {"cmd": "input", "button": button, "down": True})
        held.append((game, button))

    def actions():
        trace.take()
        return {game: next((e["event"] for e in trace.entries if e["game"] == game and e["who"] == "player"
                            and e["kind"] == "action" and e["event"].startswith("pa_")), None) for game in GAMES}

    try:
        hold("", "forward")
        hold("client", "strafe_left")
        order = GAMES if first is None else (first, next(game for game in GAMES if game != first))
        for game in order:
            try:
                ctx.face(game, copies[game])
            except (GameCrash, Inconclusive):
                raise
            except TestFailure as error:
                raise Inconclusive(f"[{game or 'host'}] could not aim the crossing swing: {error}") from error
            hold(game, "right")
            if game == first:
                row, missing = observe_window(ctx, f"[{first or 'host'}] its pair starts first", actions,
                                              lambda row: [] if row[first] else ["no paired action"], 1)
                if missing:
                    return row
        row, _ = observe_window(ctx, "each game started its own pair", actions,
                                lambda row: [f"[{g or 'host'}] no paired action" for g in GAMES if not row[g]], 1)
        return row
    finally:
        for game, button in held:
            with cleanup(ctx):
                ctx.player_command(game, {"cmd": "input", "button": button, "down": False})


def watch_exchange(ctx):
    start = time.monotonic()
    down = None
    # Keep the full-rate watch: two simultaneous deaths cannot settle into a win.
    while time.monotonic() - start < KILL_MOVE_BLOW_WINDOW:
        down = down_states(ctx)
        if all(value is True for value in down.values()):
            sample(ctx, "both players died", down, death.one_winner(down), elapsed=time.monotonic() - start)
            raise ctx.failure(f"both players died {time.monotonic() - start:.1f}s after the swings")
    return check(ctx, "one player dies during the kill moves", down, death.one_winner)


def observe_window(ctx, label, read, problems, seconds):
    """For a survey, a full window without a match is a result to report, not a failed wait."""
    class EndOfWindow(Exception):
        pass

    last, differences, gap = None, [], None

    def measured():
        nonlocal last, differences, gap
        row = None
        try:
            row = read()
            if row is None:
                raise Missing("no measurement")
            found = problems(row)
        except (Missing, Inconclusive) as error:
            gap = dict(row=row, reason=str(error))
            return False
        last, differences, gap = row, found, None
        return not differences

    def deadline():
        raise EndOfWindow

    try:
        ctx.wait_for(label, measured, seconds, explain=deadline)
    except EndOfWindow:
        if gap or last is None:
            raise Inconclusive(f"{label}: {gap['reason'] if gap else 'no measurement'}") from None
    finally:
        sample(ctx, label, last, differences, gap=gap)
    return last, differences


def firm_footing(ctx, game):
    """A placed player can stand above the floor for a moment, then slide off. Skyrim cuts a pair begun in that fall."""
    stood = []

    def read():
        row = status(ctx, game)
        stood.append(dict(time=time.monotonic(), footing=(row.get("player") or {}).get("character_state"),
                          jumping=graph_flag(ctx, game, "bInJumpState"),
                          at=position((row.get("world") or {}).get("20") or {})))
        return stood

    until(ctx, f"[{game or 'host'}] the attacker's footing holds", read,
          lambda rows: combat.footing_problems(rows, ON_GROUND), 8, setup=True)


# The melee gap, then farther, within a one-handed reach (bear paired at 131, the sabre cat at 140).
FATAL_BLOW = 200  # added to attackDamageMult: any weapon kills any victim of the table at full health
STAGE_GAPS = (MELEE_GAP, MELEE_GAP + 20, MELEE_GAP + 40, MELEE_GAP + 60)


def stage_pair(ctx, report, attacker, other, victims, bearing, behind, healthy=False):
    npc, copy = victims[""], victims["client"]
    if healthy:
        front = heading(ctx.actors_on("client").get(str(copy)) or {})
    else:
        health = measured((ctx.host_world(npc).get("values") or {}).get("health"), "victim health")
        ctx.console_on("", f"{npc:08X}.damageav health {health - 3:.0f}")
        front = heading(copy_near_death(ctx, "client", copy, 5, 3, strict=True))
    side = bearing if bearing is not None else front + (180 if behind else 0)
    ctx.place_before(other, victims[other], 300, side + 90)
    # A long body (a sabre cat) reaches past the melee gap: the player stood on its head, out of the roots' height window.
    tried = []
    for gap in STAGE_GAPS:
        ctx.place_before(attacker, victims[attacker], gap, side)
        firm_footing(ctx, attacker)
        world = status(ctx, attacker).get("world") or {}
        report["height"] = round(position(world.get(str(victims[attacker]), {}))[2] - position(world.get("20", {}))[2], 1)
        problems = combat.level_with_victim(report["height"])
        if not problems:
            break
        tried.append(f"{gap}: {problems[0]}")
        log(f"[{attacker or 'host'}] staged at {gap}: {problems[0]}; farther")
    else:
        raise ctx.failure(f"[{attacker or 'host'}] the attacker never stood level with its victim: " + "; ".join(tried))
    # The survey also records a plain swing when the engine does not predict a pair.
    report["check"], _ = observe_window(ctx, f"[{attacker or 'host'}] a blow now is a kill move",
                                        lambda: kill_opportunity(ctx, attacker, victims[attacker]), combat.ready_to_kill, 3)


def trace_pair(ctx, report, attacker, other, killers, victims, watch):
    actors = {g: {killers[g]: "attacker", victims[g]: "victim"} for g in GAMES}
    with AnimTrace(ctx, "kill-move-on", actors, video=False) as trace:
        def start():
            trace.take()
            return next((e for e in trace.entries if e["game"] == attacker and e["who"] == "attacker"
                         and e["kind"] == "state" and e["state"].get("kill_move")), {})

        def taken():
            trace.take()
            return combat.attack_taken(trace.entries, attacker) or {}

        # From the swing the game took: a press while landing is refused, and a held press swings later
        # (20261218-092042: the kill move began 50 ms after a window from the press closed).
        with pressing(ctx, attacker, "right"):
            swung, _ = observe_window(ctx, "the attacker's game takes the swing", taken,
                                      lambda row: [] if row else ["no swing taken"], 3)
            started = {}
            if swung:
                started, _ = observe_window(ctx, "the attacker enters the kill move", start,
                                            lambda row: [] if row else ["plain swing"], 3)
        if started:
            action = trace.action_before(started)
            report["action"] = action and action["event"]

        _, alive = observe_window(ctx, "the victim dies on both games",
                                  lambda: {g: dead_flag(ctx, g, victims[g]) for g in GAMES}, combat.both_dead, 10)
        report["problems"].extend(alive)

        def states():
            trace.take()
            return {g: {who: combat.pair_states(trace.entries, g, who) for who in ("attacker", "victim")} for g in GAMES}

        last, _ = observe_window(ctx, "everyone has left the pair on both games", states, combat.pair_exit, watch)
        rows = {game: dict(state) for game, state in last.items()}
        for game, row in rows.items():
            blow = kill_blow(trace, game)
            state = ctx.actor_snapshot(game, victims[game]).get("state") or {}
            if blow and row["victim"]["died"] is not None:
                row["stood"] = round(combat.game_seconds(trace.entries, game, blow["time"], row["victim"]["died"]), 3)
            row.update(blow=blow and blow["time"], deferred_kill=state.get("deferred_kill"), kill_queued=state.get("kill_queued"))
        times, findings = combat.pair_deaths(rows, attacker, started.get("time"))
        sample(ctx, "pair deaths and held kills", dict(games=rows, attacker=attacker, start=started.get("time")), findings)
        report.update(times)
        report["problems"].extend(findings)
    if started:
        try:
            report["apart"] = kill_move_apart(trace, attacker, other)
        except Missing as error:
            if not report["problems"]:
                raise
            report["problems"].append(str(error))
        else:
            report["problems"].extend(combat.alignment(report["apart"]))


def survey_ragdolls(ctx, report, victims):
    def bodies():
        rows = {}
        for game, victim in victims.items():
            if combat.require(dead_flag(ctx, game, victim), "victim dead", bool):
                parts = reading(ctx, game, "ragdoll", actor=victim).get("bodies")
                if not isinstance(parts, list) or not all(isinstance(b, dict) for b in parts):
                    raise Missing(f"[{game or 'host'}] invalid bodies")
                rows[game] = [{k: b.get(k) for k in ("position", "rotation", "motion", "in_world", "awake")} for b in parts]
            else:
                rows[game] = []
        return rows

    rows, _ = observe_window(ctx, "the victim's bodies settle together", bodies, combat.ragdoll_problems, 30)
    report["problems"].extend(combat.ragdoll_problems(rows, settled=True))


def walk_after_pair(ctx, report, attacker):
    """The attacker is free: it walks off, along the first way with no wall in it."""
    before = ctx.player_snapshot(attacker)
    at, facing = position(before), heading(before.get("placement") or {})
    ways = {facing + 180: "back", facing - 90: "strafe_left", facing + 90: "strafe_right"}
    with observing("a way off for the attacker"):
        way = ways[ctx.clear_way(attacker, list(ways), 100)]
    with pressing(ctx, attacker, way):
        _, problems = observe_window(ctx, f"[{attacker or 'host'}] the attacker walks ({way})",
                                     lambda: position(ctx.player_snapshot(attacker)), lambda now: combat.moved(now, at, 30), 3)
    report["problems"].extend(f"[{attacker or 'host'}] attacker after kill move: {p}" for p in problems)


def check_bodies(ctx, label, actors, findings=(), gaps=()):
    findings, gaps = list(findings), list(gaps)
    for game, actor in actors.items():
        row = ctx.actor_snapshot(game, actor)
        state, pose = row.get("state") or {}, row.get("pose")
        name = f"[{game or 'host'}] {label}"
        try:
            if row.get("player") is not True:
                raise Missing(f"no player {actor:X}")
            combat.require(state.get("dead"), "dead", bool)
            if not state["dead"]:
                combat.require(pose, "player pose", dict)
                for key in ("floor_gap", "pelvis"):
                    combat.number(pose.get(key), key)
        except Missing as error:
            gaps.append(f"{name}: {error}")
            sample(ctx, name, dict(state=state, pose=pose), gap=str(error))
            continue
        problems = body_problems(row)
        sample(ctx, name, dict(state=state, pose=pose), problems)
        findings.extend(f"{name}: {p}" for p in problems)
    if findings:
        raise ctx.failure(" | ".join(findings + gaps))
    if gaps:
        raise Inconclusive(" | ".join(gaps))


def spawn_alone(ctx, base):
    def forms():
        actors = status(ctx, "").get("world")
        if not isinstance(actors, dict) or "20" not in actors:
            raise Inconclusive("missing solo player")
        return set(actors)

    before = forms()
    ctx.console_on("", f"player.placeatme {base} 1")
    new = until(ctx, "[host] the NPC loads", lambda: sorted(forms() - before),
                lambda ids: [] if len(ids) == 1 else [f"expected one new actor, saw {ids}"], 10, setup=True)
    return int(new[0])


def body_parts(ctx, game, form):
    parts = reading(ctx, game, "ragdoll", actor=form).get("bodies")
    if not isinstance(parts, list) or not parts or not all(isinstance(part, dict) for part in parts):
        raise Inconclusive(f"[{game or 'host'}] missing ragdoll for {form:X}")
    with require_reading():
        for bone in parts:
            combat.point(bone.get("position"), "ragdoll position")
    return parts


def pelvis(ctx, game, form):
    return body_parts(ctx, game, form)[0]["position"]


def trunk_bearing(lying):
    """The bearing a lying body stretches along, from the spread of its parts over the floor."""
    east, north = (sum(p[axis] for p in lying) / len(lying) for axis in (0, 1))
    sxx = sum((p[0] - east) ** 2 for p in lying)
    syy = sum((p[1] - north) ** 2 for p in lying)
    sxy = sum((p[0] - east) * (p[1] - north) for p in lying)
    return (90.0 - math.degrees(0.5 * math.atan2(2 * sxy, sxx - syy))) % 360


def drag_attempts(ctx, game, at, along):
    """Try both sides of the trunk on the body's own floor, then its ends."""
    level = ctx.floor_beneath(game, *at)

    def spots(bearings, units):
        found = {}
        for bearing in bearings:
            x, y, _ = toward(at, bearing, units)
            floor = ctx.floor_beneath(game, x, y, at[2]) if level is not None else None
            if floor is not None and abs(floor - level) < 20:
                found[bearing] = [x, y, floor + 2]
        return found

    sides = [(along + turn) % 360 for turn in (90, 270)]
    beside = spots(sides, 70)
    if not beside:
        raise Inconclusive(f"[{game or 'host'}] no spot beside the body's trunk on its floor (bearings "
                          f"{sides[0]:.0f}, {sides[1]:.0f})")
    ends = spots([along, (along + 180) % 360], 90)
    # Try the more open side first. Crouching can reveal a spine hidden under an arm.
    order = sorted(beside, key=lambda side: -ctx.open_bearing(game, at, bearings=[side])[1])
    tries = [(side, low, beside[side]) for low in (False, True) for side in order]
    return tries + [(end, True, spot) for end, spot in ends.items()]


def picked_bone(ctx, game, copy, wanted, seconds):
    def read():
        ragdoll = reading(ctx, game, "ragdoll", actor=copy)
        return dict(picked=(ragdoll.get("picked") or {}).get("ragdoll_index"))

    last, _ = observe_window(ctx, f"[{game or 'host'}] crosshair on a trunk bone", read,
                             lambda row: [] if row["picked"] in wanted else [f"picked {row['picked']}"], seconds)
    return last["picked"]


def aim_at_trunk(ctx, dragger, copy, held_from, along, tries):
    """The bone the crosshair ends on, and every bone it found on the spine's tries.

    The grab springs the ragdoll bone under the crosshair (40555). A spring on a limb only stretches it, and on the
    pelvis the body pivots (physics.md, "Dragging a corpse"), so the spine comes first."""
    spine, picks = TRUNK_BONES[:-1], []
    # From the eyes: a third-person camera's crosshair ray starts behind the player (expect_crosshair).
    camera_state = lambda: ctx.player_command(dragger, {"cmd": "camera"}).get("state")
    for bearing, crouched, spot in tries:
        log(f"[{dragger or 'host'}] drags toward bearing {bearing:.0f}{' crouched' if crouched else ''}")
        ctx.sneak(dragger, crouched)
        ctx.place_before(dragger, copy, math.dist(spot[:2], held_from[:2]), position=spot)
        if camera_state() in (8, 9):
            ctx.hold_key(dragger, "f", 0.1)
            until(ctx, f"[{dragger or 'host'}] first person", camera_state,
                  lambda value: combat.expected(value, 0, "camera"), 5, setup=True)
        for trunk in spine:
            # Nudged around each bone, as a player moves the crosshair: an arm across the trunk takes the ray (bone 14).
            for shift, lift in ((0, 0), (0, -8), (0, 8), (8, 0), (-8, 0)):
                parts = body_parts(ctx, dragger, copy)
                if trunk >= len(parts):
                    raise Inconclusive(f"missing trunk bone {trunk}")
                x, y, z = toward(parts[trunk]["position"], along, shift)
                ctx.turn_to(instance=dragger, face=[x, y, z + lift])
                picks.append(picked_bone(ctx, dragger, copy, spine, 0.5))
                if picks[-1] in spine:
                    return picks[-1], picks
    # No try shows the spine: its pelvis, from the last spot.
    ctx.turn_to(instance=dragger, face=pelvis(ctx, dragger, copy))
    return picked_bone(ctx, dragger, copy, [0], 1), picks


@contextmanager
def grabbing(ctx, game, body):
    """The player holds the body until the block ends, then lets go with E."""
    ctx.grab(instance=game, target=body)
    try:
        yield
    finally:
        with cleanup(ctx):
            ctx.hold_key(game, "e", 0.1)


def carry_body(ctx, dragger, body, back, label, name):
    held = back
    with RagdollTrace(ctx, label, {dragger: {body: name}}) as trace:
        try:
            ctx.carry(instance=dragger, held=body, buttons=["back"], seconds=back)
        except (Inconclusive, GameCrash):
            raise
        except TestFailure as failure:
            found = re.search(r"\(([0-9.]+) s\): holding broke", str(failure))
            if not found:
                raise
            held = float(found.group(1))
    return held, trace.frames(dragger, body)


def pelvis_travel(frames):
    if not frames or not frames[0].get("bodies") or not frames[-1].get("bodies"):
        raise Inconclusive("drag trace missing pelvis")
    with require_reading():
        return math.dist(*(combat.point((frame["bodies"][0] or {}).get("position")) for frame in (frames[0], frames[-1])))


def body_asleep(ctx, game, form, seconds):
    until(ctx, f"[{game or 'host'}] {form:X} lies still",
          lambda: {game: [body.get("awake") for body in body_parts(ctx, game, form)]}, death.asleep, seconds)
