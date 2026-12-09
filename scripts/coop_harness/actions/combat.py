"""Actions for the co-op harness."""
import contextlib
import json
import math
import re
import time
from pathlib import Path
from ..comparisons import is_close
from ..common import (
    FIREBOLT,
    HOME_CELL,
    IRON_ARROW,
    INN,
    IRON_SWORD,
    KILL_MOVE_ALIGN_S,
    KILL_MOVE_APART,
    KILL_MOVE_BLOW_WINDOW,
    KILL_MOVE_DROP,
    KILL_MOVE_RANDOM,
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
from ..errors import TestFailure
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


def kept_until_rest(ctx, copy, seconds=15.0):
    """The guest's kill move on a host NPC `copy` (its form id on the guest): the guest owns it from its claim, and
    when it is a copy again it is dead with every ragdoll body asleep (none: given back mid-fall). Its problems."""
    try:
        ctx.wait_for("[client] the victim is the guest's own (its claim held)",
                     lambda: not (ctx.actor_snapshot("client", copy).get("mod") or {}).get("engine_copy"), 3)
    except TestFailure:
        return ["[client] the victim never became the guest's own (its claim never held)"]
    back = {}
    def given_back():
        snapshot = ctx.actor_snapshot("client", copy)
        if not (snapshot.get("mod") or {}).get("engine_copy"):
            return False
        back["dead"] = ctx.is_dead(snapshot)
        back["awake"] = [i for i, body in enumerate(ctx.ragdoll_of("client", copy)) if body["awake"]] if back["dead"] else []
        return True
    try:
        ctx.wait_for("[client] the victim goes back to the host", given_back, seconds)
    except TestFailure:
        return [f"[client] the victim never went back to the host ({seconds:.0f} s)"]
    if not back["dead"]:
        return ["[client] the victim went back to the host alive"]
    if back["awake"]:
        return [f"[client] the victim went back to the host mid-fall: bodies {back['awake']} awake"]
    return []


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
    """How differently the other game shows the pair than the attacker's: through each game's own clip (from its
    attacker's kill move start, past the slide to the mark, to its victim's KillActor), the largest difference in the attacker-to-victim gap,
    in the victim's height above the attacker and in the victim's turn from the attacker's (units, degrees)."""
    def start(game):
        return next((e["time"] for e in trace.entries if e["game"] == game and e["who"] == "attacker" and e["kind"] == "state"
                     and e["state"].get("kill_move")), None)
    def samples(game):
        t0 = start(game)
        if t0 is None:
            return []
        blow = kill_blow(trace, game)
        end = min(blow["time"] if blow else t0 + KILL_MOVE_ALIGN_S, t0 + KILL_MOVE_ALIGN_S)
        out = []
        poses = {who: [e for e in trace.entries if e["game"] == game and e["who"] == who and e["kind"] == "pos" and e["time"] >= t0]
                 for who in ("attacker", "victim")}
        for mine in poses["attacker"]:
            if mine["time"] > end:
                break
            theirs = min(poses["victim"], key=lambda e: abs(e["time"] - mine["time"]), default=None)
            if theirs is None or abs(theirs["time"] - mine["time"]) > 0.05:
                continue
            gap = math.hypot(theirs["pos"][0] - mine["pos"][0], theirs["pos"][1] - mine["pos"][1])
            turn = (math.degrees(theirs["yaw"] - mine["yaw"]) + 180) % 360 - 180
            out.append((mine["time"] - t0, gap, theirs["pos"][2] - mine["pos"][2], turn))
        return out
    own, seen = samples(attacker), samples(other)
    worst = {"gap": 0.0, "height": 0.0, "turn": 0.0, "at": {}}  # at: when each was worst
    for t, gap, height, turn in seen:
        if t < KILL_MOVE_SETTLE_S:
            continue
        near = min(own, key=lambda s: abs(s[0] - t), default=None)
        if near is None or abs(near[0] - t) > 0.05:
            continue
        for key, value in (("gap", abs(gap - near[1])), ("height", abs(height - near[2])), ("turn", abs((turn - near[3] + 180) % 360 - 180))):
            if value > worst[key]:
                worst[key] = round(value, 1)
                worst["at"][key] = round(t, 2)
    return worst


class CombatActions:

    def equip_weapon(ctx, instance, item):
        """That game's player gets `item` (a form id) and holds it in its hand; 0 is bare hands."""
        if item:
            ctx.equip_in_hand(instance, [f"player.additem {item:08X} 1", f"player.equipitem {item:08X}"], item, "holds the weapon")
            return
        hands = lambda: (ctx.player_snapshot(instance).get("state") or {}).get("hands")
        if not isinstance(held := hands(), list) or len(held) != 2:
            raise ctx.failure(f"[{instance or 'host'}] no hands in its snapshot: {held}")
        if any(held) and not ctx.game(instance).rpc({"cmd": "lower_hands"}).get("ok"):
            raise ctx.failure(f"[{instance or 'host'}] lower_hands refused")
        ctx.wait_for(f"[{instance or 'host'}] both hands are empty", lambda: hands() == [0, 0], 5)


    def kill_move_exchange(ctx, copies, first=None):
        """Both players, one hit from death and moving, swing at each other at once. Returns whether the two games' pairs
        crossed; crossed, the first swing must win: one player down, the other standing. `copies`: each game's copy of the other player.
        `first` ("" the host, "client"): that game swings, and the other only once its pair has started there."""
        games = ("", "client")
        ctx.wait_for("both players are up", lambda: not any(ctx.death_state(game).get("down") for game in games), 40)
        for game in games:
            ctx.console_on(game, "player.restoreav health 10000")
            ctx.draw(game)
        ctx.place_before("", copies[""], MELEE_GAP + 40)
        for game in games:
            ctx.console_on(game, f"player.damageav health {(ctx.player_health(game) or 100) - 3:.3f}")
        for game in games:
            other = copies[game]
            ctx.wait_on(game, "the other player shows one hit from death", lambda a, c=other: (a.get(str(c), {}).get("health") or 100) <= 10, 5)
        trace = AnimTrace(ctx, "kill-moves-cross", {game: {0x14: "player", copies[game]: "other"} for game in games}, video=False)
        with trace:
            def own_pair(game):
                return any(e["game"] == game and e["who"] == "player" and e["kind"] == "action" and e["event"].startswith("pa_")
                           for e in trace.entries)
            def own_pairs():
                trace.take()
                return all(own_pair(game) for game in games)
            held = []
            def hold(game, button):
                ctx.player_command(game, {"cmd": "input", "button": button, "down": True})
                held.append((game, button))
            try:
                hold("", "forward")
                hold("client", "strafe_left")
                order = games if first is None else (first, next(game for game in games if game != first))
                for game in order:
                    ctx.face(game, copies[game])
                    hold(game, "right")
                    if game == first:
                        ctx.wait_for(f"[{first or 'host'}] its pair starts first", lambda: trace.take() or own_pair(first), 1)
                ctx.wait_for("each game started its own pair", own_pairs, 1)
                crossed = True
            except TestFailure:
                crossed = False
            finally:
                for game, button in held:
                    with contextlib.suppress(TestFailure):
                        ctx.player_command(game, {"cmd": "input", "button": button, "down": False})
            if crossed:
                # The first swing wins: one player dies, the other stands through the whole window.
                down = {game: False for game in games}
                watched = time.monotonic()
                while time.monotonic() - watched < KILL_MOVE_BLOW_WINDOW:
                    down = {game: bool(ctx.death_state(game).get("down")) for game in games}
                    if all(down.values()):
                        raise ctx.failure(f"both players died {time.monotonic() - watched:.1f} s after the kill moves crossed")
                if not any(down.values()):
                    raise ctx.failure("nobody died: the first swing should have won")
                for game in games:
                    if down[game]:
                        trace.wait_state(game, "player", "kill_move", True, 1, after=trace.start)
                # How it ended: the winner's copy on the loser's game stands where the winner does.
                winner = next(game for game in games if not down[game])
                loser = next(game for game in games if game != winner)
                places = {}
                def together():
                    places["own"] = ctx.player_snapshot(winner)["placement"]["position"]
                    places["shown"] = ctx.actor_snapshot(loser, copies[loser])["placement"]["position"]
                    return distance(places["own"], places["shown"]) <= KILL_MOVE_APART
                try:
                    ctx.wait_for("the winner's copy stands where the winner does", together, 3)
                except TestFailure:
                    raise ctx.failure(f"[{loser or 'host'}] the winner's copy stands {distance(places['own'], places['shown']):.0f} units "
                                      f"from its owner after the crossed kill moves: {[round(v) for v in places['shown']]} vs "
                                      f"{[round(v) for v in places['own']]}") from None
                for game in games:
                    if problems := body_problems(ctx.actor_snapshot(game, copies[game])):
                        raise ctx.failure(f"[{game or 'host'}] the other player's copy after the crossed kill moves: {'; '.join(problems)}")
        return crossed


    def kill_move_on(ctx, attacker, base, weapon, behind=False, watch=6.0, strict=False, rest=True, at=None, bearing=None, perks=(), fighting=False):
        """`attacker`'s player ("" the host, "client") strikes a restrained host NPC of `base`, one hit from death, with
        `weapon` (a form id; 0 bare hands) from its front or from `behind`. Returns what played (`action`; None: a plain
        swing), each game's time from the action to the death, and `problems`: what a player would see wrong `watch`
        seconds after it (someone still in a kill move or its pair, the victim alive or its kill held, its ragdoll
        missing, keyframed or awake, the two games' bodies apart, an attacker that cannot walk). `strict`: fails on any
        problem, or when no kill move played. `rest` False leaves the lying bodies unread (bugs.md, "A kill move's dead
        copy awake or lying apart"). `at`: the victim's spot (default the stage); `bearing`: the attacker's side of the
        victim (0 north, 90 east) instead of its front or back. `perks`: form ids the attacker holds for the swing (the
        decapitations need SavageStrike or DevastatingBlow). `fighting`: the victim is not restrained but fights the
        attacker (its AI on, the attacker invulnerable), as in a real fight. `height`: the attacker's feet above the victim's, what
        the kill move idles' GetTargetHeight window reads (kill-moves.md, "Slopes")."""
        games = ("", "client")
        other = "client" if attacker == "" else ""
        said = lambda game: game or "host"
        npc, _, copy = ctx.spawn_host_npc(base, restrained=not fighting, goal=at)
        if fighting:
            ctx.god_mode(attacker, True)
            ctx.console_on("", f"{npc:08X}.startcombat {0x14 if attacker == '' else ctx.client_on_host():X}")
        victim = {"": npc, "client": copy}
        killer = {attacker: 0x14, other: ctx.other_player(ctx.actors_on(other))}
        report = {"attacker": said(attacker), "weapon": f"{weapon:X}", "behind": behind, "action": None, "problems": []}
        ctx.console_on(attacker, "set KillMoveRandom to 100")
        for perk in perks:
            ctx.console_on(attacker, f"player.addperk {perk}")
        try:
            ctx.sheathe(attacker)  # an equip into hands left raised by the last kill move plays no counted animation
            ctx.equip_weapon(attacker, weapon)
            ctx.draw(attacker)
            ctx.console_on("", f"{npc:08X}.damageav health {ctx.host_world(npc)['values']['health'] - 3:.0f}")
            ctx.wait_on("client", "the victim's copy shows it one hit from death",
                        lambda actors: (actors.get(str(copy), {}).get("health") or 100) < 5, 3)
            front = math.degrees(ctx.actors_on("client")[str(copy)]["rotation"][2])
            side = bearing if bearing is not None else front + (180 if behind else 0)
            ctx.place_before(attacker, victim[attacker], MELEE_GAP, side)
            ctx.place_before(other, victim[other], 300, side + 90)
            report["height"] = round(ctx.player_snapshot(attacker)["placement"]["position"][2]
                                     - ctx.actor_snapshot(attacker, victim[attacker])["placement"]["position"][2], 1)
            check = {}
            def will_kill():
                check.update(ctx.player_command(attacker, {"cmd": "kill_move_check", "victim": victim[attacker]}))
                return check.get("should_attack_kill") and check.get("attack_target") == victim[attacker]
            try:
                ctx.wait_for(f"[{said(attacker)}] a blow now is a kill move", will_kill, 3)
            except TestFailure:
                pass
            report["check"] = {key: check.get(key) for key in ("should_attack_kill", "killable", "attack_target")}
            report["check"]["victim"] = victim[attacker]
            trace = AnimTrace(ctx, "kill-move-on", {game: {killer[game]: "attacker", victim[game]: "victim"} for game in games}, video=False)
            with trace:
                ctx.press(attacker, "right")
                try:
                    started = trace.wait_state(attacker, "attacker", "kill_move", True, 3)
                except TestFailure:
                    started = None
                finally:
                    ctx.release(attacker, "right")
                if started:
                    action = trace.action_before(started)
                    report["action"] = action and action["event"]
                dead = lambda game: ctx.is_dead(ctx.actor_snapshot(game, victim[game]))
                # The guest holds a host NPC it kills until its body rests, then gives it back (kill-moves.md, "The
                # holder keeps the corpse"): when its victim is a copy again, nothing of its fall is left to follow.
                if started and attacker == "client":
                    report["problems"] += kept_until_rest(ctx, copy)
                try:
                    ctx.wait_for("the victim dies on both games", lambda: all(dead(game) for game in games), 10)
                except TestFailure:
                    report["problems"] += [f"[{said(game)}] the victim is alive 10 s after the blow" for game in games if not dead(game)]
                def last_states():
                    trace.take()
                    return {(game, who): next((e["state"] for e in reversed(trace.entries) if e["game"] == game and e["who"] == who
                                               and e["kind"] == "state"), {}) for game in games for who in ("attacker", "victim")}
                try:
                    ctx.wait_for("everyone has left the pair on both games",
                                 lambda: not any(state.get("kill_move") or state.get("bIsSynced") for state in last_states().values()), watch)
                except TestFailure:
                    pass  # said below: who, on which game, in what state
                trace.take()
                for game in games:
                    for who in ("attacker", "victim"):
                        states = [e for e in trace.entries if e["game"] == game and e["who"] == who and e["kind"] == "state"]
                        last = states[-1]["state"] if states else {}
                        if last.get("kill_move") or last.get("bIsSynced"):
                            report["problems"].append(f"[{said(game)}] the {who} is still in the kill move (kill_move {last.get('kill_move')}, bIsSynced {last.get('bIsSynced')})")
                        # One pair on every game: the other game's copies are in the kill move too (bugs.md, "The
                        # attacker's copy not in its kill move").
                        if started and not any(e["state"].get("kill_move") for e in states):
                            report["problems"].append(f"[{said(game)}] the {who} never entered the kill move")
                        died = next((e for e in states if e["state"].get("life") in (1, 2)), None)  # dying, dead (6: restrained)
                        blow = kill_blow(trace, game, who)
                        if who == "victim" and died and started:
                            report[f"{said(game)}_death_s"] = round(died["time"] - started["time"], 2)
                        # A pair that played is measured on each game: its blow, then its death.
                        if who == "victim" and started and not (died and blow):
                            report["problems"].append(f"[{said(game)}] the victim's {'blow (KillActor, KillMoveEnd)' if not blow else 'death'} was never seen in the trace")
                        if who == "victim" and died and blow and died["time"] < blow["time"] - 0.1:
                            report["problems"].append(f"[{said(game)}] the victim died {blow['time'] - died['time']:.2f} s before its clip's KillActor")
                        if who == "victim" and died and blow:
                            report[f"{said(game)}_blow_to_death_s"] = round(died["time"] - blow["time"], 2)
                            # Its clip's KillActor is the blow: it drops then, not a pose hold later (kill-moves.md).
                            if died["time"] - blow["time"] > KILL_MOVE_DROP:
                                report["problems"].append(f"[{said(game)}] the victim stood {died['time'] - blow['time']:.2f} s after its clip's KillActor before it died")
                    state = ctx.actor_snapshot(game, victim[game]).get("state") or {}
                    if state.get("deferred_kill") or state.get("kill_queued"):
                        report["problems"].append(f"[{said(game)}] the victim's kill is still held (deferred {state.get('deferred_kill')}, queued {state.get('kill_queued')})")
            if started:
                report["apart"] = kill_move_apart(trace, attacker, other)
                if report["apart"]["gap"] > KILL_MOVE_APART or report["apart"]["height"] > KILL_MOVE_APART:
                    report["problems"].append(f"[{said(other)}] the pair stands apart from the {said(attacker)}'s: {report['apart']}")
            def lying():
                return {game: ctx.ragdoll_of(game, victim[game]) if rest and dead(game) else [] for game in games}
            def settled():
                bodies = lying()
                return (not any(body["awake"] for game_bodies in bodies.values() for body in game_bodies)
                        and not ctx.ragdoll_apart(bodies[""], bodies["client"], units=1.0, turn=0.05))
            try:
                # The host's body settles in its own time; its copy is put exactly at that rest and sleeps
                # (physics-sync.md). The copy's own fall can sleep near it first, before that rest arrives, and is woken.
                ctx.wait_for("both games' bodies of the victim come to rest, the copy at the owner's", settled, 30)
            except TestFailure:
                pass  # said below, body by body
            bodies = lying()
            for game in games:
                out = [i for i, body in enumerate(bodies[game]) if not body["in_world"]]
                held = [i for i, body in enumerate(bodies[game]) if body["motion"] == 4]
                awake = [i for i, body in enumerate(bodies[game]) if body["awake"]]
                for what, which in (("out of the world", out), ("keyframed", held), ("awake", awake)):
                    if which:
                        report["problems"].append(f"[{said(game)}] the dead victim's ragdoll: bodies {which} {what}")
            if apart := ctx.ragdoll_apart(bodies[""], bodies["client"], units=1.0, turn=0.05):
                report["problems"].append(f"the victim's body lies differently: {apart}")
            # The attacker walks: a kill move or a held pair leaves its controls dead.
            at = ctx.player_snapshot(attacker)["placement"]["position"]
            ctx.player_command(attacker, {"cmd": "input", "button": "back", "down": True})
            try:
                ctx.wait_for(f"[{said(attacker)}] the attacker walks", lambda: distance(ctx.player_snapshot(attacker)["placement"]["position"], at) > 30, 3)
            except TestFailure:
                report["problems"].append(f"[{said(attacker)}] the attacker cannot walk after its kill move")
            finally:
                ctx.player_command(attacker, {"cmd": "input", "button": "back", "down": False})
        finally:
            ctx.console_on(attacker, f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
            if fighting:
                ctx.god_mode(attacker, False)
            for perk in perks:
                ctx.console_on(attacker, f"player.removeperk {perk}")
            if weapon:  # the one it was given: a second of its kind would take the hand when one is unequipped
                ctx.console_on(attacker, f"player.removeitem {weapon:08X} 1")
            ctx.console_on("", f"{npc:08X}.disable")
            ctx.console_on("", f"{npc:08X}.markfordelete")
        # strict: a scenario's check. A kill move must have played, with nothing wrong after it.
        if strict and (not report["action"] or report["problems"]):
            raise ctx.failure(f"kill move {report['action'] or '(none: a plain swing)'} with {weapon:X}: " + ("; ".join(report["problems"]) or "no pair started"))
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
            before = set((ctx.game("").read_status() or {}).get("world") or {})
            ctx.console_on("", f"player.placeatme {base} 1")
            npc = int(next(iter(ctx.wait_for("[host] the NPC loads", lambda: {key for key in (ctx.game("").read_status() or {}).get("world") or {}
                                                                              if key not in before}, 10))))
            ctx.console_on("", f"{npc:08X}.setrestrained 1")
            victim = {"": npc}
        else:
            npc, _, copy = ctx.spawn_host_npc(base, restrained=True)
            victim = {"": npc, "client": copy}
        report = {"attacker": "alone" if alone else attacker or "host", "weapon": f"{weapon:X}", "action": None}
        ctx.console_on(attacker, "set KillMoveRandom to 100")
        try:
            ctx.sheathe(attacker)
            ctx.equip_weapon(attacker, weapon)
            ctx.draw(attacker)
            health = ctx.actor_snapshot("", npc)["values"]["health"]
            ctx.console_on("", f"{npc:08X}.damageav health {health - 3:.0f}")
            ctx.wait_for("the victim is one hit from death on the attacker's game",
                         lambda: ((ctx.actor_snapshot(attacker, victim[attacker]).get("values") or {}).get("health") or 100) < 5, 5)
            facing = math.degrees(ctx.actor_snapshot(attacker, victim[attacker])["placement"]["rotation"][2])
            ctx.place_before(attacker, victim[attacker], MELEE_GAP, facing + (180 if behind else 0))
            if not alone:
                ctx.place_before("client" if attacker == "" else "", victim["client" if attacker == "" else ""], 300, 90)
            ctx.wait_for("a blow now is a kill move", lambda: (check := ctx.player_command(
                attacker, {"cmd": "kill_move_check", "victim": victim[attacker]})).get("should_attack_kill")
                and check.get("attack_target") == victim[attacker], 5)
            watched = {game: {victim[game]: "victim"} for game in games}
            watched[attacker][0x14] = "attacker"
            with AnimTrace(ctx, "kill-move-ragdoll", watched, video=False) as trace, \
                    RagdollTrace(ctx, "kill-move-ragdoll", {game: {victim[game]: "victim"} for game in games}) as bodies:
                ctx.press(attacker, "right")
                try:
                    started = trace.wait_state(attacker, "attacker", "kill_move", True, 3)
                finally:
                    ctx.release(attacker, "right")
                action = trace.action_before(started)
                report["action"] = action and action["event"]
                ctx.wait_for("the victim dies on every game", lambda: all(ctx.is_dead(ctx.actor_snapshot(g, victim[g])) for g in games), 12)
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
            ctx.console_on(attacker, f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
            if weapon:
                ctx.console_on(attacker, f"player.removeitem {weapon:08X} 1")
            ctx.console_on("", f"{npc:08X}.disable")
            ctx.console_on("", f"{npc:08X}.markfordelete")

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
            read = ctx.player_command("", {"cmd": "combat_targets", "actor": actor})
            place = ctx.actor_snapshot("", actor).get("placement", {}).get("position") or [0, 0, 0]
            at = read.get("target_position") or [0, 0, 0]
            close = next((node for node in read.get("behavior", []) if "CloseMovement" in node), "")
            rows.append({"t": round(seconds - (end - time.monotonic()), 1), "target": f"{read.get('controller_target', 0):X}",
                         "gap": round(math.dist(place[:2], at[:2])),
                         "predicted_off": round(math.dist(at[:2], (read.get("target_predicted") or at)[:2])),
                         "range": round(read.get("close_range", 0) + read.get("margin", 0)),
                         "path_state": read.get("target_path_state"), "path_points": read.get("target_path_points"),
                         "branch": close.rsplit(" > ", 2)[-2:], "state": read.get("combat_state"),
                         "lost": read.get("target_lost"), "detected": read.get("detected"),
                         "candidates": [(f"{c['actor']:X}", c["detection"], c["flags"], round(c.get("light", 0)),
                                         round(c.get("raw_light", 0)), c.get("line_of_sight")) for c in read.get("candidates", [])]})
            if sight is not None:
                seen = ctx.player_command("", {"cmd": "sight", "actor": actor, "target": ctx.resolve(sight, "host")})
                rows[-1]["sight"] = (round(seen.get("angle", 0)), seen.get("los"), seen.get("level"))
            time.sleep(every)
        return rows

    def expect_heard(ctx, npc, target, within=5.0):
        """The host's NPC hears the target by its noise: while the target makes one, CalculateDetection's (37774) sound
        term is over HEARD_SOUND (stealth.md, "A player's noise": 187 at noise 100; a still player without one is
        judged by sight alone)."""
        actor, aim = ctx.resolve(npc, "host"), ctx.resolve(target, "host")
        seen = {}
        def heard():
            seen.update(ctx.player_command("", {"cmd": "sight", "actor": actor, "target": aim}))
            return (seen.get("target_noise") or 0) > 0 and seen.get("sound", 0) > HEARD_SOUND
        try:
            ctx.wait_for(f"[host] {npc} hears {target}'s noise", heard, within)
        except TestFailure:
            raise ctx.failure(f"[host] {npc} does not hear {target}: noise {seen.get('target_noise')}, sound term "
                              f"{seen.get('sound', 0):.1f} (over {HEARD_SOUND} wanted), level {seen.get('level')}")
        return {"sound": round(seen["sound"], 1), "noise": seen.get("target_noise"), "level": seen.get("level")}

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
        combat = lambda: ctx.player_command("", {"cmd": "combat_targets", "actor": npc})
        ctx.console_on("", f"{npc:X}.resurrect")
        ctx.god_mode("client", True)
        ctx.god_mode("", True)
        ctx.console_on("", f"player.moveto {npc:X} 80 0 0")
        ctx.console_on("client", f"player.moveto {npc:X} {guest_offset} 0 0")
        ctx.console_on("", f"{npc:X}.startcombat 14")
        ctx.wait_for("the NPC fights the host", lambda: combat().get("controller_target") == 0x14, 15)
        ctx.console_on("", f"{npc:X}.startcombat {copy:X}")
        ctx.wait_for("both players are the NPC's targets",
                     lambda: {0x14, copy} <= {c["actor"] for c in combat().get("candidates", [])}, 15)
        dying, left = ("", "client") if dies == "host" else ("client", "")
        ctx.god_mode(dying, False)
        ctx.console_on(dying, "player.kill")
        ctx.wait_for(f"the {dies} is down", lambda: ctx.death_state(dying).get("down"), 15)
        guest_at = [round(v) for v in (ctx.actor_snapshot("", copy).get("placement", {}).get("position") or [])]
        rows = ctx.combat_watch(npc, seconds=seconds, every=0.5, sight=copy if dies == "host" else 0x14)
        ctx.god_mode(left, False)
        stall, run, last = 0, 0, None
        for row in rows:
            held = row["state"] == 1 and row["gap"] > row["range"] and row["gap"] == last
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
        """How many times that game's named counter (sync/core/Counters.h) was bumped; 0 before its first use."""
        counters = (ctx.player_command(instance, {"cmd": "counters"}) or {}).get("counters") or {}
        return (counters.get(name) or {}).get("count", 0)

    def closes_in(ctx, npc, back_seconds=6.0, within=300.0, seconds=15.0):
        """The guest's player walks back and the host's `npc` must come to within `within` of the guest's copy while
        fighting that copy: fails with what combat_watch saw (a half-stop drifts at range, or fights someone else)."""
        guest = ctx.client_on_host()
        ctx.act("client", {"name": f"walks back from {npc} {back_seconds:g} s", "ready": ["takes_input"], "buttons": ["back"],
                           "until": [{"for": back_seconds}], "seconds": back_seconds + 2})
        seen = []
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            seen += ctx.combat_watch(npc, seconds=0.1)
            here = ctx.actor_snapshot("", ctx.resolve(npc, "host")).get("placement", {}).get("position")
            there = ctx.actor_snapshot("", guest).get("placement", {}).get("position")
            if seen[-1]["target"] == f"{guest:X}" and here and there and math.dist(here[:2], there[:2]) <= within:
                return seen[-1]
        raise ctx.failure(f"{npc} never came within {within:g} of the guest's copy {guest:X} while fighting it in "
                          f"{seconds:g} s: {seen[:3]} ... {seen[-2:]}")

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
        def ray(start, end):
            return (ctx.player_command(instance, {"cmd": "ray", "from": start, "to": end, "layer": 30}) or {}).get("ray") or {}
        def flat(row, col, z):
            return all(abs(reached.get((row + r, col + c), 1e9) - z) < 4 for r in (-1, 0, 1) for c in (-2, -1, 0, 1))
        def outer_wall(x, y, z):
            wall = ray([x, y, z + 60], [x + east, y, z + 60])
            if not wall.get("hit") or wall["point"][0] - x < 40:
                return None
            under = ray([x + east, y, z + 150], [x + east, y, z - 3000])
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
            rest = ctx.wait_for(f"[{instance or 'host'}] comes to rest", ctx.comes_to_rest(lambda: ctx.my_position(instance), still=1.5), 10)
            if found := outer_wall(*rest):
                found.update({"at": [round(v) for v in rest], "tried": tried})
                log(f"[{instance or 'host'}] stands west of an outer wall: {found}")
                return found
        raise ctx.failure(f"[{instance or 'host'}] no flat floor ({tried} tried) with an outer wall less than {east:g} east")


    def respawns_on_floor(ctx, victim="client", seconds=3.0):
        """The victim dies with no enemy about (player.kill), respawns beside the standing player after ten clear seconds
        and stands on a floor the whole of `seconds`: at each look its feet are on or above the floor a ray down from
        60 units over them finds, never inside it nor under it."""
        survivor = "" if victim else "client"
        log(f"[{victim or 'host'}] dies at {[round(v) for v in ctx.my_position(victim)]}, the standing player at "
            f"{[round(v) for v in ctx.my_position(survivor)]}")
        ctx.console_on(victim, "player.kill")
        ctx.wait_for(f"[{victim or 'host'}] is down", lambda: ctx.death_state(victim).get("down"), 10)
        ctx.wait_for(f"[{victim or 'host'}] respawns after ten clear seconds", lambda: not ctx.death_state(victim).get("down"), 40)
        anchor = ctx.my_position(survivor)
        start = ctx.my_position(victim)
        report = {"start": [round(v) for v in start], "anchor": [round(v) for v in anchor], "gap": round(distance(start, anchor))}
        # The line between them at chest height, started past the standing player's copy's capsule.
        way = [b - a for a, b in zip(anchor[:2], start[:2])]
        length = math.hypot(*way) or 1.0
        origin = [anchor[0] + way[0] / length * 40, anchor[1] + way[1] / length * 40, anchor[2] + 100]
        sight = (ctx.player_command(victim, {"cmd": "ray", "from": origin, "to": [start[0], start[1], start[2] + 100],
                                              "layer": 30}) or {}).get("ray") or {}
        if report["gap"] > 40 and sight.get("hit") and sight.get("ref") != 0x14:
            raise ctx.failure(f"[{victim or 'host'}] respawned behind a wall from the standing player: {report} (ray {sight})")
        if report["gap"] > 300:
            raise ctx.failure(f"[{victim or 'host'}] respawned {report['gap']} units from the standing player: {report}")
        worst, until = None, time.time() + seconds
        while time.time() < until:
            here = ctx.my_position(victim)
            floor = ctx.floor_under(victim, here, above=60.0, below=3000.0)
            if worst is None or here[2] - floor[2] < worst[0]:
                worst = (here[2] - floor[2], [round(v) for v in here], round(floor[2]))
        footing = ctx.local_player(victim).get("character_state")
        report.update({"deepest": round(worst[0]), "at": worst[1], "floor": worst[2], "end_gap": round(here[2] - floor[2]),
                       "state": footing})
        log(f"[{victim or 'host'}] after its respawn: {report}")
        if worst[0] < -20:
            raise ctx.failure(f"[{victim or 'host'}] stood {-worst[0]:.0f} units inside or under the floor after its respawn: {report}")
        if footing != ON_GROUND or here[2] - floor[2] > 20:
            raise ctx.failure(f"[{victim or 'host'}] is not standing on the floor after its respawn: {report}")
        return report


    def is_dead(ctx, snapshot):
        return bool((snapshot.get("state") or {}).get("dead"))


    def effect_spells(ctx, instance):
        return sorted(e["spell"] for e in (ctx.player_snapshot(instance).get("effects") or []))


    def death_spectate_respawn(ctx, victim, travel_down=False, drawn=False):
        """An enemy kills the player; they spectate through combat (their game never reloads) and are revived beside the
        standing party with every ability back. `drawn`: it dies with its sword out, and nothing falls on either game
        (DropHeldItemsOnDeath 37320 is skipped for a player in a session)."""
        survivor = "client" if victim == "" else ""
        for instance in ("", "client"):
            ctx.console_on(instance, "player.restoreav health 10000")
        ctx.give_sword(survivor)
        ctx.give_sword(victim)
        ctx.sheathe(survivor)
        if drawn:
            ctx.draw(victim)
            loose = {game: set(ctx.loose_swords(game)) for game in ("", "client")}
            carried = ctx.item_count(victim, 0x14, IRON_SWORD) or 0
        # The host's enemy picks its own target among those it detects, and the host's player stands beside the stage: it
        # stays unseen (Invisibility) from before the enemy comes until its turn, or the enemy never reaches the guest.
        hidden_host = survivor == ""
        if hidden_host:
            ctx.console_on("", "player.setav invisibility 1")
        npc, _, copy = ctx.spawn_host_npc(WOLF)
        target = 0x14 if victim == "" else ctx.client_on_host()
        observer_target = ctx.client_on_host() if survivor == "client" else 0x14
        old_magicka = (ctx.player_snapshot(victim).get("values") or {}).get("magicka")
        abilities = ctx.effect_spells(victim)
        hands = (ctx.player_snapshot(victim).get("state") or {}).get("hands")
        try:
            ctx.console_on("", "set KillMoveRandom to 0")
            ctx.place_before(victim, npc if victim == "" else copy, MELEE_GAP)
            if not victim:
                # The party's NPCs hit the nearest player: the guest stands off while its host is the target.
                ctx.place_before(survivor, copy, SURVIVOR_GAP)
            if victim:
                ctx.wait_for("the host sees the victim beside the staged enemy", lambda:
                         distance((ctx.actor_snapshot("", target).get("placement") or {}).get("position"), ctx.my_position(victim)) < 4, 10)
            health = (ctx.player_snapshot(victim).get("values") or {}).get("health", 100)
            if health > 5:
                ctx.console_on(victim, f"player.damageav health {health - 5:.6f}")
            ctx.console_on("", f"{npc:X}.startcombat {target:X}")
            def fight():
                wolf = ctx.actor_snapshot("", npc)
                seen = ctx.actor_snapshot(victim, npc if victim == "" else copy)
                seen_at = (seen.get("placement") or {}).get("position")
                gap = distance(seen_at, ctx.my_position(victim)) if seen_at else -1
                return (f"the host's enemy targets {(wolf.get('ai') or {}).get('combat_target', 0):X}, last event "
                        f"{(wolf.get('animation') or {}).get('event')!r}; on the victim's game it stands {gap:.0f} units off, "
                        f"last event {(seen.get('animation') or {}).get('event')!r}; the victim's health "
                        f"{(ctx.player_snapshot(victim).get('values') or {}).get('health')}")
            try:
                ctx.wait_for("the enemy's hit kills the player", lambda: ctx.death_state(victim).get("down"), 15)
            except TestFailure as failure:
                raise ctx.failure(f"{failure} ({fight()})") from None
            # It turns on the standing player before it is frozen: a frozen actor has no AI to take a new target (it
            # kept or dropped one by timing, B5 in docs/v1-open-issues-2026-10-29.md).
            if hidden_host:
                ctx.console_on("", "player.setav invisibility 0")
            ctx.console_on("", f"{npc:X}.startcombat {observer_target:X}")
            ctx.wait_for("the enemy turns on the standing player",
                     lambda: ctx.host_world(npc).get("ai", {}).get("combat_target") == observer_target, 5)
            ctx.freeze("", npc)
            if not ctx.is_dead(ctx.player_snapshot(victim)):
                raise ctx.failure("the downed player is not dead (essential, or bleeding out)")
            ctx.camera_sees_followed(victim, "the death camera")
            def copy_of_victim():
                return ctx.actor_snapshot(survivor, ctx.other_player(ctx.actors_on(survivor)))
            ctx.wait_for("the other game's copy dies with its owner", lambda: ctx.is_dead(copy_of_victim()), 5)
            if drawn:
                for game in ("", "client"):
                    if swords := set(ctx.loose_swords(game)) - loose[game]:
                        raise ctx.failure(f"[{game or 'host'}] the dead player's sword fell: {sorted(f'{ref:X}' for ref in swords)}")
                if (ctx.item_count(victim, 0x14, IRON_SWORD) or 0) != carried:
                    raise ctx.failure("the dead player no longer carries its sword")
            # Its ragdoll is its game's (physics sync's owners): the copy lies as it does. Traced: what moves the copy's
            # bodies after they are put at the owner's rest (bugs.md, "A dead player's copy a little off its owner's body").
            if not travel_down:
                victim_copy = ctx.other_player(ctx.actors_on(survivor))
                trace = RagdollTrace(ctx, "death-spectate", {victim: {0x14: "the dead player"}, survivor: {victim_copy: "its copy"}})
                try:
                    with trace:
                        ctx.ragdoll_lies_as_owner(victim, 0x14, survivor, victim_copy, trace)
                except TestFailure:
                    log(f"the dead player's bodies: {trace.report()}; samples {trace.folder}")
                    raise
            ctx.wait_for("spectator camera has a standing player once the player is dead",
                     lambda: ctx.death_state(victim).get("spectating"), 10)
            ctx.camera_sees_followed(victim, "spectating")
            ctx.spectating_stays_third_person(victim)
            try:
                ctx.wait_for("the host counts combat against the standing player",
                         lambda: ctx.death_state(victim).get("status") == "Party in combat", 5)
            except TestFailure as failure:
                raise ctx.failure(f"{failure} (status {ctx.death_state(victim).get('status')!r}, the wolf's target "
                                  f"{ctx.host_world(npc).get('ai', {}).get('combat_target')})") from None
            started = time.monotonic()
            def still_down_in_combat():
                if not ctx.game_state(victim).get("online") or not ctx.death_state(victim).get("down"):
                    raise ctx.failure("the player respawned, or its game reloaded, while the party was fighting")
                if not ctx.is_dead(ctx.player_snapshot(victim)):
                    raise ctx.failure("the dead player came back alive")
                if not ctx.is_dead(copy_of_victim()):
                    raise ctx.failure("the other game's copy came back alive")
                return time.monotonic() - started >= 6
            ctx.wait_for("the vanilla five-second death reload never fires", still_down_in_combat, 8)
            if travel_down:
                ctx.both_go(INN)
                if not ctx.is_dead(ctx.player_snapshot(victim)) or not ctx.death_state(victim).get("down"):
                    raise ctx.failure("party travel revived the dead follower")
                ctx.camera_sees_followed(victim, "the dead follower after party travel")
                ctx.both_go(HOME_CELL)
                # An unloaded NPC gets a new session and copy on return; its host reference survives.
                ctx.wait_for("the enemy is assigned after travel", lambda:
                             ctx.host_npc_state(npc).get("session_id", -1) >= 0, 10)
                copy = ctx.copy_of("client", ctx.host_npc_state(npc)["session_id"])
            # Drive spectator controls as player input; with a duo the sole standing target stays selected.
            watched = ctx.death_state(victim)["spectating"]
            ctx.tap_key(victim, 0xCD)
            ctx.player_command(victim, {"cmd": "mouse", "button": 0, "down": True})
            ctx.player_command(victim, {"cmd": "mouse", "button": 0, "down": False})
            if ctx.death_state(victim).get("spectating") != watched:
                raise ctx.failure("cycling lost the only standing player")
            # The surviving player ends the fight by actually swinging their weapon.
            ctx.console_on("", f"{npc:X}.forceav health 1")
            ctx.freeze("", npc, False)
            ctx.console_on("", f"{npc:X}.setrestrained 1")
            ctx.place_before(survivor, copy if survivor == "client" else npc, MELEE_GAP)
            # Drawn only now: a standing player with a weapon out draws the enemy off the victim while it is staged.
            ctx.draw(survivor)
            ctx.attack(survivor)
            ctx.wait_for("the standing player's blow kills the enemy", lambda: ctx.host_npc_state(npc).get("dead"), 8)
            ctx.wait_on("client", "the enemy's copy dies too", lambda actors: actors.get(str(copy), {}).get("dead"), 5)
            ctx.wait_for("the party leaves combat",
                     lambda: ctx.death_state(victim).get("status", "").startswith("Respawning in"), 10)
            clear_since = time.monotonic()
            ctx.wait_for("the player respawns beside the standing party", lambda: not ctx.death_state(victim).get("down"), 14)
            if not ctx.host_npc_state(npc).get("dead") or not ctx.actor_snapshot("client", copy).get("state", {}).get("dead"):
                raise ctx.failure(f"after the respawn the enemy is dead on the host: {bool(ctx.host_npc_state(npc).get('dead'))}, "
                                  f"its copy on the client: {bool(ctx.actor_snapshot('client', copy).get('state', {}).get('dead'))}")
            # Standing too: the respawn drops it into place, and the engine refuses Ready Weapon mid-fall.
            ctx.wait_for("the living player stands with its engine state and controls back",
                     lambda: not ctx.is_dead(ctx.player_snapshot(victim))
                     and (ctx.player_snapshot(victim).get("values") or {}).get("health", 0) > 0
                     and (ctx.player_snapshot(victim).get("state") or {}).get("knock") == 0
                     and ctx.local_player(victim).get("character_state") == ON_GROUND
                     and ctx.takes_input(victim), 8)
            if not travel_down and time.monotonic() - clear_since < 9:
                raise ctx.failure("respawn did not wait ten continuous seconds out of combat")
            if distance(ctx.my_position(victim), ctx.my_position(survivor)) > 250:
                raise ctx.failure("the player did not respawn beside the standing party")
            if ctx.death_state(victim).get("spectating"):
                raise ctx.failure("the camera did not return to the respawned player")
            ctx.camera_sees_followed(victim, "after the respawn")
            start = ctx.my_position(victim)
            ctx.press(victim, "forward")
            try:
                ctx.wait_for("the respawned player can walk again", lambda: distance(ctx.my_position(victim)[:2], start[:2]) > 12, 5)
            finally:
                ctx.release(victim, "forward")
            ctx.wait_for("the revived player holds what it held", lambda: (ctx.player_snapshot(victim).get("state") or {}).get("hands") == hands, 3)
            # Its behavior graph runs again (KillImpl stops it: no draw or swing would ever play out).
            ctx.draw(victim)
            ctx.attack(victim)
            ctx.sheathe(victim)
            if ctx.effect_spells(victim) != abilities:
                raise ctx.failure(f"the revived player's effects {ctx.effect_spells(victim)} are not its abilities before {abilities}")
            observer = "client" if victim == "" else ""
            if ctx.is_dead(ctx.actor_snapshot(observer, ctx.other_player(ctx.actors_on(observer)))):
                raise ctx.failure("the other game still shows the revived player dead")
            ctx.wait_for("the copy retains its owner's magicka after respawn",
                     lambda: is_close((ctx.actor_snapshot(observer, ctx.other_player(ctx.actors_on(observer))).get("values") or {}).get("magicka"), old_magicka, 1), 5)
        finally:
            if hidden_host:
                ctx.console_on("", "player.setav invisibility 0")
            ctx.console_on("", f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
            ctx.console_on(victim, "player.restoreav health 10000")
            ctx.remove_host_npc(npc)


    def player_health(ctx, instance):
        return (ctx.player_snapshot(instance).get("values") or {}).get("health")


    def friendly_fire(ctx, attacker, weapon):
        """The attacker's player hits the other player's copy with `weapon` ("sword", "arrow" or "firebolt"): the
        victim's own player loses health once on its game (by the hit the attacker's game asked for, for a weapon), the
        attacker's copy of it shows that value, and the victim's game runs no NPC's reaction to its player."""
        victim = "client" if attacker == "" else ""
        for instance in ("", "client"):
            ctx.console_on(instance, "player.restoreav health 10000")
        copy = ctx.other_player(ctx.actors_on(attacker))
        if copy is None:
            raise ctx.failure(f"[{attacker or 'host'}] no copy of the other player")
        if weapon == "sword":
            ctx.give_sword(attacker)
            ctx.place_before(attacker, copy, MELEE_GAP)
        elif weapon == "arrow":
            arrows = {game: ctx.item_count(game, 0x14, IRON_ARROW) or 0 for game in ("", "client")}
            ctx.give_bow(attacker)
            ctx.place_before(attacker, copy, SPELL_GAP)
        else:
            ctx.give_spell(attacker, FIREBOLT)
            ctx.place_before(attacker, copy, SPELL_GAP)
        ctx.draw(attacker)
        before = ctx.player_health(victim)
        ctx.player_command(attacker, {"cmd": "counters", "reset": True})
        if weapon == "sword":
            ctx.attack(attacker)
        elif weapon == "arrow":
            ctx.shoot(attacker, copy)
        else:
            ctx.cast_spell(attacker, copy, FIREBOLT)
        ctx.wait_for(f"[{victim or 'host'}] the victim's own player takes the {weapon}",
                     lambda: (h := ctx.player_health(victim)) is not None and h < before - 0.5, 3)
        ctx.wait_on(attacker, "the attacker's copy of the victim shows its health",
                lambda actors: is_close(actors.get(str(copy), {}).get("health"), ctx.player_health(victim)), 5)
        settled = time.monotonic()
        after = ctx.player_health(victim)
        ctx.wait_for(f"[{victim or 'host'}] one second with no second hit",
                     lambda: ctx.player_health(victim) < after - 0.5 or time.monotonic() - settled >= 1, 2)
        after = ctx.player_health(victim)
        counters = (ctx.player_command(attacker, {"cmd": "counters"}) or {}).get("counters") or {}
        asked = (counters.get("health asked") or {}).get("sum", 0) / 100
        log(f"[{victim or 'host'}] player health {before:.1f} -> {after:.1f}; the attacker's game asked {asked:.1f}")
        # Once, not twice: the two games reckon one hit a little apart (the duo: 6.1 asked, 5.3 taken).
        if weapon != "firebolt" and not (asked > 0 and 0.5 * asked < before - after < 1.5 * asked):
            raise ctx.failure(f"[{victim or 'host'}] the {weapon} took {before - after:.1f}, not the one hit of {asked:.1f} "
                              "the attacker's game asked for")
        if (ctx.player_snapshot(victim).get("ai") or {}).get("combat_target"):
            raise ctx.failure(f"[{victim or 'host'}] the victim's player went into combat with its teammate")
        ctx.sheathe(attacker)
        if weapon == "arrow":  # an arrow that hits a player lands in its inventory
            for game, count in arrows.items():
                ctx.take_back(game, IRON_ARROW, count)
        ctx.console_on(victim, "player.restoreav health 10000")
        ctx.hold()


    def kill_player(ctx, attacker):
        """The attacker's player kills the other player with a sword blow (kill moves off): a real death on the
        victim's game, its copy dead on the attacker's. Returns the attacker's copy of the victim."""
        victim = "client" if attacker == "" else ""
        copy = ctx.other_player(ctx.actors_on(attacker))
        if copy is None:
            raise ctx.failure(f"[{attacker or 'host'}] no copy of the other player")
        # On open floor in the hall, off the stage (hold_respawn's wolf stands on it): a body fallen against a wall or
        # a table barely drags (duo 2026-12-05: 33 contacts with walls and tables, moved 0 units).
        stage = ctx.stage_spot()
        spot = ctx.open_spot(victim, stage, away=[stage])
        ctx.put_player(victim, spot)
        ctx.wait_for(f"[{attacker or 'host'}] the copy of the victim stands in the hall",
                     lambda: math.dist((ctx.actor_place(attacker, copy) or {}).get("position", [0, 0, 0])[:2], spot[:2]) < 40, 5)
        ctx.console_on(attacker, "set KillMoveRandom to 0")
        try:
            ctx.give_sword(attacker)
            health = ctx.player_health(victim) or 100
            if health > 3:
                ctx.console_on(victim, f"player.damageav health {health - 3:.6f}")
            ctx.wait_on(attacker, "the attacker's copy shows the victim nearly dead",
                        lambda actors: (actors.get(str(copy), {}).get("health") or 100) <= 3.5, 5)
            ctx.place_before(attacker, copy, MELEE_GAP)
            ctx.draw(attacker)
            ctx.attack(attacker)
            ctx.wait_for(f"[{victim or 'host'}] the blow kills the victim", lambda: ctx.is_dead(ctx.player_snapshot(victim)), 5)
            ctx.wait_for(f"[{attacker or 'host'}] the copy of the victim dies with it",
                         lambda: ctx.is_dead(ctx.actor_snapshot(attacker, copy)), 5)
            ctx.sheathe(attacker)
        finally:
            ctx.console_on(attacker, f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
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
            ctx.wait_for("the wolf fights the standing player",
                         lambda: ctx.host_world(npc).get("ai", {}).get("combat_target") == target, 5,
                         explain=lambda: {"ai": ctx.host_world(npc).get("ai"), "target": f"{target:X}"})
            ctx.freeze("", npc)
            return npc
        except BaseException:
            if npc is not None:
                with contextlib.suppress(TestFailure):
                    ctx.console_on("", f"{npc:X}.disable")
                    ctx.console_on("", f"{npc:X}.markfordelete")
                    ctx.console_on("", "player.stopcombat")
            raise
        finally:
            if hidden_host:
                ctx.console_on("", f"player.setav invisibility {invisible}")


    def floor_beneath(ctx, instance, x, y, near_z, span=150.0):
        """The floor's height under (x, y) within `span` of `near_z`, by a ray down that goes on through characters
        (layer 30) and bodies (32); None when there is none."""
        top = near_z + span
        for _ in range(16):  # a lying ragdoll's bones overlap: 6 units past each
            hit = (ctx.player_command(instance, {"cmd": "ray", "from": [x, y, top], "to": [x, y, near_z - span], "layer": 30})
                   or {}).get("ray") or {}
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
            raise ctx.failure(f"[{instance or 'host'}] no floor under {[round(v) for v in around]}")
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
                        hit = (ctx.player_command(instance, {"cmd": "ray", "from": start, "to": end, "layer": 30}) or {}).get("ray") or {}
                        if hit.get("hit") and hit.get("layer") not in (30, 32):
                            clear = min(clear, math.dist(start, hit["point"]))
                    if clear < need:
                        break
                if clear >= need and clear > best_clear:
                    best, best_clear = [x, y, floor], clear
        if best is None:
            raise ctx.failure(f"[{instance or 'host'}] no floor within {radius:.0f} of {[round(v) for v in around]} "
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
                hit = (ctx.player_command(instance, {"cmd": "ray", "from": start, "to": end, "layer": 30}) or {}).get("ray") or {}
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
        copy = ctx.other_player(ctx.actors_on(dragger))
        if not ctx.death_state(victim).get("down"):
            raise ctx.failure(f"[{victim or 'host'}] the victim is not down")
        # Where it lies once its fall settled, so only the drag counts.
        ctx.ragdoll_lies_as_owner(owner=victim, actor=0x14, other=dragger, copy=copy)
        before = ctx.ragdoll_of(victim, 0x14)[0]["position"]
        held_from = ctx.ragdoll_of(dragger, copy)[0]["position"]
        # The dragger walks back into open floor: a body pulled against a wall barely moves (its bones pair with the
        # wall's geometry, harness ragdoll_contacts; duo 2026-12-04).
        # Across the body from its pelvis: looked at along it, the crosshair ray meets the chest or legs before the
        # trunk (duo 2026-12-05: the host on the head side picked spine bone 6). Its long axis by its bones' spread.
        lying = [b["position"] for b in ctx.ragdoll_of(dragger, copy)]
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
            raise ctx.failure(f"[{dragger or 'host'}] no spot beside the body's trunk on its floor (bearings {across:.0f}, "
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
        picked_index = lambda: ((ctx.game(dragger).rpc({"cmd": "ragdoll", "actor": copy}) or {}).get("picked") or {}).get("ragdoll_index")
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
                ctx.wait_for(f"[{dragger or 'host'}] first person", lambda: camera().get("state") == 0, 5)
            # Nudged around each bone, as a player moves the crosshair: an arm across the trunk takes the ray (bone 14).
            ax, ay = math.cos(math.radians(along)), math.sin(math.radians(along))
            nudges = [(0, 0, 0), (0, 0, -8), (0, 0, 8), (8 * ax, 8 * ay, 0), (-8 * ax, -8 * ay, 0)]
            for trunk in spine:
                for dx, dy, dz in nudges:
                    at = ctx.ragdoll_of(dragger, copy)[trunk]["position"]
                    ctx.turn_to(instance=dragger, face=[at[0] + dx, at[1] + dy, at[2] + dz])
                    with contextlib.suppress(TestFailure):
                        ctx.wait_for(f"[{dragger or 'host'}] the crosshair picks a spine bone", lambda: picked_index() in spine, 0.5)
                    picked = picked_index()
                    picks.append(picked)
                    if picked in spine:
                        break
                if picked in spine:
                    break
            if picked in spine:
                break
        else:
            # Neither side shows the spine: its pelvis, from the last side.
            ctx.turn_to(instance=dragger, face=ctx.ragdoll_of(dragger, copy)[0]["position"])
            with contextlib.suppress(TestFailure):
                ctx.wait_for(f"[{dragger or 'host'}] the crosshair picks bone 0", lambda: picked_index() == 0, 1)
            picked = picked_index()
        if picked not in TRUNK_BONES:
            seen = camera()
            looking = seen.get("looking") or {}
            hit = f"{looking.get('ref') or 0:X} at {looking.get('distance', 0):.0f} units" if looking.get("hit") else "nothing"
            raise ctx.failure(f"[{dragger or 'host'}] the crosshair finds no trunk bone of {copy:X} from its sides or ends "
                              f"(picked {sorted(set(picks), key=str)}; camera state {seen.get('state')}, crosshair {seen.get('crosshair') or 0:X}, "
                              f"the view ray meets {hit})")
        ctx.grab(instance=dragger, target=copy)
        stood = ctx.player_snapshot(dragger)["placement"]["position"]
        trace = RagdollTrace(ctx, "drag-dead-player", {dragger: {copy: "the dragger's copy"}, victim: {0x14: "the dead player"}})
        try:
            with trace:
                ctx.carry(instance=dragger, held=copy, buttons=["back"], seconds=back)
        except TestFailure:
            log(f"the dragged bodies: {trace.report()}; samples {trace.folder}")
            raise
        walked = math.dist(stood, ctx.player_snapshot(dragger)["placement"]["position"])
        held = ctx.local_player(dragger).get("grabbed") == copy
        dragged = math.dist(held_from, ctx.ragdoll_of(dragger, copy)[0]["position"])
        log(f"[{dragger or 'host'}] dragged {dragged:.0f} units by bone {picked}")
        # Read while still held: what the bones are paired with (a pin shows as a partner they grind on).
        contacts = ctx.ragdoll_contacts(dragger, copy) if dragged < 5 else {}
        ctx.hold_key(dragger, "e", 0.1)
        ctx.sneak(dragger, False)
        if dragged < 5:
            raise ctx.failure(f"[{dragger or 'host'}] the drag moved its copy only {dragged:.0f} units on its own game "
                              f"(by bone {picked}; the dragger walked {walked:.0f}, still holding it {held}; "
                              f"its bones paired with {contacts})")
        ctx.ragdoll_lies_as_owner(owner=victim, actor=0x14, other=dragger, copy=copy)
        moved = math.dist(before, ctx.ragdoll_of(victim, 0x14)[0]["position"])
        if moved < dragged / 2:
            raise ctx.failure(f"[{victim or 'host'}] the dead player's own body lies {moved:.0f} units from where it fell, "
                              f"the dragger's copy moved {dragged:.0f}: the drag never reached its game")
        if not ctx.death_state(victim).get("down"):
            raise ctx.failure(f"[{victim or 'host'}] the victim respawned during the drag (the party left combat)")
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
            except TestFailure:
                held = False
        frames = trace.frames(instance, body)
        if not frames:
            return {"held": held, "rose": 0.0}
        start = [b["position"][2] for b in frames[0]["bodies"]]
        rose = max(b["position"][2] - start[i] for f in frames for i, b in enumerate(f["bodies"]) if i < len(start))
        return {"held": held, "rose": round(rose, 1)}


    def drag_once(ctx, dragger="", back=1.0, lift=False):
        """`dragger`'s player, standing beside the other player, kills it (its own game's damage) and at once grabs its
        body by the pelvis and walks back for `back` s, traced: how far the dragged copy's pelvis moved and for how long
        the grab held (the respawn 10 s after is left to come)."""
        victim = "client" if dragger == "" else ""
        copy = ctx.other_player(ctx.actors_on(dragger))
        ctx.place_before(dragger, copy, MELEE_GAP)
        ctx.console_on(victim, "player.damageav health 100000")
        # Its death makes a new copy: found again once dead.
        def dead_copy():
            found = ctx.other_player(ctx.actors_on(dragger))
            return found if found and ctx.is_dead(ctx.actor_snapshot(dragger, found)) else None
        copy = ctx.wait_for(f"[{dragger or 'host'}] the copy dies", dead_copy, 5)
        ctx.wait_for(f"[{victim or 'host'}] its own body lies still", lambda: not any(b["awake"] for b in ctx.ragdoll_of(victim, 0x14)), 8)
        ctx.turn_to(instance=dragger, face=ctx.ragdoll_of(dragger, copy)[0]["position"])
        ctx.grab(instance=dragger, target=copy)
        if lift:
            result = ctx.lift_measure(dragger, copy)
            ctx.hold_key(dragger, "e", 0.1)
            return result
        trace = RagdollTrace(ctx, "drag-once", {dragger: {copy: "the dragged copy"}})
        held = back
        with trace:
            try:
                ctx.carry(instance=dragger, held=copy, buttons=["back"], seconds=back)
            except TestFailure as failure:
                found = re.search(r"\(([0-9.]+) s\): holding broke", str(failure))
                held = float(found.group(1)) if found else 0.0
        ctx.hold_key(dragger, "e", 0.1)
        frames = trace.frames(dragger, copy)
        moved = math.dist(frames[0]["bodies"][0]["position"], frames[-1]["bodies"][0]["position"]) if frames else 0.0
        return {"held": held, "pelvis_moved": round(moved, 1)}


    def drag_npc_corpse(ctx, base="00013BA1", back=1.0, dragger="", lift=False, alone=False, strip=False):
        """drag_once's baseline on a host NPC: the host spawns one of `base` beside the host's player and kills it; after
        its fall `dragger`'s player (the host's own corpse, or the guest's copy of it) grabs it by the pelvis and walks
        back for `back` s, traced: how far the pelvis moved and for how long the grab held. `alone`: the same in one game
        with no session (vanilla_start(plugin=true)). `strip`: its armor and weapons taken first."""
        if alone:
            before = set((ctx.game("").read_status() or {}).get("world") or {})
            ctx.console_on("", f"player.placeatme {base} 1")
            npc = int(next(iter(ctx.wait_for("[host] the NPC loads", lambda: {key for key in (ctx.game("").read_status() or {}).get("world") or {}
                                                                              if key not in before}, 10))))
        else:
            npc = ctx.spawn_host_npc(base, restrained=True)[0]
        if strip:
            ctx.console_on("", f"{npc:X}.removeallitems")
        ctx.console_on("", f"{npc:X}.kill")
        ctx.wait_for(f"[host] {npc:X} dies", lambda: ctx.is_dead(ctx.actor_snapshot("", npc)), 5)
        body = npc if dragger == "" else ctx.copy_of(dragger, ctx.host_npc_state(npc)["session_id"])
        ctx.wait_for(f"[{dragger or 'host'}] its body is dead", lambda: ctx.is_dead(ctx.actor_snapshot(dragger, body)), 5)
        ctx.wait_for(f"[{dragger or 'host'}] its body lies still", lambda: not any(b["awake"] for b in ctx.ragdoll_of(dragger, body)), 15)
        ctx.place_before(dragger, body, MELEE_GAP)
        ctx.turn_to(instance=dragger, face=ctx.ragdoll_of(dragger, body)[0]["position"])
        ctx.grab(instance=dragger, target=body)
        if lift:
            result = ctx.lift_measure(dragger, body)
            ctx.hold_key(dragger, "e", 0.1)
            ctx.console_on("", f"{npc:X}.disable")
            return result
        trace = RagdollTrace(ctx, "drag-npc", {dragger: {body: "the dragged corpse"}})
        held = back
        with trace:
            try:
                ctx.carry(instance=dragger, held=body, buttons=["back"], seconds=back)
            except TestFailure as failure:
                found = re.search(r"\(([0-9.]+) s\): holding broke", str(failure))
                held = float(found.group(1)) if found else 0.0
        frames = trace.frames(dragger, body)
        moved = math.dist(frames[0]["bodies"][0]["position"], frames[-1]["bodies"][0]["position"]) if frames else 0.0
        result = {"held": held, "pelvis_moved": round(moved, 1), "mass": ctx.game(dragger).rpc({"cmd": "ragdoll", "actor": body}).get("mass")}
        if moved < 5:  # still held: what its bones meet
            result["contacts"] = ctx.ragdoll_contacts(dragger, body)
        ctx.hold_key(dragger, "e", 0.1)
        ctx.console_on("", f"{npc:X}.disable")
        return result


    def drag_rounds(ctx, dragger="", rounds=3, back=1.0, lift=False):
        """`rounds` of drag_once, each after the victim is up again: what each moved and how long it held."""
        victim = "client" if dragger == "" else ""
        results = []
        for _ in range(rounds):
            ctx.wait_for(f"[{victim or 'host'}] the victim is up", lambda: not ctx.death_state(victim).get("down"), 30)
            results.append(ctx.drag_once(dragger=dragger, back=back, lift=lift))
        return results


    def shout_at_lying_player(ctx, attacker, health=0, respawn=True):
        """The other player is pushed down on its own game, then the attacker's three-word shout hits it lying.
        `health` > 0 leaves it that much health first: Dragonborn.esm's disintegrate effect (its ash pile script,
        TurnUnDisintegrate01FXS) kills it, and its game runs on, its player respawning with its body, opaque
        (docs/re/systems/death-disintegrate.md)."""
        victim = "client" if attacker == "" else ""
        copy = ctx.other_player(ctx.actors_on(attacker))
        if copy is None:
            raise ctx.failure(f"[{attacker or 'host'}] no copy of the victim")
        recovery = ctx.actor_value(attacker, 0x14, 86)  # kShoutRecoveryMult
        words = {(instance, word): ctx.word_state(instance, word)
                 for instance in ("", "client") for word in UNRELENTING_FORCE_WORDS}
        def knock(instance, actor):
            return (ctx.actor_snapshot(instance, actor).get("state") or {}).get("knock", 0)
        # The disintegrate effect also asks for the Black Book reward (DLC2BlackBookReward3 == 1) and for its caster to
        # be the Player (GetIsID, judged for the casting player's copy: conditions.md); the guest follows the host's.
        had_reward = any("= 1" in line for line in ctx.console_on("", "show DLC2BlackBookReward3") or [])
        try:
            if health > 0:
                ctx.console_on("", "set DLC2BlackBookReward3 to 1")
                ctx.wait_for("the guest holds the Black Book reward",
                             lambda: any("= 1" in line for line in ctx.console_on("client", "show DLC2BlackBookReward3") or []), 5)
            for word in UNRELENTING_FORCE_WORDS:
                ctx.console_on(attacker, f"player.teachword {word:X}")
                ctx.console_on(attacker, f"player.unlockword {word:X}")
            ctx.console_on(attacker, f"player.addshout {UNRELENTING_FORCE:X}")
            ctx.console_on(attacker, f"player.equipshout {UNRELENTING_FORCE:X}")
            ctx.console_on(attacker, "player.setav shoutrecoverymult 0")
            ctx.console_on(victim, "player.restoreav health 10000")
            ctx.place_before(attacker, copy, 300, bearing=90)
            ctx.wait_for("the three-word Unrelenting Force shout is equipped",
                     lambda: ctx.local_player(attacker).get("selected_power") == UNRELENTING_FORCE, 5)
            ctx.wait_for(f"[{victim or 'host'}] the victim stands before its push", lambda: not knock(victim, 0x14), 25)
            ctx.console_on(victim, "player.pushactoraway player 5")
            ctx.wait_for(f"[{victim or 'host'}] the victim lies in its ragdoll", lambda: 0 < knock(victim, 0x14) <= 4, 5)
            ctx.wait_for(f"[{attacker or 'host'}] the victim's copy lies", lambda: 0 < knock(attacker, copy) <= 4, 5)
            # Hidden by its own camera in first person: after the respawn it is as it was.
            hidden_before = (ctx.player_snapshot(victim).get("mod") or {}).get("body_hidden")
            if health > 0:
                ctx.console_on(victim, f"player.damageav health {max(0.0, ctx.player_health(victim) - health):g}")
            before = ctx.player_health(victim)
            _, since = ctx.engine_events(attacker)
            frame = ctx.game_frame(attacker)
            ctx.press(attacker, "shout")
            try:
                ctx.wait_for("the shout button is held through a full three-word charge",
                         lambda: ctx.game_frame(attacker) >= frame + 120, 5)
            finally:
                ctx.release(attacker, "shout")
            ctx.wait_for("the native three-word shout is cast",
                     lambda: any(e["kind"] == "spell_cast" and e.get("caster") == 0x14 and
                                 e.get("spell") == UNRELENTING_FORCE_THREE
                                 for e in ctx.engine_events(attacker, since)[0]), 5)
            if health > 0:
                ctx.wait_for(f"[{victim or 'host'}] the disintegrate effect's script plays its shader on the victim",
                             lambda: TURN_UN_DISINTEGRATE in (ctx.player_snapshot(victim).get("visuals") or []), 5)
                ctx.wait_for(f"[{victim or 'host'}] the shout kills the lying victim",
                             lambda: ctx.is_dead(ctx.player_snapshot(victim)), 5)
                # Its ash script's end hides its body on its own game, as the shader leaves its copy unseen.
                ctx.wait_for(f"[{victim or 'host'}] the dead victim's body is hidden, not left lying",
                             lambda: (ctx.player_snapshot(victim).get("mod") or {}).get("body_hidden"), 10)
            else:
                ctx.wait_for(f"[{victim or 'host'}] the shout hits the lying victim",
                             lambda: (h := ctx.player_health(victim)) is not None and h < before - 1, 5)
            frame = ctx.game_frame(victim)
            ctx.wait_for(f"[{victim or 'host'}] the victim's game keeps running",
                         lambda: ctx.game_frame(victim) >= frame + 120, 10)
            if health > 0 and respawn:
                def respawned():
                    snapshot = ctx.player_snapshot(victim)
                    state = snapshot.get("state") or {}
                    return (not ctx.is_dead(snapshot) and (snapshot.get("placement") or {}).get("has_3d")
                            and state.get("alpha", 0) >= 0.99
                            and (snapshot.get("mod") or {}).get("body_hidden") == hidden_before)
                ctx.wait_for(f"[{victim or 'host'}] the victim respawns with its body, opaque, shown as before", respawned, 40,
                             explain=lambda: str(ctx.player_snapshot(victim).get("state")))
        finally:
            if health > 0 and not had_reward:
                ctx.console_on("", "set DLC2BlackBookReward3 to 0")
            ctx.console_on(attacker, f"player.setav shoutrecoverymult {recovery:g}")
            for (instance, word), (known, unlocked) in words.items():
                ctx.player_command(instance, {"cmd": "form_known", "form": word, "known": known, "unlocked": unlocked})


    def body_report(ctx, instance):
        """That game's player's body, as both games show it: where the actor stands, how its skeleton stands over the
        floor (pose), its ragdoll's bodies, its knock state and death; then its copy's on the other game."""
        other = "" if instance else "client"
        def part(snapshot):
            return {"position": (snapshot.get("placement") or {}).get("position"), "pose": snapshot.get("pose"),
                    "ragdoll": snapshot.get("ragdoll"), "knock": (snapshot.get("state") or {}).get("knock"),
                    "dead": ctx.is_dead(snapshot), "alpha": (snapshot.get("state") or {}).get("alpha"),
                    "body_hidden": (snapshot.get("mod") or {}).get("body_hidden"),
                    "visuals": snapshot.get("visuals"), "has_3d": (snapshot.get("placement") or {}).get("has_3d"),
                    "shown": {k: (snapshot.get("mod") or {}).get(k)
                              for k in ("visuals_shown", "fade_state", "pose_visibility", "components")}}
        copy = ctx.other_player(ctx.actors_on(other))
        return {"own": part(ctx.player_snapshot(instance)), "copy": part(ctx.actor_snapshot(other, copy) if copy else {})}


    def alpha_trace(ctx, victim, seconds=30.0):
        """The victim's player's alpha (state.alpha, Papyrus SetAlpha's) on its own game and on its copy in the other,
        with its death, every half second for `seconds`: one line per change."""
        other = "" if victim else "client"
        lines, last, end = [], None, time.time() + seconds
        while time.time() < end:
            own = ctx.player_snapshot(victim)
            copy = ctx.other_player(ctx.actors_on(other))
            mirror = ctx.actor_snapshot(other, copy) if copy else {}
            now = ((own.get("state") or {}).get("alpha"), ctx.is_dead(own), (mirror.get("state") or {}).get("alpha"))
            if now != last:
                lines.append(f"{seconds - (end - time.time()):5.1f}s own alpha {now[0]} dead {now[1]}, copy alpha {now[2]}")
                last = now
            time.sleep(0.5)
        return lines


    def fus_ro_dah_player(ctx, attacker):
        """Use the real three-word shout on the other player; both games see the fall and recovery."""
        recovery = ctx.actor_value(attacker, 0x14, 86)  # kShoutRecoveryMult
        words = {(instance, word): ctx.word_state(instance, word)
                 for instance in ("", "client") for word in UNRELENTING_FORCE_WORDS}
        try:
            victim = "client" if attacker == "" else ""
            copy = ctx.other_player(ctx.actors_on(attacker))
            if copy is None:
                raise ctx.failure(f"[{attacker or 'host'}] no copy of the victim")
            for word in UNRELENTING_FORCE_WORDS:
                ctx.console_on(attacker, f"player.teachword {word:X}")
                ctx.console_on(attacker, f"player.unlockword {word:X}")
            ctx.console_on(attacker, f"player.addshout {UNRELENTING_FORCE:X}")
            ctx.console_on(attacker, f"player.equipshout {UNRELENTING_FORCE:X}")
            ctx.console_on(attacker, "player.setav shoutrecoverymult 0")
            ctx.console_on(attacker, "player.restoreav health 10000")
            ctx.console_on(victim, "player.restoreav health 10000")
            if ctx.player_cell(victim) == 0x32AE7:
                moved = ctx.game_frame(victim)
                stage_xy = [700.0, 2048.0]
                ctx.player_command(victim, {"cmd": "place", "position": [stage_xy[0], stage_xy[1], 6978.0]})
                def victim_staged():
                    if ctx.game_frame(victim) < moved + 3:
                        return False
                    if ctx.local_player(victim).get("character_state") != ON_GROUND:
                        return False
                    if ctx.graph_bools(victim, "bInJumpState")["bInJumpState"]:
                        return False
                    copy_pos = (ctx.actor_snapshot(attacker, copy).get("placement") or {}).get("position")
                    return bool(copy_pos) and distance(copy_pos[:2], stage_xy) < 15
                ctx.wait_for(f"[{victim or 'host'}] stands on QASmoke's clear hall floor", victim_staged, 5)
                ctx.place_before(attacker, copy, 300, bearing=270)  # shout east down the obstacle-free hall
            else:
                ctx.place_before(attacker, copy, 300)
            ctx.wait_for("the three-word Unrelenting Force shout is equipped",
                     lambda: ctx.local_player(attacker).get("selected_power") == UNRELENTING_FORCE, 5)
            start = ctx.my_position(victim)
            _, since = ctx.engine_events(attacker)
            def knock(instance, actor):
                return (ctx.actor_snapshot(instance, actor).get("state") or {}).get("knock", 0)
            frame = ctx.game_frame(attacker)
            ctx.press(attacker, "shout")
            try:
                ctx.wait_for("the shout button is held through a full three-word charge",
                         lambda: ctx.game_frame(attacker) >= frame + 120, 5)
            finally:
                ctx.release(attacker, "shout")
            ctx.wait_for("the native three-word shout is cast, rather than its weaker versions",
                     lambda: any(e["kind"] == "spell_cast" and e.get("caster") == 0x14 and
                                 e.get("spell") == UNRELENTING_FORCE_THREE
                                 for e in ctx.engine_events(attacker, since)[0]), 5)
            ctx.wait_for(f"[{victim or 'host'}] the victim's own player is knocked down",
                     lambda: 0 < knock(victim, 0x14) <= 4, 5)
            ctx.wait_for(f"[{attacker or 'host'}] the victim's copy is knocked down",
                     lambda: 0 < knock(attacker, copy) <= 4, 5)
            ctx.wait_for(f"[{victim or 'host'}] the shout displaces the victim",
                     lambda: distance(ctx.my_position(victim)[:2], start[:2]) > 30, 5)
            ctx.wait_for(f"[{victim or 'host'}] the victim gets up alive",
                     lambda: not knock(victim, 0x14) and not ctx.is_dead(ctx.player_snapshot(victim)), 25)
            ctx.wait_for("the copy gets up with its owner", lambda: not knock(attacker, copy), 5)
            ctx.face(victim, ctx.other_player(ctx.actors_on(victim)))
            before_walk = ctx.my_position(victim)
            ctx.press(victim, "forward")
            try:
                ctx.wait_for("the recovered player can walk again",
                         lambda: distance(ctx.my_position(victim)[:2], before_walk[:2]) > 30, 5)
            finally:
                ctx.release(victim, "forward")
        finally:
            ctx.console_on(attacker, f"player.setav shoutrecoverymult {recovery:g}")
            for (instance, word), (known, unlocked) in words.items():
                ctx.player_command(instance, {"cmd": "form_known", "form": word, "known": known, "unlocked": unlocked})


    def spell_hits_host_npc(ctx, spell, name):
        """Client casts `spell` at the host's NPC. The host's real NPC must take the damage, and the
        client's copy must only ever show the host's value: a copy that drops below its owner applied
        the effect itself (two games simulating one actor)."""
        npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
        ctx.give_spell("client", spell)
        ctx.place_before("client", copy, SPELL_GAP)
        ctx.draw("client")
        before = ctx.host_npc_health(npc)
        worst_gap = 0.0
        def landed():
            nonlocal worst_gap
            owner, mirror = ctx.host_npc_health(npc), ctx.actors_on("client").get(str(copy), {}).get("health")
            if owner is not None and mirror is not None:
                worst_gap = max(worst_gap, owner - mirror)
            return owner is not None and owner < before - 1 and owner
        try:
            ctx.cast_spell("client", copy, spell)
            after = ctx.wait_for(f"[host] the client's {name} lands", landed, 3)
        finally:
            ctx.stop_casting("client")
        log(f"host's NPC health {before:.0f} -> {after:.0f}")
        if worst_gap > 5:
            raise ctx.failure(f"the client's copy dropped {worst_gap:.0f} below the host's real NPC: the client applied the spell itself")
        ctx.copy_health_matches(npc, copy)
        ctx.health_bar_shows("client", copy)
        ctx.hold()


    def kill_credit(ctx, weapon):
        npc, _, copy = ctx.spawn_host_npc(WOLF, restrained=True)
        client_on_host = ctx.other_player(ctx.actors_on(""))
        dead = lambda: ctx.host_world(npc).get("state", {}).get("dead")
        # In front of its head, as a player would face it (its heading: 0 north, clockwise).
        front = math.degrees(ctx.actors_on("client")[str(copy)]["rotation"][2])
        with GodMode(ctx):
            if weapon == "spell":
                ctx.give_spell("client", FIREBOLT)
                ctx.place_before("client", copy, SPELL_GAP, front)
            else:
                ctx.give_sword("client")
                ctx.place_before("client", copy, MELEE_GAP, front)
            ctx.draw("client")
            # A killing blow can start a kill move instead (KillMoveRandom): the kill move then kills it.
            in_kill_move = lambda: ctx.player_command("", {"cmd": "kill_move_check", "attacker": npc, "victim": npc})["in_kill_move"]
            for hit in range(1, 16):
                before = ctx.host_npc_health(npc)
                if weapon == "spell":
                    ctx.cast_spell("client", copy, FIREBOLT)
                    ctx.hit_lands(npc, before, f"hit {hit}", 3)
                else:
                    ctx.attack("client")
                    ctx.wait_for(f"[host] hit {hit} lands or starts a kill move",
                             lambda: (h := ctx.host_npc_health(npc)) is not None and h < before - 0.5 or in_kill_move(), 3)
                if dead() or in_kill_move():
                    break
                if hit == 1 and weapon == "melee":  # the copy shows the host's health, the guest's HUD its bar
                    ctx.copy_health_matches(npc, copy)
                    ctx.health_bar_shows("client", copy)
            ctx.wait_for("[host] the wolf dies", dead, 8)
        killer = ctx.wait_for("[host] killer recorded", lambda: ctx.host_world(npc).get("ai", {}).get("killer"), 5)
        if killer != client_on_host:
            raise ctx.failure(f"host records killer {killer:08X}, expected the client's character {client_on_host:08X}")
        log(f"host's wolf killed by the client's character {killer:08X} after {hit} hits")
        ctx.wait_on("client", "the wolf's copy dies too", lambda actors: actors.get(str(copy), {}).get("dead"), 5)
        # The death plays out: the copy's body comes to rest where its owner's lies.
        rest = ctx.wait_for("[host] the wolf's body comes to rest",
                        ctx.comes_to_rest(lambda: ctx.host_world(npc)["placement"]["position"]), 10)
        ctx.wait_on("client", "the copy's body lies with it",
                lambda actors: distance((actors.get(str(copy)) or {}).get("actual") or [1e9] * 3, rest) <= POSITION_TOLERANCE, 3)
        ctx.hold()


    def active_spells(ctx, instance, actor):
        """The spells of the actor's active effects in that game."""
        _game = ctx.game(instance)
        effects = (((_game.read_status() or {}).get("world") or {}).get(str(actor)) or {}).get("effects") or []
        return {e.get("spell") for e in effects}


    def shown_visuals(ctx, instance, form_id):
        """The shaders and art in that game's list on the actor, the finished ones still fading out too: a one-shot
        hit shader is finished from its start ("visuals" leaves those out)."""
        _game = ctx.game(instance)
        return set(((((_game.read_status() or {}).get("world") or {}).get(str(form_id)) or {}).get("mod") or {}).get("visuals_shown") or [])


    def cell_objects(ctx, instance):
        """The doors and containers in that game's cell, by reference id ({"cmd": "objects"})."""
        _game = ctx.game(instance)
        response = _game.rpc({"cmd": "objects"}) or {}
        return {o["id"]: o for o in response.get("objects", [])}


    def inner_door(ctx):
        """A door in the host's cell that is not a load door (QASmoke has two), closed."""
        doors = [o for o in ctx.cell_objects("").values() if o["door"] and not o["load_door"]]
        if not doors:
            raise ctx.failure("no door in the host's cell that stays in it")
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

