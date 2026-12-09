"""Scenarios combat for the co-op harness."""
from ..common import (
    BLOW_TOLERANCE,
    CAMERA_STATES,
    FLAMES,
    INN,
    IRON_SWORD,
    KILL_MOVE_LAG,
    KILL_MOVE_RANDOM,
    LYDIA,
    MELEE_GAP,
    PAIR_TOLERANCE,
    WEAPON_DRAWN,
    WOLF,
)
from ..errors import TestFailure
from ..comparisons import (
    POSITION_TOLERANCE,
    body_problems,
    body_report,
    distance,
)
from ..objects import (
    AnimTrace,
    GodMode,
    RagdollTrace,
    log,
    math,
    time,
)


def scenario_death_spectate_host(ctx):
    """The host is downed by an enemy with its sword drawn (nothing falls), spectates and respawns beside the guest
    after ten clear seconds, holding it."""
    ctx.death_spectate_respawn("", drawn=True)

def scenario_death_spectate_guest(ctx):
    """The guest is downed by an enemy with its sword drawn (nothing falls), spectates and respawns beside the host
    after ten clear seconds, holding it."""
    ctx.death_spectate_respawn("client", drawn=True)


def scenario_guest_respawns_beside_host_at_wall(ctx):
    """The host stands with a wall less than 100 units east of it (inside the inn): the guest, killed with no enemy
    about, respawns beside the host on its side of the wall, on a floor, not behind the wall and out of the map
    (PlaceInCell 40744 keeps whatever spot it is given; player-travel.md, "Respawn")."""
    ctx.scene(at=f"coc {INN}")  # the inn's own differences (its activators' flags) are known, not new
    ctx.stands_beside_wall("")
    ctx.respawns_on_floor("client")


PAIR_ENTRY_S = 0.25  # s between a pair's two halves entering on the host: the attacker's action and its victim's record

WIPED_HOST = "The party has fallen. Load a save to continue."
WIPED_GUEST = "The party has fallen. Waiting for the host to load a save."

def scenario_death_wipe_host_loads(ctx):
    """Enemy blows down both players; nothing loads by itself, then the dead host loads its checkpoint from the Load
    menu and both games return to it with their saved characters (docs/design/death.md, "Wipe")."""
    _game = ctx.game()
    names = {instance: ctx.player_record(instance)["name"] for instance in ("", "client")}
    for instance in ("", "client"):
        ctx.console_on(instance, "player.restoreav health 10000")
    ctx.console_on("", "set gamehour to 12")
    # From the Journal: a console save's name has no character, so the Load list leaves it out (save-game.md).
    ctx.journal_new_save("")
    ctx.console_on("", "set gamehour to 17")
    npc, _, copy = ctx.spawn_host_npc(WOLF)
    for instance in ("", "client"):
        health = (ctx.player_snapshot(instance).get("values") or {}).get("health", 100)
        if health > 1:
            ctx.console_on(instance, f"player.damageav health {health - 1:.6f}")
        ctx.place_before(instance, npc if instance == "" else copy, MELEE_GAP)
    ctx.console_on("", f"{npc:X}.startcombat player")
    ctx.wait_for("the host is downed by the enemy", lambda: ctx.death_state("").get("down"), 12)
    ctx.console_on("", f"{npc:X}.startcombat {ctx.client_on_host():X}")
    def wiped():
        return (ctx.death_state("").get("status") == WIPED_HOST and ctx.death_state("client").get("status") == WIPED_GUEST)
    ctx.wait_for("both games say the host chooses the save", wiped, 30)
    # Nothing loads by itself while both games' clocks run on (game time, so a stalled game fails too).
    start = {instance: ctx.game_state(instance).get("time", {}).get("hour", 0) for instance in ("", "client")}
    def held_while_time_passes():
        advanced = True
        for instance in ("", "client"):
            state = ctx.game_state(instance)
            hour = state.get("time", {}).get("hour", 0)
            if not state.get("online") or not state.get("death", {}).get("down") or hour < start[instance] - 0.01 \
                    or hour - start[instance] > 1:
                raise ctx.failure(f"[{instance or 'host'}] the wipe changed the game by itself: online "
                                  f"{state.get('online')}, down {state.get('death', {}).get('down')}, hour {hour:.2f} "
                                  f"(was {start[instance]:.2f})")
            advanced &= hour - start[instance] >= 0.05  # 3 game minutes, ~9 s at timescale 20
        return advanced
    ctx.wait_for("both games' clocks run on with nothing loaded", held_while_time_passes, 30)
    # The dead host opens the Journal (MenuOpenHandler 52249 lets it) and loads its checkpoint.
    ctx.load_latest_from_menu("")
    def restored_party():
        return all(ctx.game_state(instance).get("online") and not ctx.death_state(instance).get("down")
                   for instance in ("", "client")) and abs(ctx.game_state("").get("time", {}).get("hour", 24) - 12) < 0.3
    ctx.wait_for("the host's load restores the checkpoint on both games", restored_party, 120)
    ctx.wait_for("the restored party shows both players", ctx.both_see_each_other, 30)
    for instance in ("", "client"):
        if ctx.player_record(instance)["name"] != names[instance]:
            raise ctx.failure(f"[{instance or 'host'}] the load restored another player's character")
    if str(npc) in ctx.local_player("").get("local_actors", {}):
        raise ctx.failure("the wolf created after the checkpoint survived the world rollback")
    rested = [ctx.comes_to_rest(lambda instance=instance: ctx.my_position(instance), still=1)
              for instance in ("", "client")]
    start = {instance: ctx.my_position(instance) for instance in ("", "client")}
    try:
        ctx.wait_for("the restored players finish landing before cleanup", lambda: all([test() for test in rested]), 10)
    except TestFailure as failure:
        moved = {instance or "host": (round(distance(start[instance], ctx.my_position(instance))),
                                      (ctx.player_snapshot(instance).get("animation") or {}).get("event"))
                 for instance in ("", "client")}
        at = {instance or "host": [round(x) for x in ctx.my_position(instance)] for instance in ("", "client")}
        raise ctx.failure(f"{failure} (moved in 10 s, latest action: {moved}; now at {at}, "
                          f"{distance(ctx.my_position(''), ctx.my_position('client')):.0f} units apart)") from None

def scenario_death_host_npc(ctx):
    """The host resurrects an NPC; its existing copy draws and swings on a running graph afterward."""
    npc, _, copy = ctx.spawn_host_npc("00039CF4", restrained=True)
    try:
        ctx.console_on("", f"{npc:X}.additem {IRON_SWORD:X} 1")
        ctx.console_on("", f"{npc:X}.equipitem {IRON_SWORD:X} 1")
        for command, dead in ((f"{npc:X}.kill", True), (f"{npc:X}.resurrect", False)):
            ctx.console_on("", command)
            ctx.wait_for(f"[host] NPC {'dies' if dead else 'is alive again'}",
                     lambda: ctx.host_npc_state(npc).get("dead") == dead, 10)
            ctx.wait_on("client", f"NPC copy {copy:X} {'dies' if dead else 'is alive again'}",
                    lambda actors: actors.get(str(copy), {}).get("dead") == dead)
        ctx.console_on("", f"{npc:X}.setrestrained 1")
        ctx.console_on("", f"{npc:X}.removeallitems")
        ctx.console_on("", f"{npc:X}.additem {IRON_SWORD:X} 1")
        ctx.console_on("", f"{npc:X}.equipitem {IRON_SWORD:X} 1")
        ctx.wait_on("client", "the revived copy holds the sword",
                lambda actors: IRON_SWORD in actors.get(str(copy), {}).get("equipped", []))
        ctx.place_before("", npc, MELEE_GAP)
        with AnimTrace(ctx, "resurrect-npc", {"": {npc: "npc"}, "client": {copy: "npc"}}, video=False) as trace:
            ctx.console_on("", f"{npc:X}.setrestrained 0")
            ctx.console_on("", f"{npc:X}.startcombat player")
            trace.wait("", "npc", "weaponSwing", 15)
            trace.wait("client", "npc", "weaponSwing", 10)
            trace.wait_state("client", "npc", "weapon", WEAPON_DRAWN, 5)
    finally:
        ctx.remove_host_npc(npc)


def scenario_fleeing_is_the_owners(ctx):
    """A cowardly host wolf the guest's player fights flees on the host, by its own AI; neither player nor its copy
    reads fleeing (IsFleeing 37577, not hooked) on either game, before or after the guest's copy kills it."""
    npc, _, _ = ctx.spawn_host_npc(WOLF, restrained=True)
    guest_copy = ctx.other_player(ctx.actors_on(""))
    host_copy = ctx.other_player(ctx.actors_on("client"))
    fleeing = lambda game, actor: (ctx.player_command(game, {"cmd": "combat_targets", "actor": actor}) or {}).get("is_fleeing")

    def players_stand(then=lambda: True):
        for game, actors in (("", (0x14, guest_copy)), ("client", (0x14, host_copy))):
            for actor in actors:
                if fleeing(game, actor):
                    raise ctx.failure(f"[{game or 'host'}] {actor:X} reads fleeing")
        return then()
    try:
        ctx.console_on("", f"{npc:X}.setav confidence 0")
        ctx.console_on("", f"{npc:X}.setrestrained 0")
        ctx.console_on("", f"{npc:X}.startcombat {guest_copy:X}")
        ctx.wait_for("[host] the wolf flees from the guest's player", lambda: players_stand(lambda: fleeing("", npc)), 10)
        ctx.console_on("", f"{npc:X}.kill {guest_copy:X}")
        ctx.wait_for("[host] the wolf is dead", lambda: ctx.host_npc_state(npc).get("dead"), 5)
        settled = time.monotonic()
        ctx.wait_for("two seconds with no player fleeing", lambda: players_stand(lambda: time.monotonic() - settled >= 2), 4)
    finally:
        ctx.remove_host_npc(npc)


def scenario_friendly_fire_host_firebolt(ctx):
    """The host's Firebolt on the guest's player: the guest's game applies it."""
    ctx.friendly_fire("", "firebolt")

def scenario_friendly_fire_lands_once(ctx, attacker):
    """One player's sword, arrow and Firebolt on the other's: each lands once, on the victim's game, by the one hit the
    attacker's game asked for (the copy's replayed swing or arrow on the victim's game applies nothing)."""
    for weapon in ("sword", "arrow", "firebolt"):
        ctx.friendly_fire(attacker, weapon)

def scenario_fus_ro_dah_host_hits_guest(ctx):
    """The host's real three-word shout knocks the guest down on its own game and the host's copy."""
    ctx.fus_ro_dah_player("")

def scenario_fus_ro_dah_guest_hits_host(ctx):
    """The guest's real three-word shout knocks the host down on its own game and the guest's copy."""
    ctx.fus_ro_dah_player("client")

def scenario_friendly_fire_kill(ctx):
    """The host's sword kills the guest: a real death on the guest's game (its copy dies with it), the guest spectates,
    and both chats name the killer."""
    attacker, victim = "", "client"
    names = {instance: ctx.player_record(instance)["name"] for instance in ("", "client")}
    for instance in ("", "client"):
        ctx.console_on(instance, "player.restoreav health 10000")
    copy = ctx.other_player(ctx.actors_on(attacker))
    try:
        ctx.console_on(attacker, "set KillMoveRandom to 0")
        ctx.give_sword(attacker)
        ctx.give_sword(victim)
        health = ctx.player_health(victim) or 100
        if health > 3:
            ctx.console_on(victim, f"player.damageav health {health - 3:.6f}")
        ctx.wait_on(attacker, "the attacker's copy shows the victim nearly dead",
                lambda actors: (actors.get(str(copy), {}).get("health") or 100) <= 3.5, 5)
        ctx.place_before(attacker, copy, MELEE_GAP)
        ctx.draw(attacker)
        ctx.attack(attacker)
        ctx.wait_for("[client] the host's blow kills the guest", lambda: ctx.death_state(victim).get("down"), 5)
        if not ctx.is_dead(ctx.player_snapshot(victim)):
            raise ctx.failure("the downed guest is not dead (essential, or bleeding out)")
        ctx.camera_sees_followed(victim, "the death camera")
        ctx.wait_for("the host's copy of the guest dies with it", lambda: ctx.is_dead(ctx.actor_snapshot(attacker, copy)), 5)
        line = f"{names[victim]} was killed by {names[attacker]}."
        for instance in ("", "client"):
            ctx.wait_for(f"[{instance or 'host'}] the chat names the killer", lambda: line in ctx.system_chat(instance), 5)
        killer = (ctx.player_snapshot(victim).get("ai") or {}).get("killer")
        if killer != ctx.other_player(ctx.actors_on(victim)):
            raise ctx.failure(f"[client] the engine's killer is {killer or 0:08X}, not the host's copy")
        ctx.wait_for("[client] the dead guest spectates the host", lambda: ctx.death_state(victim).get("spectating"), 10)
        ctx.camera_sees_followed(victim, "spectating")
        ctx.spectating_stays_third_person(victim)
        ctx.sheathe(attacker)
        ctx.wait_for("[client] the guest respawns beside the host once the party is clear",
                 lambda: not ctx.death_state(victim).get("down"), 20)
        ctx.wait_for("[client] the respawned guest is alive", lambda: not ctx.is_dead(ctx.player_snapshot(victim))
                 and (ctx.player_health(victim) or 0) > 0, 8)
        ctx.camera_sees_followed(victim, "after the respawn")
    finally:
        ctx.console_on(attacker, f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
        ctx.console_on(victim, "player.restoreav health 10000")

def scenario_kill_move_kills_guest(ctx):
    """The host's kill move kills the guest: one pair on both games, a real death named in both chats, the guest's
    ragdoll on its game and its copy's on the host's move as bodies do (no back and forth, no flickers), and the guest
    stands on its feet after the respawn."""
    attacker, victim = "", "client"
    names = {instance: ctx.player_record(instance)["name"] for instance in ("", "client")}
    for instance in ("", "client"):
        ctx.console_on(instance, "player.restoreav health 10000")
    copy = ctx.other_player(ctx.actors_on(attacker))
    try:
        ctx.console_on(attacker, "set KillMoveRandom to 100")
        ctx.give_sword(attacker)
        health = ctx.player_health(victim) or 100
        if health > 3:
            ctx.console_on(victim, f"player.damageav health {health - 3:.6f}")
        ctx.wait_on(attacker, "the attacker's copy shows the victim nearly dead",
                lambda actors: (actors.get(str(copy), {}).get("health") or 100) <= 3.5, 5)
        ctx.place_before(attacker, copy, MELEE_GAP)
        ctx.draw(attacker)
        # Its graphs too (traces/<time>-kill-move-kills-guest/timeline.txt): the dead owner's against its copy's.
        with AnimTrace(ctx, "kill-move-kills-guest", {victim: {0x14: "guest"}, attacker: {copy: "guest"}}, video=False), \
             RagdollTrace(ctx, "kill-move-kills-guest", {victim: {0x14: "the guest's body"}, attacker: {copy: "the host's copy of the guest"}}) as trace:
            ctx.attack(attacker)
            ctx.wait_for("[host] the kill move pairs the host with the guest's copy",
                     lambda: ctx.graph_bools(attacker, "bIsSynced")["bIsSynced"], 3)
            ctx.wait_for("[client] the guest dies in the kill move", lambda: ctx.death_state(victim).get("down") and ctx.is_dead(ctx.player_snapshot(victim)), 8)
            def at_rest():
                trace.take()
                bodies = ctx.ragdoll_of(victim, 0x14) + ctx.ragdoll_of(attacker, copy)
                return bodies and not any(b["awake"] for b in bodies)
            try:
                ctx.wait_for("both games' bodies of the guest come to rest", at_rest, 15)
            except TestFailure:
                pass  # the trace says what kept moving
            rested = time.monotonic()
            ctx.wait_for("two seconds at rest", lambda: time.monotonic() - rested >= 2, 3)
        log(trace.report())
        line = f"{names[victim]} was killed by {names[attacker]}."
        for instance in ("", "client"):
            ctx.wait_for(f"[{instance or 'host'}] the chat names the killer", lambda: line in ctx.system_chat(instance), 5)
        ctx.sheathe(attacker)
        ctx.wait_for("[client] the guest respawns beside the host", lambda: not ctx.death_state(victim).get("down"), 25)
        settled = time.monotonic()
        ctx.wait_for("three seconds standing", lambda: time.monotonic() - settled >= 3, 4)
        problems = []
        for instance, actor in ((victim, 0x14), (attacker, ctx.other_player(ctx.actors_on(attacker)))):
            snapshot = ctx.actor_snapshot(instance, actor)
            if body_problems(snapshot):
                problems.append(f"[{instance or 'host'}] the respawned guest's body: {body_report(snapshot)}")
        try:
            # Against its owner's: the guest's own body flickers a little as it falls, and wakes again now and then.
            trace.check_as_owner(victim, 0x14, attacker, copy)
        except TestFailure as failure:
            problems.append(str(failure))
        if problems:
            raise ctx.failure(" | ".join(problems))
    finally:
        ctx.console_on(attacker, f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
        ctx.console_on(victim, "player.restoreav health 10000")

def scenario_kill_moves_cross(ctx):
    """The two players swing a killing blow at each other at once, moving, each from its own game. Crossed, each game has
    its own pair. The first swing wins on both games: the later attacker plays the victim's half and dies, the other stands.
    The winner walks away: on the loser's game its copy (which played the loser's cut-short victim half) and its
    skeleton walk with it, not left where that pair was."""
    copies = {game: ctx.other_player(ctx.actors_on(game)) for game in ("", "client")}
    for game in ("", "client"):
        ctx.console_on(game, "set KillMoveRandom to 100")
        ctx.give_sword(game)
    try:
        if not ctx.kill_move_exchange(copies):
            raise ctx.failure("the two swings did not start a pair on each game: nothing crossed")
        winner = next(g for g in copies if not ctx.death_state(g).get("down"))
        loser = next(g for g in copies if g != winner)
        ctx.name_handle("winner", {"host": 0x14 if winner == "" else copies[""], "guest": 0x14 if winner else copies["client"]})
        start = ctx.player_snapshot(winner)["placement"]["position"]
        ctx.hold_key(winner, "s", 2.0)
        ctx.wait_for(f"[{winner or 'host'}] the winner walked away from the pair",
                     lambda: distance(ctx.player_snapshot(winner)["placement"]["position"], start) > 120, 3)
        # Its copy where it is now, then its feet with that copy: a copy left whole at the cut would pass the second alone.
        ctx.wait_for(f"[{loser or 'host'}] the winner's copy walked with it", lambda: distance(
            ctx.actor_snapshot(loser, copies[loser])["placement"]["position"], ctx.player_snapshot(winner)["placement"]["position"]) < 30, 3)
        ctx.expect("winner", "skeleton", game=loser or "host", within=5.0, seconds=1.0)
        ctx.wait_for("the loser respawns", lambda: not any(ctx.death_state(game).get("down") for game in ("", "client")), 30)
    finally:
        for game in ("", "client"):
            ctx.console_on(game, f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
            ctx.console_on(game, "player.restoreav health 10000")


def scenario_kill_move_runs_full_length(ctx):
    """The host's backstab on the moving guest plays out: the guest dies with the clip's end, after the blow, on both games.
    The guest's half coming back to the host used to fire stray KillActor events, and the guest could die 0.4 s in."""
    copy = ctx.other_player(ctx.actors_on(""))
    host_copy = ctx.other_player(ctx.actors_on("client"))
    ctx.console_on("", "set KillMoveRandom to 100")
    ctx.give_sword("")
    try:
        ctx.draw("")
        ctx.place_before("", copy, 140, (math.degrees(ctx.player_snapshot("client")["placement"]["rotation"][2]) + 180) % 360)
        health = ctx.player_health("client") or 100
        ctx.console_on("client", f"player.damageav health {health - 3:.3f}")
        ctx.wait_on("", "the host sees the guest one hit from death", lambda a: (a.get(str(copy), {}).get("health") or 100) <= 10, 5)
        trace = AnimTrace(ctx, "kill-move-runs-full-length", {"": {0x14: "attacker", copy: "victim"}, "client": {0x14: "victim", host_copy: "attacker"}},
                          video=False)
        with trace:
            ctx.press("", "forward")
            ctx.press("client", "strafe_left")
            ctx.face("", copy)
            ctx.press("", "right")
            try:
                start = trace.wait("", "attacker", "pa_KillMove1HMBackStab", 2, kind="action")
            finally:
                for game, button in (("", "right"), ("", "forward"), ("client", "strafe_left")):
                    ctx.release(game, button)
            blow = trace.wait("", "attacker", "HitFrame", 5, after=start["time"])
            death = trace.wait("client", "victim", "KillActor", 6, after=start["time"])
            if death["time"] < blow["time"]:
                raise ctx.failure(f"[client] the guest died {death['time'] - start['time']:.2f} s in, before the blow at "
                                  f"{blow['time'] - start['time']:.2f} s")
            early = [e for e in trace.entries if e["game"] == "" and e["who"] == "victim" and e["kind"] == "graph"
                     and e["event"] == "KillActor" and e["time"] < blow["time"]]
            if early:
                raise ctx.failure(f"[host] the guest's copy took {len(early)} KillActor before the blow")
        ctx.wait_for("[client] the guest respawns", lambda: not ctx.death_state("client").get("down"), 30)
    finally:
        ctx.console_on("", f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
        ctx.console_on("client", "player.restoreav health 10000")


def scenario_spectator_watches_kill_move(ctx):
    """The guest is dead and spectates the host while the host kills a wolf with a kill move: the guest's view stays
    third person behind the host, with nothing between them, through the whole kill move."""
    npc, _, copy = ctx.spawn_host_npc(WOLF, restrained=True)
    third_person = CAMERA_STATES.index("third person")
    try:
        ctx.console_on("", "set KillMoveRandom to 100")
        ctx.give_sword("")
        ctx.draw("")
        ctx.console_on("client", "player.kill")
        ctx.wait_for("[client] the dead guest spectates the host", lambda: ctx.death_state("client").get("spectating"), 15)
        ctx.console_on("", f"{npc:08X}.damageav health {ctx.host_world(npc)['values']['health'] - 3:.0f}")
        front = math.degrees(ctx.host_world(npc)["placement"]["rotation"][2])
        ctx.place_before("", npc, MELEE_GAP, front)
        ctx.attack("")
        ctx.wait_for("[host] the kill move pairs the host with the wolf", lambda: ctx.graph_bools("", "bIsSynced")["bIsSynced"], 3)
        while ctx.graph_bools("", "bIsSynced")["bIsSynced"]:
            view = ctx.camera_sees_followed("client", "spectating a kill move")
            if view["state"] != third_person:
                raise ctx.failure(f"[client] the spectator's view left third person during the kill move: {ctx.camera_report('client', view)}")
        ctx.wait_for("[host] the wolf dies", lambda: ctx.host_world(npc).get("state", {}).get("dead"), 8)
        ctx.sheathe("")
        ctx.wait_for("[client] the guest respawns beside the host", lambda: not ctx.death_state("client").get("down"), 30)
    finally:
        ctx.console_on("", f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
        ctx.console_on("client", "player.restoreav health 10000")
        ctx.remove_host_npc(npc)


def scenario_flames_client_hits_host_npc(ctx):
    """Client's Flames stream hits the host's NPC: only the host applies it."""
    ctx.spell_hits_host_npc(FLAMES, "Flames")


def scenario_host_kill_move(ctx):
    """The host's player kills a wolf with a kill move: on the client the host's character and the wolf's
    copy play it as one pair (the engine pairs them, laid out as on the host), a moment later and at the
    same pace, and the wolf dies with its owner. Leaves an animation trace (timeline, side-by-side frames)."""
    npc, _, copy = ctx.spawn_host_npc(WOLF, restrained=True)
    host_on_client = ctx.other_player(ctx.actors_on("client"))
    trace = AnimTrace(ctx, "host-kill-move", {"": {npc: "wolf", 0x14: "player"},
                                         "client": {copy: "wolf", host_on_client: "player", 0x14: "watcher"}})
    with GodMode(ctx):
        ctx.console_on("", "set KillMoveRandom to 100")
        try:
            ctx.give_sword("")
            ctx.draw("")
            ctx.console_on("", f"{npc:08X}.setrestrained 0")
            ctx.console_on("", f"{npc:08X}.startcombat player")
            ctx.wait_for("[host] the wolf fights the host's player", lambda: ctx.host_world(npc).get("ai", {}).get("combat_target") == 0x14, 8)
            # One hit from death, the host in front of its head; the client a few steps to the side, watching.
            ctx.console_on("", f"{npc:08X}.damageav health {ctx.host_world(npc)['values']['health'] - 3:.0f}")
            front = math.degrees(ctx.host_world(npc)["placement"]["rotation"][2])
            ctx.place_before("", npc, MELEE_GAP, front)
            ctx.place_before("client", copy, 300, front + 90)
            # The wolf fights on: it may have stepped away from the spot the host took.
            def in_reach():
                ctx.face("", npc)
                check = ctx.player_command("", {"cmd": "kill_move_check", "victim": npc})
                return check["should_attack_kill"] and check["attack_target"] == npc
            ctx.wait_for("[host] a blow now is a kill move", in_reach, 3)
            with trace:
                trace.mark("before the swing")
                ctx.press("", "right")
                try:
                    started = trace.wait_state("", "player", "kill_move", True, 3)
                finally:
                    ctx.release("", "right")
                if not (killer := trace.action_before(started)):
                    raise ctx.failure("[host] the player is in a kill move with no action that started it")
                # The client: the host's character's copy takes the paired idle and the engine pairs the wolf's copy
                # with it (each in a kill move, together).
                pair = {who: trace.wait_state("client", who, "kill_move", True, 3) for who in ("player", "wolf")}
                halves = {"player": trace.action_before(pair["player"])}
                if not halves["player"] or halves["player"]["idle"] != killer["idle"] or abs(pair["player"]["f"] - pair["wolf"]["f"]) > 1:
                    raise ctx.failure(f"the client's halves are not one pair: {halves['player']}, {pair}")
                lag = halves["player"]["time"] - killer["time"]
                trace.mark("the kill move starts", started["time"], halves["player"]["time"])
                owner_kill = trace.wait("", "wolf", "KillActor", 5)
                copy_kill = trace.wait("client", "wolf", "KillActor", 5)
                # Mid-animation, settled: the pair laid out on the client as on the host.
                host_layout = trace.layout("", "player", "wolf", owner_kill["time"] - 0.3)
                client_layout = trace.layout("client", "player", "wolf", copy_kill["time"] - 0.3)
                trace.mark("the blow lands", owner_kill["time"], copy_kill["time"])
                died = trace.wait_state("", "wolf", "life", 1, 3)
                copy_died = trace.wait_state("client", "wolf", "life", 1, 3)
                trace.mark("the wolf dies", died["time"], copy_died["time"])
                over = trace.wait_state("", "player", "kill_move", False, 5, after=started["time"])
                copy_over = trace.wait_state("client", "player", "kill_move", False, 5, after=pair["player"]["time"])
                trace.mark("the kill move is over", over["time"], copy_over["time"])
                rest = ctx.wait_for("[host] the wolf's body comes to rest",
                                ctx.comes_to_rest(lambda: ctx.host_world(npc)["placement"]["position"]), 10)
                ctx.wait_on("client", "the copy's body lies with it",
                        lambda actors: distance((actors.get(str(copy)) or {}).get("actual") or [1e9] * 3, rest) <= POSITION_TOLERANCE, 3)
                trace.mark("after")
        finally:
            ctx.console_on("", f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
    log("\n" + trace.timeline())
    host_blow, client_blow = owner_kill["time"] - killer["time"], copy_kill["time"] - halves["player"]["time"]
    stood = copy_died["time"] - copy_kill["time"]
    log(f"the blow {host_blow * 1000:.0f}ms into the host's kill move, {client_blow * 1000:.0f}ms into the client's; "
        f"the wolf's copy dies {stood * 1000:.0f}ms after its blow")
    log(f"client's pair {lag * 1000:.0f}ms after the host's; layout (distance, bearing, heading) "
        f"host {tuple(round(v) for v in host_layout)}, client {tuple(round(v) for v in client_layout)}")
    # A kill cam that slows the host's clock slows the client's too (one clock for everyone).
    slowest = {game: min((e["state"]["time"] for e in trace.entries if e["kind"] == "game" and e["game"] == game), default=1.0)
               for game in ("", "client")}
    log(f"slowest clock: host {slowest['']:.2f}, client {slowest['client']:.2f}")
    if abs(slowest[""] - slowest["client"]) > 0.05:
        raise ctx.failure(f"the host's clock slowed to {slowest['']:.2f}, the client's to {slowest['client']:.2f}")
    if abs(host_blow - client_blow) > BLOW_TOLERANCE or stood > BLOW_TOLERANCE:
        raise ctx.failure(f"the client's kill move ran ahead of the host's: the blow {client_blow * 1000:.0f}ms in against "
                          f"{host_blow * 1000:.0f}ms, its wolf standing {stood * 1000:.0f}ms until its owner died")
    if lag > KILL_MOVE_LAG:
        raise ctx.failure(f"the client's kill move started {lag * 1000:.0f}ms after the host's")
    if any(abs((a - b + 180) % 360 - 180) > PAIR_TOLERANCE for a, b in zip(host_layout, client_layout)):
        raise ctx.failure(f"the client's pair is laid out {client_layout}, the host's {host_layout}")
    if pulled := [e for e in trace.entries if e["who"] == "watcher" and e["kind"] == "state"
                  and (e["state"].get("kill_move") or e["state"].get("bIsSynced"))]:
        raise ctx.failure(f"the client's own player was pulled into the pair: {pulled[0]}")
    ctx.hold()

def scenario_client_kill_move(ctx):
    """The client's player kills the host's wolf with a kill move: on the host the client's character and the real
    wolf play it as one pair, a moment later and at the same pace, and the host records the client's character as
    the killer. The wolf's copy on the client dies with its owner. Leaves an animation trace."""
    npc, _, copy = ctx.spawn_host_npc(WOLF, restrained=True)
    client_on_host = ctx.other_player(ctx.actors_on(""))
    trace = AnimTrace(ctx, "client-kill-move", {"": {npc: "wolf", client_on_host: "player", 0x14: "watcher"},
                                           "client": {copy: "wolf", 0x14: "player"}})
    swords = ctx.item_count("client", 0x14, IRON_SWORD) or 0
    with GodMode(ctx):
        ctx.console_on("client", "set KillMoveRandom to 100")
        try:
            ctx.give_sword("client")
            ctx.draw("client")
            # One hit from death, the client in front of its head; the host a few steps to the side, watching.
            ctx.console_on("", f"{npc:08X}.damageav health {ctx.host_world(npc)['values']['health'] - 3:.0f}")
            ctx.wait_on("client", "the wolf's copy shows it one hit from death",
                    lambda actors: (actors.get(str(copy), {}).get("health") or 100) < 5, 3)
            front = math.degrees(ctx.actors_on("client")[str(copy)]["rotation"][2])
            ctx.place_before("client", copy, MELEE_GAP, front)
            ctx.place_before("", npc, 300, front + 90)
            ctx.wait_for("[client] a blow now is a kill move", lambda: (check := ctx.player_command("client", {"cmd": "kill_move_check", "victim": copy}))
                     ["should_attack_kill"] and check["attack_target"] == copy, 3)
            with trace:
                trace.mark("before the swing")
                ctx.press("client", "right")
                try:
                    started = trace.wait_state("client", "player", "kill_move", True, 3)
                finally:
                    ctx.release("client", "right")
                if not (killer := trace.action_before(started)):
                    raise ctx.failure("[client] the player is in a kill move with no action that started it")
                # The host: the client's character's copy takes the paired idle, the real wolf its half (each in a
                # kill move, together). The copy's action is recorded the frame after it plays.
                pair = {who: trace.wait_state("", who, "kill_move", True, 3) for who in ("player", "wolf")}
                halves = {"player": trace.wait("", "player", killer["event"], 3, kind="action", after=started["time"])}
                # Both are copies on the host (the wolf is the client's for the pair, kill-moves.md "Claimed pairs"): the
                # wolf enters from its new owner's record, the player's copy at its action: two messages, PAIR_ENTRY_S apart.
                if halves["player"]["idle"] != killer["idle"] or abs(pair["player"]["time"] - pair["wolf"]["time"]) > PAIR_ENTRY_S:
                    raise ctx.failure(f"the host's halves are not one pair: {halves['player']}, {pair}")
                lag = halves["player"]["time"] - killer["time"]
                trace.mark("the kill move starts", halves["player"]["time"], started["time"])
                copy_kill = trace.wait("client", "wolf", "KillActor", 5)
                # The wolf dies on the host at the guest's blow (ActorKillRequest), not at its own half's KillActor.
                owner_kill = died = trace.wait_state("", "wolf", "life", 1, 5)
                host_layout = trace.layout("", "player", "wolf", owner_kill["time"] - 0.3)
                client_layout = trace.layout("client", "player", "wolf", copy_kill["time"] - 0.3)
                trace.mark("the blow lands", owner_kill["time"], copy_kill["time"])
                copy_died = trace.wait_state("client", "wolf", "life", 1, 3)
                trace.mark("the wolf dies", died["time"], copy_died["time"])
                rest = ctx.wait_for("[host] the wolf's body comes to rest",
                                ctx.comes_to_rest(lambda: ctx.host_world(npc)["placement"]["position"]), 10)
                ctx.wait_on("client", "the copy's body lies with it",
                        lambda actors: distance((actors.get(str(copy)) or {}).get("actual") or [1e9] * 3, rest) <= POSITION_TOLERANCE, 3)
                trace.mark("after")
        finally:
            ctx.console_on("client", f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
            ctx.take_back("client", IRON_SWORD, swords)
    log("\n" + trace.timeline())
    recorded = ctx.host_world(npc).get("ai", {}).get("killer")
    client_blow, host_blow = copy_kill["time"] - killer["time"], owner_kill["time"] - halves["player"]["time"]
    stood = copy_died["time"] - copy_kill["time"]
    log(f"the blow {client_blow * 1000:.0f}ms into the client's kill move, {host_blow * 1000:.0f}ms into the host's; "
        f"the wolf's copy dies {stood * 1000:.0f}ms after its blow (its owner's death a network delay later)")
    log(f"host's pair {lag * 1000:.0f}ms after the client's; layout (distance, bearing, heading) "
        f"client {tuple(round(v) for v in client_layout)}, host {tuple(round(v) for v in host_layout)}")
    if recorded != client_on_host:
        raise ctx.failure(f"host records killer {recorded or 0:08X}, expected the client's character {client_on_host:08X}")
    if abs(host_blow - client_blow) > BLOW_TOLERANCE:
        raise ctx.failure(f"the host's kill move ran at another pace: the blow {host_blow * 1000:.0f}ms in against "
                          f"the client's {client_blow * 1000:.0f}ms")
    if lag > KILL_MOVE_LAG:
        raise ctx.failure(f"the host's kill move started {lag * 1000:.0f}ms after the client's")
    if stood > KILL_MOVE_LAG + BLOW_TOLERANCE:
        raise ctx.failure(f"the wolf's copy stood {stood * 1000:.0f}ms after its blow")
    if any(abs((a - b + 180) % 360 - 180) > PAIR_TOLERANCE for a, b in zip(host_layout, client_layout)):
        raise ctx.failure(f"the host's pair is laid out {host_layout}, the client's {client_layout}")
    if pulled := [e for e in trace.entries if e["who"] == "watcher" and e["kind"] == "state"
                  and (e["state"].get("kill_move") or e["state"].get("bIsSynced"))]:
        raise ctx.failure(f"the host's own player was pulled into the pair: {pulled[0]}")
    ctx.hold()

def scenario_xp_stays_personal(ctx):
    """The guest's actual melee hit raises its own One-Handed; the host gains no experience from it."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    try:
        ctx.give_sword("client")
        ctx.draw("client")
        ctx.place_before("client", copy, MELEE_GAP)
        before = {g: ctx.skill(g, 6) for g in ("", "client")}
        health = ctx.host_npc_health(npc)
        ctx.attack("client")
        ctx.hit_lands(npc, health, "the guest's swing")
        ctx.wait_for("the guest's One-Handed gains experience", lambda: ctx.skill("client", 6) > before["client"], 5)
        ctx.screen_marker("client", "")
        if ctx.skill("", 6) != before[""]:
            raise ctx.failure(f"the host gained XP from its guest's hit: {before['']} -> {ctx.skill('', 6)}")
    finally:
        ctx.sheathe("client")
        ctx.remove_host_npc(npc)

def scenario_client_spell_kill_credit(ctx):
    """Client kills a host NPC with a spell: the host records the client's character as the killer."""
    ctx.kill_credit("spell")

def scenario_client_melee_kill_credit(ctx):
    """Client kills a host NPC with a sword: its first hit shows on the copy and the client's HUD, and the host
    records the client's character as the killer."""
    ctx.kill_credit("melee")


"""Scenarios combat for the co-op harness."""


def melee_bash(ctx, attacker):
    """A real shield bash on the other player's copy staggers its owner once and drops its health once (one bash's damage)."""
    victim = "" if attacker else "client"
    shield = 0x12EB6
    held = ctx.item_count(attacker, 0x14, shield)
    swords = ctx.item_count(attacker, 0x14, IRON_SWORD) or 0
    try:
        for game in ("", "client"):
            ctx.console_on(game, "player.restoreav health 10000")
        ctx.give_sword(attacker)
        if not held:
            ctx.console_on(attacker, f"player.additem {shield:X} 1")
        ctx.console_on(attacker, f"player.equipitem {shield:X}")
        ctx.draw(attacker)
        copy = ctx.player_copy(attacker)
        ctx.place_before(attacker, copy, MELEE_GAP)
        seen = {"health": ctx.player_health(victim), "drops": [], "staggering": False, "staggers": 0}

        def sample():
            """The victim's own game, read once: each health drop and each stagger that starts."""
            health = ctx.player_health(victim)
            if health < seen["health"] - 0.5:
                seen["drops"].append(round(seen["health"] - health, 1))
            seen["health"] = health
            staggering = ctx.graph_bools(victim, "IsStaggering")["IsStaggering"]
            seen["staggers"] += staggering and not seen["staggering"]
            seen["staggering"] = staggering
            return seen
        ctx.press(attacker, "left")
        ctx.wait_for("the attacker blocks with its shield", lambda:
                    ctx.graph_bools(attacker, "IsBlocking")["IsBlocking"], 5)
        ctx.press(attacker, "right")
        ctx.wait_for("the victim's own game plays the bash stagger", lambda: sample()["staggers"], 5)
        ctx.release(attacker, "right")
        ctx.release(attacker, "left")
        ctx.wait_for("the victim's own game takes the bash damage", lambda: sample()["drops"], 5)
        ctx.wait_for("the stagger finishes on its owner", lambda: not sample()["staggering"], 10)
        settled = ctx.game_frame(victim) + 60
        ctx.wait_for("the victim's game runs 60 frames more", lambda: sample() and ctx.game_frame(victim) > settled, 10)
        if len(seen["drops"]) != 1 or seen["staggers"] != 1:
            raise ctx.failure(f"[{victim or 'host'}] one bash: health dropped {seen['drops']}, "
                              f"{seen['staggers']} stagger(s), not one of each")
    finally:
        ctx.release(attacker, "right")
        ctx.release(attacker, "left")
        ctx.sheathe(attacker)
        ctx.console_on(victim, "player.restoreav health 10000")
        if not held:
            ctx.console_on(attacker, f"player.removeitem {shield:X} 1")
        ctx.take_back(attacker, IRON_SWORD, swords)
