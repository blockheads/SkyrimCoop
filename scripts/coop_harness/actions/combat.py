"""Actions for the co-op harness."""
import json
import math
import re
import time
from pathlib import Path
from .. import probes
from ..checks import Missing, combat, death, magic
from ..evidence import check, sample, until
from ..game import player_loaded
from .magic import counters, frame, reading, selected, status, three_words
from ..checks.pairs import KILL_MOVE_APART
from ..common import (
    CAMERA_STATES,
    CHARACTER_LAYER,
    FIREBOLT,
    HOME_CELL,
    IRON_ARROW,
    INN,
    IRON_SWORD,
    KILL_MOVE_ALIGN_S,
    KILL_MOVE_BLOW_WINDOW,
    KILL_MOVE_SETTLE_S,
    TRUNK_BONES,
    LYDIA,
    MELEE_GAP,
    ON_GROUND,
    POSITION_TOLERANCE,
    SPELL_GAP,
    TEST_HOME,
    UNRELENTING_FORCE,
    UNRELENTING_FORCE_THREE,
    UNRELENTING_FORCE_WORDS,
    TURN_UN_DISINTEGRATE,
    WOLF,
)
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..comparisons import body_problems, distance
from ..utilities import log
from ..objects import AnimTrace, DYNAMIC_MOTIONS, GodMode, RagdollTrace
from .. import terrain as terrain_views

# The kill move table (scripts/re/kill_moves.py --rows) and the weapons its rows name; dual wield is left out:
# kill_move_on equips one hand.
KILL_MOVE_TABLE = json.loads((Path(__file__).resolve().parents[1] / "kill_moves.json").read_text())
KILL_MOVE_LOG = TEST_HOME / "kill-moves.jsonl"
HEARD_SOUND = 50.0  # a sound term this high is the noise's: movement and weight add little standing still
SURVIVOR_GAP = 600  # units from the enemy: farther than its target, so the nearest player is the one it fights
KILL_MOVE_WEAPONS = {"hands": 0, "dagger": 0x1397E, "sword": IRON_SWORD, "war axe": 0x13790, "mace": 0x13982,
                     "greatsword": 0x1359D, "battleaxe": 0x13980, "warhammer": 0x13981}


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
    """Compare simultaneous poses by each game's own clip time, after the initial slide."""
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
        """Run both swings. Report an uncrossed exchange separately from a broken pair."""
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
            if not cross_swings(ctx, trace, copies, first):
                return False
            down = watch_exchange(ctx)
            winner, loser = sorted(GAMES, key=down.get)
            trace.wait_state(loser, "player", "kill_move", True, 1, after=trace.start)
            until(ctx, "the winner's copy stands where the winner does",
                  lambda: winner_positions(ctx, winner, loser, copies),
                  lambda row: combat.together(row, KILL_MOVE_APART), 3)
            check_bodies(ctx, "copy after crossed kill moves", copies)
        return True


    def kill_move_on(ctx, attacker, base, weapon, behind=False, watch=6.0, strict=False, rest=True, at=None, bearing=None, perks=(), fighting=False):
        """One swing from the kill move table. Preserve measurements even for a plain swing."""
        other = "client" if attacker == "" else ""
        npc, _, copy = ctx.spawn_host_npc(base, restrained=not fighting, goal=at)
        victims = {"": npc, "client": copy}
        report = dict(attacker=attacker or "host", weapon=f"{weapon:X}", behind=behind, action=None, problems=[])
        added, armed = [], False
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
            ctx.draw(attacker)
            stage_pair(ctx, report, attacker, other, victims, bearing, behind)
            trace_pair(ctx, report, attacker, other, killers, victims, watch)
            if rest:
                survey_ragdolls(ctx, report, victims)
            walk_after_pair(ctx, report, attacker)
        except (Missing, Inconclusive) as error:
            if report["problems"]:
                raise ctx.failure(" | ".join(report["problems"] + [str(error)])) from error
            raise Inconclusive(f"kill move {report['action']}: {error}") from error
        finally:
            if fighting:
                with cleanup(ctx):
                    ctx.god_mode(attacker, False)
            for perk in added:
                with cleanup(ctx):
                    ctx.console_on(attacker, f"player.removeperk {perk}")
            if armed:
                with cleanup(ctx):
                    ctx.console_on(attacker, f"player.removeitem {weapon:08X} 1")
            for command in ("disable", "markfordelete"):
                with cleanup(ctx):
                    ctx.console_on("", f"{npc:08X}.{command}")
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
                ctx.press(attacker, "right")
                try:
                    started = trace.wait_state(attacker, "attacker", "kill_move", True, 3)
                finally:
                    with cleanup(ctx):
                        ctx.release(attacker, "right")
                action = trace.action_before(started)
                report["action"] = action and action["event"]
                until(ctx, "the victim dies on every game",
                      lambda: {g: (ctx.actor_snapshot(g, victim[g]).get("state") or {}).get("dead") for g in games},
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
            for command in ("disable", "markfordelete"):
                with cleanup(ctx):
                    ctx.console_on("", f"{npc:08X}.{command}")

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

    def expect_heard(ctx, npc, target, within=5.0):
        """Require CalculateDetection's sound term and the target's own noise together."""
        actor, aim = ctx.resolve(npc, "host"), ctx.resolve(target, "host")

        def sound():
            row = reading(ctx, "", "sight", actor=actor, target=aim)
            return {key: row.get(key) for key in ("target_noise", "sound", "level")}

        seen = until(ctx, f"[host] {npc} hears {target}'s noise", sound, lambda row: combat.heard(row, HEARD_SOUND), within)
        return dict(sound=round(seen["sound"], 1), noise=seen["target_noise"], level=seen["level"])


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

    def closes_in(ctx, npc, back_seconds=6.0, within=300.0, seconds=15.0):
        """The guest's player walks back and the host's `npc` must come to within `within` of the guest's copy while
        fighting that copy: fails with what combat_watch saw (a half-stop drifts at range, or fights someone else)."""
        guest = ctx.client_on_host()
        ctx.act("client", {"name": f"walks back from {npc} {back_seconds:g} s", "ready": ["takes_input"], "buttons": ["back"],
                           "until": [{"for": back_seconds}], "seconds": back_seconds + 2})
        actor = ctx.resolve(npc, "host")

        def read():
            world = status(ctx, "").get("world") or {}
            here = (world.get(str(actor), {}).get("placement") or {}).get("position")
            there = (world.get(str(guest), {}).get("placement") or {}).get("position")
            return dict(combat_sample(ctx, actor, here, time.monotonic()), npc=here, guest=there)

        row = until(ctx, f"{npc} closes to {within:g} while fighting the guest's copy {guest:X}",
                    read, lambda row: combat.closing(row, guest, within), seconds)
        return {k: v for k, v in row.items() if k not in ("npc", "guest")}


    def actor_snapshot(ctx, instance, actor):
        _game = ctx.game(instance)
        return ((_game.read_status() or {}).get("world") or {}).get(str(actor), {})


    def death_state(ctx, instance):
        return ctx.game_state(instance).get("death", {})


    def stands_beside_wall(ctx, instance, east=100.0):
        """That game's player stands on a flat floor with a wall less than `east` units east of it and no floor near its
        height past it (an outer wall): a spot `east` units east at its height is out of the map. Room to the west,
        so a checked spot beside it exists. Candidates from the
        terrain scan, each checked with the game's rays (a wall east, nothing under the spot past it); put_player."""
        scan = ctx.terrain_scan(instance, radius=900.0, cell=20.0)
        reached, _ = terrain_views.walk(scan)
        here = ctx.my_position(instance)

        def flat(row, col, z):
            return all(abs(reached.get((row + r, col + c), 1e9) - z) < 4 for r in (-1, 0, 1) for c in (-2, -1, 0, 1))
        def outer_wall(x, y, z):
            wall = layer_ray(ctx, instance, [x, y, z + 60], [x + east, y, z + 60])
            if not wall.get("hit") or wall["point"][0] - x < 40:
                return None
            under = layer_ray(ctx, instance, [x + east, y, z + 150], [x + east, y, z - 3000])
            if under.get("hit") and abs(under["point"][2] - z) < 150:
                return None
            return {"wall": [round(v) for v in wall["point"]], "under": under.get("point") and [round(v) for v in under["point"]]}
        tried = 0
        for (row, col), z in sorted(reached.items(), key=lambda item: math.dist(terrain_views.centre(scan, *item[0]), here[:2])):
            room = all(abs(reached.get((row + r, col - c), 1e9) - z) < 4 for r in (-2, 0, 2) for c in range(1, 9))
            if not flat(row, col, z) or not room or tried >= 400:
                continue
            tried += 1
            x, y = terrain_views.centre(scan, row, col)
            if not outer_wall(x, y, z):
                continue
            ctx.put_player(instance, [x, y, z])
            # Placed against a wall, its capsule may be pushed out: where it comes to rest must still qualify.
            rest = comes_to_rest(ctx, f"[{instance or 'host'}] comes to rest", lambda: ctx.my_position(instance), 1.5, setup=True)
            if found := outer_wall(*rest):
                found.update({"at": [round(v) for v in rest], "tried": tried})
                log(f"[{instance or 'host'}] stands west of an outer wall: {found}")
                return found
        raise Inconclusive(f"[{instance or 'host'}] no flat floor ({tried} tried) with an outer wall less than {east:g} east")


    def respawns_on_floor(ctx, victim="client", seconds=3.0):
        """Check the line of sight at respawn, the deepest dip and the final footing."""
        survivor = "" if victim else "client"
        sample(ctx, "positions before death", dict(victim=ctx.my_position(victim), survivor=ctx.my_position(survivor)))
        ctx.console_on(victim, "player.kill")
        wait_down(ctx, victim, f"[{victim or 'host'}] is down", 10)
        wait_down(ctx, victim, "respawns after ten clear seconds", 40, False)
        anchor, start = ctx.my_position(survivor), ctx.my_position(victim)
        origin, end = chest_ray(anchor, start)
        sight = layer_ray(ctx, victim, origin, end)
        report = dict(start=[round(v) for v in start], anchor=[round(v) for v in anchor], gap=round(distance(start, anchor)))
        check(ctx, "respawns on the standing player's side of the wall", dict(report, ray=sight), death.wall)
        worst, end_time = None, time.monotonic() + seconds
        while time.monotonic() < end_time:
            here = ctx.my_position(victim)
            if here is None:
                raise Inconclusive("no position while measuring footing")
            floor = ctx.floor_under(victim, here, above=60.0, below=3000.0)
            gap = measured(here[2] - floor[2], "floor gap")
            if worst is None or gap < worst[0]:
                worst = gap, here, floor[2]
        if worst is None:
            raise Inconclusive("no floor samples after revival")
        footing = ctx.local_player(victim).get("character_state")
        check(ctx, "stands on the floor after revival",
              dict(deepest=worst[0], at=worst[1], floor=worst[2], end_gap=gap, state=footing),
              lambda row: death.floor(row, ON_GROUND))
        report.update(deepest=round(worst[0]), at=[round(v) for v in worst[1]], floor=round(worst[2]),
                      end_gap=round(gap), state=footing)
        log(f"[{victim or 'host'}] after its respawn: {report}")
        return report


    def is_dead(ctx, snapshot):
        dead = (snapshot.get("state") or {}).get("dead")
        if type(dead) is not bool:
            raise Inconclusive("missing actor death state")
        return dead


    def effect_spells(ctx, instance):
        return effect_ids(ctx.player_snapshot(instance))


    def death_spectate_respawn(ctx, victim, travel_down=False, drawn=False):
        """An enemy kills one player. Spectate through combat, fight back, then check revival."""
        survivor = "client" if victim == "" else ""
        for game in GAMES:
            ctx.console_on(game, "player.restoreav health 10000")
        ctx.give_sword(survivor)
        ctx.give_sword(victim)
        ctx.sheathe(survivor)
        if drawn:
            ctx.draw(victim)
            swords = sword_inventory(ctx, victim)
        hidden_host = survivor == ""
        npc = None
        try:
            if hidden_host:
                ctx.console_on("", "player.setav invisibility 1")
            npc, _, copy = ctx.spawn_host_npc(WOLF)
            guest = ctx.client_on_host()
            before = possessions(ctx.player_snapshot(victim))
            fight_player(ctx, victim, survivor, npc, copy, guest)
            witness_death(ctx, victim, survivor, swords if drawn else None, travel_down)
            hold_death(ctx, victim, survivor, npc)
            if travel_down:
                copy = travel_while_dead(ctx, victim, npc)
            cycle_target(ctx, victim)
            end_fight(ctx, survivor, npc, copy)
            recover(ctx, victim, survivor, npc, copy, before, travel_down)
        finally:
            if hidden_host:
                with cleanup(ctx):
                    ctx.console_on("", "player.setav invisibility 0")
            with cleanup(ctx):
                ctx.console_on(victim, "player.restoreav health 10000")
            if npc is not None:
                with cleanup(ctx):
                    ctx.remove_host_npc(npc)


    def hit_lands(ctx, npc, before, what, timeout=2.0):
        """The host's real NPC loses health within `timeout`: the hit landed and its owner applied it."""
        return until(ctx, f"[host] {what} lands", lambda: ctx.host_npc_health(npc), lambda h: combat.hit(h, before), timeout)

    def copy_health_matches(ctx, npc, copy):
        def pair():
            guest = ctx.actors_on("client").get(str(copy)) or {}
            return dict(copy=guest.get("health"), owner=ctx.host_npc_health(npc))

        until(ctx, f"[guest] {copy:X} shows {npc:X}'s health", pair, combat.health_matches, 5)

    def player_health(ctx, instance):
        return (ctx.player_snapshot(instance).get("values") or {}).get("health")


    def friendly_fire(ctx, attacker, weapon):
        """One hit on the other player's copy, measured on the victim's game."""
        victim = "client" if attacker == "" else ""
        for game in GAMES:
            ctx.console_on(game, "player.restoreav health 10000")
        copy = player_copy(ctx, attacker)
        arrows = {g: count_item(ctx, g, IRON_ARROW) for g in GAMES} if weapon == "arrow" else {}
        try:
            if weapon == "sword":
                ctx.give_sword(attacker)
            elif weapon == "arrow":
                ctx.give_bow(attacker)
            else:
                ctx.give_spell(attacker, FIREBOLT)
            ctx.place_before(attacker, copy, MELEE_GAP if weapon == "sword" else SPELL_GAP)
            ctx.draw(attacker)
            before = player_health(ctx, victim)
            initial = asked_damage(ctx, attacker)
            if weapon == "sword":
                ctx.attack(attacker)
            elif weapon == "arrow":
                ctx.shoot(attacker, copy)
            else:
                ctx.cast_spell(attacker, copy, FIREBOLT)
            observe_hit(ctx, attacker, victim, copy, weapon, before, initial)
        finally:
            with cleanup(ctx):
                ctx.sheathe(attacker)
            for game, count in arrows.items():
                with cleanup(ctx):
                    ctx.take_back(game, IRON_ARROW, count)
            with cleanup(ctx):
                ctx.console_on(victim, "player.restoreav health 10000")
        ctx.hold()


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
        ctx.place_before(attacker, copy, MELEE_GAP)
        ctx.draw(attacker)
        ctx.attack(attacker)
        actor_dead(ctx, victim, 0x14, f"[{victim or 'host'}] the blow kills the victim", 5)
        actor_dead(ctx, attacker, copy, f"[{attacker or 'host'}] the copy dies with it", 5)
        ctx.sheathe(attacker)
        return copy


    def hold_respawn(ctx, standing=""):
        """A host wolf fights the `standing` player, then is frozen: the party is in combat, so a downed player stays
        down (HostDeath's recovery waits for no standing player fighting). Returns the wolf; unstage removes it."""
        target = 0x14 if standing == "" else ctx.client_on_host()
        hidden_host = standing != ""
        invisible = ctx.player_command("", {"cmd": "skill", "actor": 0x14, "index": 54})["level"] if hidden_host else 0
        if hidden_host:
            # Keep the closer host unseen while the wolf takes its target, as death_spectate_respawn does.
            ctx.console_on("", "player.setav invisibility 1")
        npc = None
        try:
            npc, _, _ = ctx.spawn_host_npc(WOLF)
            # It picks its own target first (Lydia, on the stage): a new combat on the standing player.
            ctx.console_on("", f"{npc:X}.stopcombat")
            ctx.console_on("", f"{npc:X}.startcombat {target:X}")
            until(ctx, "the wolf fights the standing player", lambda: (ctx.host_world(npc).get("ai") or {}).get("combat_target"),
                  lambda actual: combat.expected(actual, target, "wolf target"), 5, setup=True)
            ctx.freeze("", npc)
            return npc

        except BaseException:
            if npc is not None:
                for line in (f"{npc:X}.disable", f"{npc:X}.markfordelete", "player.stopcombat"):
                    with cleanup(ctx):
                        ctx.console_on("", line)
            raise
        finally:
            if hidden_host:
                with cleanup(ctx):
                    ctx.console_on("", f"player.setav invisibility {invisible}")


    def floor_beneath(ctx, instance, x, y, near_z, span=150.0):
        """The floor's height under (x, y) within `span` of `near_z`, by a ray down that goes on through characters
        (layer 30) and bodies (32); None when there is none."""
        top = near_z + span
        for _ in range(16):  # a lying ragdoll's bones overlap: 6 units past each
            hit = layer_ray(ctx, instance, [x, y, top], [x, y, near_z - span])
            if not hit.get("hit") or hit.get("layer") not in (30, 32):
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
                    way = (math.sin(math.radians(bearing)), math.cos(math.radians(bearing)))
                    for lift in (15.0, 60.0):
                        start = [x, y, floor + lift]
                        end = [x + way[0] * (need + 40), y + way[1] * (need + 40), floor + lift]
                        hit = layer_ray(ctx, instance, start, end)
                        if hit.get("hit") and hit.get("layer") not in (30, 32):
                            clear = min(clear, math.dist(start, hit["point"]))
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
            way = (math.sin(math.radians(bearing)), math.cos(math.radians(bearing)))
            clear = reach
            for lift in (15.0, 60.0):
                start = [at[0], at[1], at[2] + lift]
                end = [at[0] + way[0] * reach, at[1] + way[1] * reach, at[2] + lift]
                hit = layer_ray(ctx, instance, start, end)
                if hit.get("hit"):
                    clear = min(clear, math.dist(start, hit["point"]))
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
        held_from = lying[0]
        # Sight across the trunk, on the same floor, to avoid grabbing a limb past the pelvis.

        mx, my = (sum(p[0] for p in lying) / len(lying), sum(p[1] for p in lying) / len(lying))
        sxx = sum((p[0] - mx) ** 2 for p in lying)
        syy = sum((p[1] - my) ** 2 for p in lying)
        sxy = sum((p[0] - mx) * (p[1] - my) for p in lying)
        along = math.degrees(0.5 * math.atan2(2 * sxy, sxx - syy))  # from east, counterclockwise
        across = (90.0 - along + 90.0) % 360.0  # its bearing (0 north, 90 east), turned a right angle
        # On the body's own floor: a spot up on the stage leaves it out of reach (duo 2026-12-05, 199 units).
        floor_at = lambda x, y: ctx.floor_beneath(dragger, x, y, held_from[2])
        level = floor_at(held_from[0], held_from[1])
        spots = {}
        for side in (across, (across + 180.0) % 360.0):
            x, y = held_from[0] + 70 * math.sin(math.radians(side)), held_from[1] + 70 * math.cos(math.radians(side))
            if level is not None and (floor := floor_at(x, y)) is not None and abs(floor - level) < 20:
                spots[side] = [x, y, floor + 2]
        if not spots:
            raise Inconclusive(f"[{dragger or 'host'}] no spot beside the body's trunk on its floor (bearings {across:.0f}, "
                              f"{(across + 180) % 360:.0f})")
        # Its ends last, pulled along its length: past the head or the feet when its arms hide the trunk from the sides.
        ends = {}
        for end in ((90.0 - along) % 360.0, (270.0 - along) % 360.0):
            x, y = held_from[0] + 90 * math.sin(math.radians(end)), held_from[1] + 90 * math.cos(math.radians(end))
            if level is not None and (floor := floor_at(x, y)) is not None and abs(floor - level) < 20:
                ends[end] = [x, y, floor + 2]
        # The more open side first; the other if an arm or the pelvis hides the spine from it (duo 2026-12-05: bone 16).
        sides = sorted(spots, key=lambda side: -ctx.open_bearing(dragger, held_from, bearings=[side])[1])
        # By its spine: the grab springs the ragdoll bone under the crosshair (40555); a spring on a limb only stretches
        # it, and on the pelvis the body pivots (physics.md, "Dragging a corpse").
        # Aimed from the eyes: a third-person camera's crosshair ray starts behind the player (expect_crosshair).
        camera = lambda: ctx.player_command(dragger, {"cmd": "camera"})
        def pick(indices, seconds):
            def read():
                ragdoll = reading(ctx, dragger, "ragdoll", actor=copy)
                return dict(picked=(ragdoll.get("picked") or {}).get("ragdoll_index"))

            last, _ = observe_window(ctx, f"[{dragger or 'host'}] crosshair on a trunk bone", read,
                                     lambda row: [] if row["picked"] in indices else [f"picked {row['picked']}"], seconds)
            return last["picked"]

        picked = None
        spine = TRUNK_BONES[:-1]
        # Standing, then crouched: the lower eye's ray passes under an arm lying across the trunk.
        tries = [(side, low, spots[side]) for low in (False, True) for side in sides] + [(end, True, at) for end, at in ends.items()]
        picks = []
        for bearing, crouched, spot in tries:
            log(f"[{dragger or 'host'}] drags toward bearing {bearing:.0f}{' crouched' if crouched else ''}")
            ctx.sneak(dragger, crouched)
            ctx.place_before(dragger, copy, math.dist(spot[:2], held_from[:2]), position=spot)
            if camera().get("state") in (8, 9):
                ctx.hold_key(dragger, "f", 0.1)
                until(ctx, f"[{dragger or 'host'}] first person", lambda: camera().get("state"),
                      lambda value: combat.expected(value, 0, "camera"), 5, setup=True)
            # Nudged around each bone, as a player moves the crosshair: an arm across the trunk takes the ray (bone 14).
            ax, ay = math.cos(math.radians(along)), math.sin(math.radians(along))
            nudges = [(0, 0, 0), (0, 0, -8), (0, 0, 8), (8 * ax, 8 * ay, 0), (-8 * ax, -8 * ay, 0)]
            for trunk in spine:
                for dx, dy, dz in nudges:
                    parts = body_parts(ctx, dragger, copy)
                    if trunk >= len(parts):
                        raise Inconclusive(f"missing trunk bone {trunk}")
                    at = parts[trunk]["position"]
                    ctx.turn_to(instance=dragger, face=[at[0] + dx, at[1] + dy, at[2] + dz])
                    picked = pick(spine, 0.5)
                    picks.append(picked)
                    if picked in spine:
                        break
                if picked in spine:
                    break
            if picked in spine:
                break
        else:
            # Neither side shows the spine: its pelvis, from the last side.
            ctx.turn_to(instance=dragger, face=pelvis(ctx, dragger, copy))
            picked = pick([0], 1)
        check(ctx, "the crosshair finds a trunk bone", dict(picked=picked, attempts=picks),
              lambda row: [] if row["picked"] in TRUNK_BONES else [f"last pick {row['picked']}, prior picks {row['attempts']}"],
              setup=True)

        ctx.grab(instance=dragger, target=copy)
        try:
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
                ctx.hold_key(dragger, "e", 0.1)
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
        ctx.grab(instance=dragger, target=copy)
        try:
            if lift:
                return ctx.lift_measure(dragger, copy)
            held, frames = carry_body(ctx, dragger, copy, back, "drag-once", "the dragged copy")
        finally:
            with cleanup(ctx):
                ctx.hold_key(dragger, "e", 0.1)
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
            ctx.grab(instance=dragger, target=body)
            try:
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
                    ctx.hold_key(dragger, "e", 0.1)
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


    def shout_at_lying_player(ctx, attacker, health=0, respawn=True):
        """Push first. A low-health victim with the Black Book reward must disintegrate and return opaque."""
        victim = "client" if attacker == "" else ""
        copy = player_copy(ctx, attacker)
        saved = shout_settings(ctx, attacker)
        had_reward = black_book(ctx, "")
        try:
            if health > 0:
                ctx.console_on("", "set DLC2BlackBookReward3 to 1")
                until(ctx, "the guest holds the Black Book reward", lambda: black_book(ctx, "client"),
                      lambda seen: combat.expected(seen, True, "reward"), 5, setup=True)
            learn_force(ctx, attacker)
            ctx.console_on(victim, "player.restoreav health 10000")
            ctx.place_before(attacker, copy, 300, bearing=90)
            selected(ctx, attacker, UNRELENTING_FORCE, "the three-word Unrelenting Force shout is equipped")
            knock_state(ctx, victim, 0x14, "the victim stands before its push", 25, lying=False, setup=True)
            ctx.console_on(victim, "player.pushactoraway player 5")
            knock_state(ctx, victim, 0x14, "the victim lies in its ragdoll", 5, setup=True)
            knock_state(ctx, attacker, copy, "the victim's copy lies", 5)
            if health > 0:
                initial = ctx.player_snapshot(victim)
                hidden = (initial.get("mod") or {}).get("body_hidden")
                if type(hidden) is not bool:
                    raise Inconclusive("missing body visibility before the shout")
                current = measured((initial.get("values") or {}).get("health"), "victim health")
                ctx.console_on(victim, f"player.damageav health {max(0.0, current - health):g}")
            before = player_health(ctx, victim)
            three_words(ctx, attacker, UNRELENTING_FORCE_THREE, "the native three-word shout is cast")
            if health > 0:
                disintegrates(ctx, victim)
            else:
                until(ctx, "the shout hits the lying victim", lambda: ctx.player_health(victim),
                      lambda now: combat.hit(now, before, 1), 5)
            start = frame(ctx, victim)
            until(ctx, "the victim's game keeps running", lambda: frame(ctx, victim),
                  lambda now: combat.frames(now, start, 120), 10)
            if health > 0 and respawn:
                until(ctx, "the victim respawns with its body, opaque, shown as before",
                      lambda: visibility(ctx.player_snapshot(victim)), lambda row: magic.opaque(row, hidden), 40)
        finally:
            if health > 0 and not had_reward:
                with cleanup(ctx):
                    ctx.console_on("", "set DLC2BlackBookReward3 to 0")
            restore_force(ctx, attacker, saved)


    def body_report(ctx, instance):
        """That game's player's body, as both games show it: where the actor stands, how its skeleton stands over the
        floor (pose), its ragdoll's bodies, its knock state and death; then its copy's on the other game."""
        other = "" if instance else "client"
        def part(snapshot):
            return {"position": (snapshot.get("placement") or {}).get("position"), "pose": snapshot.get("pose"),
                    "ragdoll": snapshot.get("ragdoll"), "knock": (snapshot.get("state") or {}).get("knock"),
                    "dead": (snapshot.get("state") or {}).get("dead"), "alpha": (snapshot.get("state") or {}).get("alpha"),
                    "body_hidden": (snapshot.get("mod") or {}).get("body_hidden"),
                    "visuals": snapshot.get("visuals"), "has_3d": (snapshot.get("placement") or {}).get("has_3d"),
                    "shown": {k: (snapshot.get("mod") or {}).get(k)
                              for k in ("visuals_shown", "fade_state", "pose_visibility")}}
        return {"own": part(ctx.player_snapshot(instance)), "copy": part(copy_snapshot(ctx, other))}


    def alpha_trace(ctx, victim, seconds=30.0):
        """The victim's player's alpha (state.alpha, Papyrus SetAlpha's) on its own game and on its copy in the other,
        with its death, every half second for `seconds`: one line per change."""
        other = "" if victim else "client"
        lines, last, end = [], None, time.time() + seconds
        while time.time() < end:
            own = ctx.player_snapshot(victim)
            mirror = copy_snapshot(ctx, other)
            now = ((own.get("state") or {}).get("alpha"), (own.get("state") or {}).get("dead"), (mirror.get("state") or {}).get("alpha"))
            if now != last:
                lines.append(f"{seconds - (end - time.time()):5.1f}s own alpha {now[0]} dead {now[1]}, copy alpha {now[2]}")
                last = now
            time.sleep(0.5)
        return lines


    def fus_ro_dah_player(ctx, attacker):
        """Both games see the fall and recovery after the full three-word shout."""
        saved = shout_settings(ctx, attacker)
        try:
            victim = "client" if attacker == "" else ""
            copy = player_copy(ctx, attacker)
            learn_force(ctx, attacker)
            ctx.console_on(attacker, "player.restoreav health 10000")
            ctx.console_on(victim, "player.restoreav health 10000")
            stage_shout(ctx, attacker, victim, copy)
            selected(ctx, attacker, UNRELENTING_FORCE, "the three-word Unrelenting Force shout is equipped")
            start = ctx.my_position(victim)
            three_words(ctx, attacker, UNRELENTING_FORCE_THREE, "the native three-word shout is cast")
            knock_state(ctx, victim, 0x14, "the victim is knocked down", 5)
            knock_state(ctx, attacker, copy, "the victim's copy is knocked down", 5)
            until(ctx, "the shout displaces the victim", lambda: ctx.my_position(victim),
                  lambda at: combat.moved(at, start, 30, horizontal=True), 5)
            knock_state(ctx, victim, 0x14, "the victim gets up alive", 25, lying=False, alive=True)
            knock_state(ctx, attacker, copy, "the copy gets up with its owner", 5, lying=False)
            ctx.face(victim, player_copy(ctx, victim))
            walk(ctx, victim, "the recovered player can walk again", 30)
        finally:
            restore_force(ctx, attacker, saved)


    def spell_hits_host_npc(ctx, spell, name):
        """The copy must never take the spell independently of the host."""
        npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
        ctx.give_spell("client", spell)
        ctx.place_before("client", copy, SPELL_GAP)
        ctx.draw("client")
        before = npc_health(ctx, npc)

        def read():
            row = dict(before=before, owner=ctx.host_npc_health(npc),
                       copy=ctx.actors_on("client").get(str(copy), {}).get("health"))
            if differences := combat.spell_damage(row):
                check(ctx, "the copy applied the spell itself", row, lambda _: differences)
            return row

        try:
            ctx.cast_spell("client", copy, spell)
            until(ctx, f"[host] the guest's {name} lands", read, combat.spell_landed, 3)
        finally:
            with cleanup(ctx):
                ctx.stop_casting("client")
        health_feedback(ctx, npc, copy)
        ctx.hold()

    def kill_credit(ctx, weapon):
        """The guest attacks through the final blow. The host must credit that character."""
        npc, _, copy = ctx.spawn_host_npc(WOLF, restrained=True)
        guest = player_copy(ctx, "")
        front = heading(ctx.actors_on("client").get(str(copy), {}))
        with GodMode(ctx):
            if weapon == "spell":
                ctx.give_spell("client", FIREBOLT)
                ctx.place_before("client", copy, SPELL_GAP, front)
            else:
                ctx.give_sword("client")
                ctx.place_before("client", copy, MELEE_GAP, front)
            ctx.draw("client")
            for hit in range(1, 16):
                if strike_wolf(ctx, npc, copy, guest, weapon, hit):
                    break
                if hit == 1 and weapon == "melee":
                    health_feedback(ctx, npc, copy)
            actor_dead(ctx, "", npc, "[host] the wolf dies", 8)
        killer = until(ctx, "[host] killer recorded", lambda: (ctx.host_world(npc).get("ai") or {}).get("killer"),
                       lambda value: [] if combat.require(value, "killer", int) else ["no killer yet"], 5)
        check(ctx, f"[host] guest credited after {hit} hits", killer,
              lambda value: combat.expected(value, guest, "killer"))
        until(ctx, "[guest] the wolf's copy dies too", lambda: ctx.actors_on("client").get(str(copy), {}).get("dead"),
              lambda dead: combat.expected(dead, True, "copy dead"), 5)
        body_at_rest(ctx, npc, copy)
        ctx.hold()


    def active_spells(ctx, instance, actor):
        """The spells of the actor's active effects in that game."""
        return set(effect_ids(ctx.actor_snapshot(instance, actor)))

    def shown_visuals(ctx, instance, form_id):
        """Include the one-shot shaders that are already fading out."""
        shown = (ctx.actor_snapshot(instance, form_id).get("mod") or {}).get("visuals_shown")
        if not isinstance(shown, list):
            raise Inconclusive(f"missing visuals for {form_id:X}")
        return set(shown)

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


GAMES = ("", "client")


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
    value = (row.get("placement") or {}).get("position")
    try:
        return combat.point(value)
    except Missing as error:
        raise Inconclusive(str(error)) from error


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
    return until(ctx, label, lambda: (ctx.actor_snapshot(game, actor).get("state") or {}).get("dead"),
                 lambda value: combat.expected(value, True, f"{actor:X} dead"), seconds)


def graph_flag(ctx, game, name):
    reply = reading(ctx, game, "graph_bool", actor=0x14, names=[name])
    value = (reply.get("values") or {}).get(name)
    if reply.get("missing") != [] or type(value) is not bool:
        raise Inconclusive(f"[{game or 'host'}] missing graph variable {name}")
    return value


def walk(ctx, game, label, minimum):
    start = ctx.my_position(game)
    ctx.press(game, "forward")
    try:
        until(ctx, label, lambda: ctx.my_position(game),
              lambda now: combat.moved(now, start, minimum, horizontal=True), 5)
    finally:
        with cleanup(ctx):
            ctx.release(game, "forward")


def camera(ctx, game, label, *, third=False):
    mode = CAMERA_STATES.index("third person") if third else None
    return check(ctx, f"[{game or 'host'}] {label}", reading(ctx, game, "camera"),
                 lambda view: death.camera(view, CHARACTER_LAYER, mode))


def spectate(ctx, game):
    until(ctx, "spectator camera has a standing player", lambda: ctx.death_state(game).get("spectating"),
          lambda who: [] if combat.require(who, "spectating", int) else ["no spectator target"], 10)
    camera(ctx, game, "spectating")
    ctx.player_command(game, {"cmd": "first_person"})
    third = CAMERA_STATES.index("third person")
    view = until(ctx, f"[{game or 'host'}] spectator returns to third person", lambda: reading(ctx, game, "camera"),
                 lambda row: combat.expected(row.get("state"), third, "camera state"), 3)
    check(ctx, "spectating after the POV key", view, lambda row: death.camera(row, CHARACTER_LAYER, third))


def health_feedback(ctx, npc, copy):
    ctx.copy_health_matches(npc, copy)
    ctx.health_bar_shows("client", copy)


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


def body_at_rest(ctx, npc, copy):
    rest = comes_to_rest(ctx, "[host] the wolf's body comes to rest",
                         lambda: (ctx.host_world(npc).get("placement") or {}).get("position"), 0.5)
    until(ctx, "[guest] the copy's body lies with it",
          lambda: dict(owner=rest, copy=ctx.actors_on("client").get(str(copy), {}).get("actual")),
          lambda row: combat.together(row, POSITION_TOLERANCE), 3)


def kill_opportunity(ctx, game, victim):
    reply = reading(ctx, game, "kill_move_check", victim=victim)
    return dict(victim=victim, **{k: reply.get(k) for k in ("should_attack_kill", "attack_target", "killable")})


def asked_damage(ctx, game):
    value = (counters(ctx, game).get("health asked") or {}).get("sum")
    if type(value) is not int:
        raise Inconclusive(f"[{game or 'host'}] missing requested damage counter")
    return value


def victim_health(ctx, attacker, victim, copy):
    return dict(owner=ctx.player_health(victim), copy=ctx.actors_on(attacker).get(str(copy), {}).get("health"))


def observe_hit(ctx, attacker, victim, copy, weapon, before, initial):
    label = f"[{victim or 'host'}]"
    until(ctx, f"{label} the victim takes the {weapon}", lambda: ctx.player_health(victim),
          lambda health: combat.hit(health, before), 3)
    matched = until(ctx, "the attacker's copy shows the victim's health",
                    lambda: victim_health(ctx, attacker, victim, copy), combat.health_matches, 5)
    start = time.monotonic()

    def read():
        snapshot = ctx.player_snapshot(victim)
        return dict(after=(snapshot.get("values") or {}).get("health"), target=(snapshot.get("ai") or {}).get("combat_target"),
                    settled=matched["owner"], elapsed=time.monotonic() - start)

    def observed(row):
        if combat.number(row["after"], "victim health") < row["settled"] - 0.5:
            return []  # Stop immediately and judge the second drop with the hit counter.
        return combat.elapsed(row["elapsed"], 1)

    final = until(ctx, f"{label} one second with no second hit", read, observed, 2)
    asked = (asked_damage(ctx, attacker) - initial) / 100
    check(ctx, f"{label} one {weapon} hit", dict(final, weapon=weapon, before=before, asked=asked), combat.single_hit)


def effect_ids(snapshot):
    try:
        return sorted(magic.active_spells(snapshot.get("effects")))
    except Missing as error:
        raise Inconclusive(str(error)) from error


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
        try:
            combat.point(ray.get("point"), "hit point")
            combat.require(ray.get("layer"), "hit layer", int)
        except Missing as error:
            raise Inconclusive(str(error)) from error
    return ray


def chest_ray(anchor, start):
    try:
        a, b = combat.point(anchor), combat.point(start)
    except Missing as error:
        raise Inconclusive(str(error)) from error
    way = [b[i] - a[i] for i in range(2)]
    length = math.hypot(*way) or 1.0
    # Start past the standing player's capsule.
    return [a[0] + way[0] / length * 40, a[1] + way[1] / length * 40, a[2] + 100], [*b[:2], b[2] + 100]


def sword_inventory(ctx, victim):
    return dict(loose={game: sorted(ctx.loose_swords(game)) for game in GAMES},
                carried=count_item(ctx, victim, IRON_SWORD))


def possessions(actor):
    try:
        hands = combat.ids((actor.get("state") or {}).get("hands"), "hands", 2)
    except Missing as error:
        raise Inconclusive(str(error)) from error
    return dict(magicka=measured((actor.get("values") or {}).get("magicka"), "magicka"),
                effects=effect_ids(actor), hands=hands)


def copy_snapshot(ctx, game):
    row = ctx.game(game).read_status(live=True) or {}
    copy = ctx.other_player(row.get("actors") or {})
    return (row.get("world") or {}).get(str(copy)) or {}


def fight_player(ctx, victim, survivor, npc, copy, guest):
    ctx.place_before(victim, copy if victim else npc, MELEE_GAP)
    if not victim:
        ctx.place_before(survivor, copy, SURVIVOR_GAP)
    else:
        until(ctx, "the host sees the victim beside the staged enemy",
              lambda: dict(owner=ctx.my_position(victim), copy=position(ctx.actor_snapshot("", guest))),
              lambda pair: combat.together(pair, 4, strict=True), 10, setup=True)
    wound_player(ctx, victim, 5)
    target, observer = (guest, 0x14) if victim else (0x14, guest)
    ctx.console_on("", f"{npc:X}.startcombat {target:X}")

    def attack():
        host = status(ctx, "")
        local = status(ctx, victim) if victim else host
        wolf = (host.get("world") or {}).get(str(npc)) or {}
        seen = (local.get("world") or {}).get(str(copy if victim else npc)) or {}
        player = local.get("player") or {}
        return dict(down=((local.get("game") or {}).get("death") or {}).get("down"),
                    target=(wolf.get("ai") or {}).get("combat_target"), health=player.get("health"),
                    player=player.get("position"), wolf=(seen.get("placement") or {}).get("position"),
                    visibility=(seen.get("mod") or {}).get("pose_visibility"))

    until(ctx, "the enemy's hit kills the player", attack, lambda row: combat.expected(row["down"], True, "down"), 15)
    if survivor == "":
        ctx.console_on("", "player.setav invisibility 0")
    # A frozen actor cannot take a new target.
    ctx.console_on("", f"{npc:X}.startcombat {observer:X}")
    until(ctx, "the enemy turns on the standing player", lambda: (ctx.host_world(npc).get("ai") or {}).get("combat_target"),
          lambda current: combat.expected(current, observer, "wolf target"), 5)
    ctx.freeze("", npc)


def witness_death(ctx, victim, survivor, swords, travel):
    check(ctx, "the downed player is dead", (ctx.player_snapshot(victim).get("state") or {}).get("dead"),
          lambda value: combat.expected(value, True, "dead"))
    camera(ctx, victim, "the death camera")
    until(ctx, "the other game's copy dies with its owner",
          lambda: (copy_snapshot(ctx, survivor).get("state") or {}).get("dead"),
          lambda value: combat.expected(value, True, "copy dead"), 5)
    if swords is not None:
        check(ctx, "the dead player keeps its sword", sword_inventory(ctx, victim),
              lambda row: death.retained(row, swords))
    if not travel:
        form = player_copy(ctx, survivor)
        trace = RagdollTrace(ctx, "death-spectate", {victim: {0x14: "the dead player"}, survivor: {form: "its copy"}})
        try:
            with trace:
                ctx.ragdoll_lies_as_owner(victim, 0x14, survivor, form, trace)
        except TestFailure:
            log(f"the dead player's bodies: {trace.report()}; samples {trace.folder}")
            raise
    spectate(ctx, victim)


def hold_death(ctx, victim, survivor, npc):
    def fighting():
        local = status(ctx, victim)
        host = status(ctx, "") if victim else local
        wolf = (host.get("world") or {}).get(str(npc)) or {}
        return dict(status=((local.get("game") or {}).get("death") or {}).get("status"),
                    target=(wolf.get("ai") or {}).get("combat_target"))

    until(ctx, "the host counts combat against the standing player", fighting,
          lambda row: combat.expected(row["status"], "You have fallen. The party is still fighting.", "death status"), 5)
    started = time.monotonic()

    def read():
        local = status(ctx, victim)
        own = (local.get("world") or {}).get("20") or {}
        row = dict(online=(local.get("line") or {}).get("online"),
                   down=((local.get("game") or {}).get("death") or {}).get("down"),
                   dead=(own.get("state") or {}).get("dead"),
                   copy_dead=(copy_snapshot(ctx, survivor).get("state") or {}).get("dead"),
                   elapsed=time.monotonic() - started)
        if differences := death.during_combat(row):
            check(ctx, "death persists through combat", row, lambda _: differences)
        return row

    until(ctx, "the vanilla five-second death reload never fires", read, death.held, 8)


def travel_while_dead(ctx, victim, npc):
    ctx.both_go(INN)
    row = status(ctx, victim)
    actor = (row.get("world") or {}).get("20") or {}
    check(ctx, "party travel keeps the follower dead",
          dict(dead=(actor.get("state") or {}).get("dead"), down=((row.get("game") or {}).get("death") or {}).get("down")),
          lambda values: [p for k, v in values.items() for p in combat.expected(v, True, k)])
    camera(ctx, victim, "the dead follower after party travel")
    ctx.both_go(HOME_CELL)
    session = until(ctx, "the enemy is assigned after travel", lambda: ctx.host_npc_state(npc).get("session_id"),
                    lambda value: [] if combat.require(value, "session", int) >= 0 else ["unassigned"], 10)
    return ctx.copy_of("client", session)


def cycle_target(ctx, victim):
    watched = ctx.death_state(victim).get("spectating")
    if not watched:
        raise Inconclusive("no spectator target before cycling")
    ctx.tap_key(victim, 0xCD)
    ctx.player_command(victim, {"cmd": "mouse", "button": 0, "down": True})
    ctx.player_command(victim, {"cmd": "mouse", "button": 0, "down": False})
    check(ctx, "cycling keeps the sole standing player", ctx.death_state(victim).get("spectating"),
          lambda value: combat.expected(value, watched, "spectator target"))


def end_fight(ctx, survivor, npc, copy):
    ctx.console_on("", f"{npc:X}.forceav health 1")
    ctx.freeze("", npc, False)
    ctx.console_on("", f"{npc:X}.setrestrained 1")
    ctx.place_before(survivor, copy if survivor else npc, MELEE_GAP)
    ctx.draw(survivor)
    ctx.attack(survivor)
    until(ctx, "the standing player's blow kills the enemy", lambda: ctx.host_npc_state(npc).get("dead"),
          lambda dead: combat.expected(dead, True, "wolf dead"), 8)
    until(ctx, "the enemy's copy dies too", lambda: ctx.actors_on("client").get(str(copy), {}).get("dead"),
          lambda dead: combat.expected(dead, True, "copy dead"), 5)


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


def recover(ctx, victim, survivor, npc, copy, before, travel):
    until(ctx, "the party leaves combat", lambda: ctx.death_state(victim).get("status"), death.countdown, 10)
    clear = time.monotonic()
    wait_down(ctx, victim, "the player respawns beside the standing party", 14, False)
    check(ctx, "both games still show the enemy dead",
          dict(host=ctx.host_npc_state(npc).get("dead"), guest=(ctx.actor_snapshot("client", copy).get("state") or {}).get("dead")),
          lambda row: [p for who, dead in row.items() for p in combat.expected(dead, True, who)])
    until(ctx, "the living player stands with its engine state and controls back", lambda: recovered_player(ctx, victim),
          lambda row: death.controls(row, ON_GROUND), 8)
    elapsed = time.monotonic() - clear
    local = status(ctx, victim)
    check(ctx, "revival beside the standing player after combat",
          dict(elapsed=elapsed, victim=(local.get("player") or {}).get("position"), survivor=ctx.my_position(survivor),
               spectating=((local.get("game") or {}).get("death") or {}).get("spectating")),
          lambda row: death.revival(row, travel))
    camera(ctx, victim, "after the respawn")
    walk(ctx, victim, "the respawned player can walk again", 12)
    until(ctx, "the revived player holds what it held", lambda: (ctx.player_snapshot(victim).get("state") or {}).get("hands"),
          lambda hands: combat.expected(combat.ids(hands, "hands", 2), before["hands"], "hands"), 3)
    ctx.draw(victim)
    ctx.attack(victim)
    ctx.sheathe(victim)
    check(ctx, "the revived player retains its effects", ctx.effect_spells(victim),
          lambda effects: combat.expected(effects, before["effects"], "effects"))
    check(ctx, "the revived player's copy is alive", (copy_snapshot(ctx, survivor).get("state") or {}).get("dead"),
          lambda value: combat.expected(value, False, "copy dead"))
    until(ctx, "the copy retains its owner's magicka after respawn",
          lambda: (copy_snapshot(ctx, survivor).get("values") or {}).get("magicka"),
          lambda value: death.magicka(value, before["magicka"]), 5)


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
                _, missing = observe_window(ctx, f"[{first or 'host'}] its pair starts first", actions,
                                            lambda row: [] if row[first] else ["no paired action"], 1)
                if missing:
                    return False
        _, missing = observe_window(ctx, "each game started its own pair", actions,
                                    lambda row: [f"[{g or 'host'}] no paired action" for g in GAMES if not row[g]], 1)
        return not missing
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
            raise ctx.failure(f"both players died {time.monotonic() - start:.1f}s after the kill moves crossed")
    return check(ctx, "one player dies during the crossed kill moves", down, death.one_winner)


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


def stage_pair(ctx, report, attacker, other, victims, bearing, behind):
    npc, copy = victims[""], victims["client"]
    health = measured((ctx.host_world(npc).get("values") or {}).get("health"), "victim health")
    ctx.console_on("", f"{npc:08X}.damageav health {health - 3:.0f}")
    front = heading(copy_near_death(ctx, "client", copy, 5, 3, strict=True))
    side = bearing if bearing is not None else front + (180 if behind else 0)
    ctx.place_before(attacker, victims[attacker], MELEE_GAP, side)
    ctx.place_before(other, victims[other], 300, side + 90)
    world = status(ctx, attacker).get("world") or {}
    report["height"] = round(position(world.get("20", {}))[2] - position(world.get(str(victims[attacker]), {}))[2], 1)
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

        ctx.press(attacker, "right")
        try:
            started, _ = observe_window(ctx, "the attacker enters the kill move", start,
                                        lambda row: [] if row else ["plain swing"], 3)
        finally:
            with cleanup(ctx):
                ctx.release(attacker, "right")
        if started:
            action = trace.action_before(started)
            report["action"] = action and action["event"]

        def dead():
            return {g: (ctx.actor_snapshot(g, victims[g]).get("state") or {}).get("dead") for g in GAMES}

        _, alive = observe_window(ctx, "the victim dies on both games", dead, combat.both_dead, 10)
        report["problems"].extend(alive)

        def states():
            trace.take()
            return {g: {who: combat.pair_states(trace.entries, g, who) for who in ("attacker", "victim")} for g in GAMES}

        last, _ = observe_window(ctx, "everyone has left the pair on both games", states, combat.pair_exit, watch)
        rows = {game: dict(state) for game, state in last.items()}
        for game, row in rows.items():
            blow = kill_blow(trace, game)
            state = ctx.actor_snapshot(game, victims[game]).get("state") or {}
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
            dead = (ctx.actor_snapshot(game, victim).get("state") or {}).get("dead")
            if combat.require(dead, "victim dead", bool):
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
    at = position(ctx.player_snapshot(attacker))
    ctx.player_command(attacker, {"cmd": "input", "button": "back", "down": True})
    try:
        _, problems = observe_window(ctx, f"[{attacker or 'host'}] the attacker walks",
                                     lambda: position(ctx.player_snapshot(attacker)), lambda now: combat.moved(now, at, 30), 3)
        report["problems"].extend(f"[{attacker or 'host'}] attacker after kill move: {p}" for p in problems)
    finally:
        with cleanup(ctx):
            ctx.player_command(attacker, {"cmd": "input", "button": "back", "down": False})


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
    try:
        for bone in parts:
            combat.point(bone.get("position"), "ragdoll position")
    except Missing as error:
        raise Inconclusive(str(error)) from error
    return parts


def pelvis(ctx, game, form):
    return body_parts(ctx, game, form)[0]["position"]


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
    try:
        return math.dist(*(combat.point((frame["bodies"][0] or {}).get("position")) for frame in (frames[0], frames[-1])))
    except Missing as error:
        raise Inconclusive(str(error)) from error


def body_asleep(ctx, game, form, seconds):
    until(ctx, f"[{game or 'host'}] {form:X} lies still",
          lambda: {game: [body.get("awake") for body in body_parts(ctx, game, form)]}, death.asleep, seconds)
