"""Player combat, recovery, and paired animation stories."""
import math
import time

from ..actions import combat as play
from ..actions.magic import frame, reading, status
from ..checks import combat, death
from ..common import FLAMES, INN, IRON_SWORD, LYDIA, MELEE_GAP, PAIR_TOLERANCE, WEAPON_DRAWN, WOLF
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..objects import AnimTrace, GodMode, RagdollTrace
from ..utilities import log

GAMES = ("", "client")
PAIR_ENTRY_S = 0.25
# RecoveryText in death/rules/Spectating.cpp distinguishes the guest waiting from a party wipe.
WIPED_HOST = "The party has fallen. Open the Journal and load a save."
WIPED_GUEST = "The party has fallen. Waiting for the host to load a save."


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


def scenario_death_wipe_host_loads(ctx):
    """Wipe the party. Only the dead host choosing Load should roll back the world."""
    names = player_names(ctx)
    restore_health(ctx)
    ctx.console_on("", "set gamehour to 12")
    ctx.journal_new_save("")
    ctx.console_on("", "set gamehour to 17")
    npc = wipe_party(ctx)
    world = wait_for_load_choice(ctx)
    ctx.load_latest_from_menu("")
    until(ctx, "the host's load restores the checkpoint on both games", lambda: clocks(ctx),
          lambda rows: death.checkpoint(rows, world), 120)
    until(ctx, "the restored party shows both players", lambda: visible_players(ctx), death.both_visible, 30)
    check(ctx, "the load restores each character and removes the wolf",
          dict(names=player_names(ctx), wolf=wolf_present(ctx, npc)), lambda row: death.rollback(row, names))
    finish_landing(ctx)


def player_names(ctx):
    names = {game: ctx.player_record(game).get("name") for game in GAMES}
    if any(not isinstance(name, str) or not name for name in names.values()):
        raise Inconclusive(f"missing player names {names}")
    return names


def restore_health(ctx):
    for game in GAMES:
        ctx.console_on(game, "player.restoreav health 10000")


def wipe_party(ctx):
    npc, _, copy = ctx.spawn_host_npc(WOLF)
    for game in GAMES:
        play.wound_player(ctx, game, 1)
        ctx.place_before(game, copy if game else npc, MELEE_GAP)
    ctx.console_on("", f"{npc:X}.startcombat player")
    play.wait_down(ctx, "", "the host is downed by the enemy", 12)
    ctx.console_on("", f"{npc:X}.startcombat {ctx.client_on_host():X}")
    until(ctx, "both games say the host chooses the save",
          lambda: {g: ctx.death_state(g).get("status") for g in GAMES},
          lambda row: combat.expected(row[""], WIPED_HOST, "host status")
          + combat.expected(row["client"], WIPED_GUEST, "guest status"), 30)
    return npc


def clocks(ctx):
    rows = {}
    for game in GAMES:
        current = status(ctx, game)
        state = current.get("game") or {}
        rows[game] = dict(online=(current.get("line") or {}).get("online"), world=(current.get("session") or {}).get("world"),
                          down=(state.get("death") or {}).get("down"),
                          hour=(state.get("time") or {}).get("hour"))
    return rows


def wait_for_load_choice(ctx):
    first = clocks(ctx)
    world = first[""]["world"]
    if type(world) is not int or not world or world != first["client"]["world"]:
        raise Inconclusive(f"no shared world at wipe: {first}")
    start = {g: play.measured(row["hour"], "wipe hour") for g, row in first.items()}

    def read():
        rows = clocks(ctx)
        if changes := death.wipe_changes(rows, start, world):
            check(ctx, "the wipe changed the game by itself", rows, lambda _: changes)
        return rows

    until(ctx, "both games' clocks run on with nothing loaded", read, lambda rows: death.clocks(rows, start), 30)
    return world


def visible_players(ctx):
    result = {}
    for game in GAMES:
        actors = status(ctx, game).get("actors")
        if not isinstance(actors, dict):
            raise Inconclusive("missing actors while loading")
        result[game] = {form: actor.get("actual") for form, actor in actors.items()
                        if actor.get("other_player") is True and actor.get("has_3d") is True}
    return result


def wolf_present(ctx, npc):
    actors = ctx.local_player("").get("local_actors")
    if not isinstance(actors, dict):
        raise Inconclusive("missing host local actors after load")
    return str(npc) in actors


def finish_landing(ctx):
    start = {game: ctx.my_position(game) for game in GAMES}
    anchors = {}

    def read():
        rows = {}
        for game in GAMES:
            row = status(ctx, game)
            actor = (row.get("world") or {}).get("20") or {}
            at = combat.point((row.get("player") or {}).get("position"))
            now = time.monotonic()
            if game not in anchors or math.dist(at, anchors[game][0]) > 2:
                anchors[game] = at, now
            rows[game] = dict(position=at, moved=math.dist(at, combat.point(start[game])), still=now - anchors[game][1],
                              sit_sleep=(actor.get("state") or {}).get("sit_sleep"),
                              visibility=(actor.get("mod") or {}).get("pose_visibility"))
        return dict(players=rows, gap=math.dist(rows[""]["position"], rows["client"]["position"]))

    until(ctx, "the restored players finish landing before cleanup", read, death.landing, 10)


def scenario_death_host_npc(ctx):
    """The existing copy dies, revives, then draws and swings on a running graph."""
    npc, _, copy = ctx.spawn_host_npc("00039CF4", restrained=True)
    try:
        sword(ctx, npc)
        for command, dead in (("kill", True), ("resurrect", False)):
            ctx.console_on("", f"{npc:X}.{command}")
            until(ctx, f"[host] NPC {command}", lambda: ctx.host_npc_state(npc).get("dead"),
                  lambda actual: combat.expected(actual, dead, "dead"), 10)
            until(ctx, f"[guest] NPC copy {copy:X} {command}", lambda: ctx.actors_on("client").get(str(copy), {}).get("dead"),
                  lambda actual: combat.expected(actual, dead, "copy dead"), 15)
        ctx.console_on("", f"{npc:X}.setrestrained 1")
        ctx.console_on("", f"{npc:X}.removeallitems")
        sword(ctx, npc)
        until(ctx, "the revived copy holds the sword", lambda: ctx.actors_on("client").get(str(copy), {}).get("equipped"),
              lambda worn: [] if IRON_SWORD in combat.ids(worn, "equipment") else [f"sword missing from {worn}"], 15)
        ctx.place_before("", npc, MELEE_GAP)
        with AnimTrace(ctx, "resurrect-npc", {"": {npc: "npc"}, "client": {copy: "npc"}}, video=False) as trace:
            ctx.console_on("", f"{npc:X}.setrestrained 0")
            ctx.console_on("", f"{npc:X}.startcombat player")
            trace.wait("", "npc", "weaponSwing", 15)
            trace.wait("client", "npc", "weaponSwing", 10)
            trace.wait_state("client", "npc", "weapon", WEAPON_DRAWN, 5)
    finally:
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def sword(ctx, npc):
    ctx.console_on("", f"{npc:X}.additem {IRON_SWORD:X} 1")
    ctx.console_on("", f"{npc:X}.equipitem {IRON_SWORD:X} 1")


def scenario_fleeing_is_the_owners(ctx):
    """Only the wolf flees. Watch both players and both copies through its death."""
    npc, _, _ = ctx.spawn_host_npc(WOLF, restrained=True)
    try:
        copies = {g: play.player_copy(ctx, g) for g in GAMES}
        ctx.console_on("", f"{npc:X}.setav confidence 0")
        ctx.console_on("", f"{npc:X}.setrestrained 0")
        ctx.console_on("", f"{npc:X}.startcombat {copies['']:X}")
        until(ctx, "[host] the wolf flees from the guest", lambda: fleeing(ctx, copies, npc),
              lambda row: combat.expected(row["wolf"], True, "wolf fleeing"), 10)
        ctx.console_on("", f"{npc:X}.kill {copies['']:X}")
        until(ctx, "[host] the wolf is dead", lambda: ctx.host_npc_state(npc).get("dead"),
              lambda dead: combat.expected(dead, True, "wolf dead"), 5)
        start = time.monotonic()
        until(ctx, "two seconds with no player fleeing", lambda: dict(fleeing(ctx, copies), elapsed=time.monotonic() - start),
              lambda row: combat.elapsed(row["elapsed"], 2), 4)
    finally:
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def fleeing(ctx, copies, wolf=None):
    players = {}
    for game, copy in copies.items():
        for actor in (0x14, copy):
            label = f"[{game or 'host'}] {actor:X}"
            try:
                players[label] = reading(ctx, game, "combat_targets", actor=actor).get("is_fleeing")
            except Inconclusive:
                players[label] = None
    if problems := combat.fleeing_players(players):
        check(ctx, "a player fled", players, lambda _: problems)
    if wolf:
        players["wolf"] = reading(ctx, "", "combat_targets", actor=wolf).get("is_fleeing")
    return players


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


def killing_blow(ctx, *, both_armed=False):
    copy = play.player_copy(ctx, "")
    ctx.give_sword("")
    if both_armed:
        ctx.give_sword("client")
    play.wound_player(ctx, "client")
    play.copy_near_death(ctx, "", copy, 3.5, 5)
    ctx.place_before("", copy, MELEE_GAP)
    ctx.draw("")
    return copy


def check_chat(ctx, names):
    line = f"{names['client']} was killed by {names['']}."
    for game in GAMES:
        until(ctx, f"[{game or 'host'}] the chat names the killer", lambda: ctx.system_chat(game),
              lambda lines: [] if line in combat.require(lines, "system chat", list) else [f"missing {line!r}"], 5)


def scenario_friendly_fire_kill(ctx):
    """The host kills the guest. Both chats, the engine and the spectator agree."""
    names = player_names(ctx)
    restore_health(ctx)
    try:
        copy = killing_blow(ctx, both_armed=True)
        ctx.attack("")
        play.wait_down(ctx, "client", "the host's blow kills the guest", 5)
        check(ctx, "the downed guest is dead", (ctx.player_snapshot("client").get("state") or {}).get("dead"),
              lambda actual: combat.expected(actual, True, "dead"))
        play.camera(ctx, "client", "the death camera")
        play.actor_dead(ctx, "", copy, "the host's copy of the guest dies with it", 5)
        check_chat(ctx, names)
        guest = status(ctx, "client")
        killer = (((guest.get("world") or {}).get("20") or {}).get("ai") or {}).get("killer")
        host = ctx.other_player(guest.get("actors") or {})
        if not host:
            raise Inconclusive("host copy missing from killer observation")
        check(ctx, "[guest] the engine names the host's copy", killer, lambda value: combat.expected(value, host, "killer"))
        play.spectate(ctx, "client")
        ctx.sheathe("")
        play.wait_down(ctx, "client", "the guest respawns beside the host once clear", 20, False)
        until(ctx, "[guest] the respawned guest is alive", lambda: play.life(ctx.player_snapshot("client")), death.alive, 8)
        play.camera(ctx, "client", "after the respawn")
    finally:
        with cleanup(ctx):
            ctx.console_on("client", "player.restoreav health 10000")


def scenario_kill_move_kills_guest(ctx):
    """The guest falls in the pair, its copy follows the fall, and both stand after revival."""
    names = player_names(ctx)
    restore_health(ctx)
    try:
        copy = killing_blow(ctx)
        trace = guest_fall(ctx, copy)
        check_chat(ctx, names)
        ctx.sheathe("")
        play.wait_down(ctx, "client", "the guest respawns beside the host", 25, False)
        standing = time.monotonic()
        until(ctx, "three seconds standing", lambda: time.monotonic() - standing, lambda t: combat.elapsed(t, 3), 4)
        check_fall(ctx, trace, copy)
    finally:
        with cleanup(ctx):
            ctx.console_on("client", "player.restoreav health 10000")


def guest_fall(ctx, copy):
    label = "kill-move-kills-guest"
    graphs = {"client": {0x14: "guest"}, "": {copy: "guest"}}
    bodies = {"client": {0x14: "the guest's body"}, "": {copy: "the host's copy of the guest"}}
    with AnimTrace(ctx, label, graphs, video=False), RagdollTrace(ctx, label, bodies) as trace:
        ctx.attack("")
        paired(ctx, "the host pairs with the guest's copy")

        def fallen():
            guest = status(ctx, "client")
            actor = (guest.get("world") or {}).get("20") or {}
            return dict(down=((guest.get("game") or {}).get("death") or {}).get("down"),
                        dead=(actor.get("state") or {}).get("dead"))

        until(ctx, "the guest dies in the kill move", fallen,
              lambda row: [p for k, v in row.items() for p in combat.expected(v, True, k)], 8)

        def at_rest():
            trace.take()
            return {g: [body.get("awake") for body in ctx.ragdoll_of(g, actor)]
                    for g, actor in (("client", 0x14), ("", copy))}

        # The trace judges motion, including bodies that wake again during the extra two seconds.
        play.observe_window(ctx, "both games' bodies of the guest come to rest", at_rest, death.asleep, 15)
        rested = time.monotonic()
        until(ctx, "two seconds at rest", lambda: time.monotonic() - rested, lambda t: combat.elapsed(t, 2), 3)
    log(trace.report())
    return trace


def check_fall(ctx, trace, copy):
    gaps = []
    for game, actor in (("client", 0x14), ("", copy)):
        # RagdollTrace.measure needs at least three frames for a motion comparison.
        if len(trace.frames(game, actor)) < 3:
            gaps.append(f"[{game or 'host'}] too few ragdoll samples")
    findings = []
    if not gaps and (problem := trace.beyond_owner("client", 0x14, "", copy)):
        findings.append(f"guest's ragdoll on the host: {problem} (samples: {trace.folder})")
    play.check_bodies(ctx, "guest after revival", {"client": 0x14, "": play.player_copy(ctx, "")}, findings, gaps)


def scenario_kill_moves_cross(ctx):
    """Two moving swings cross. The winner walks away with its copy and skeleton."""
    copies = {game: play.player_copy(ctx, game) for game in GAMES}
    for game in GAMES:
        ctx.give_sword(game)
    try:
        if not ctx.kill_move_exchange(copies):
            raise ctx.failure("the two swings did not start a pair on each game: nothing crossed")
        down = check(ctx, "one winner after the exchange", play.down_states(ctx), death.one_winner)
        winner, loser = sorted(GAMES, key=down.get)
        ctx.name_handle("winner", {"host": 0x14 if winner == "" else copies[""], "guest": 0x14 if winner else copies["client"]})
        start = play.position(ctx.player_snapshot(winner))
        ctx.hold_key(winner, "s", 2.0)
        until(ctx, "the winner walked away from the pair", lambda: play.position(ctx.player_snapshot(winner)),
              lambda now: combat.moved(now, start, 120), 3)
        until(ctx, "the winner's copy walked with it", lambda: play.winner_positions(ctx, winner, loser, copies),
              lambda row: combat.together(row, 30, strict=True), 3)
        ctx.expect("winner", "skeleton", game=loser or "host", within=5.0, seconds=1.0)
        until(ctx, "the loser respawns", lambda: play.down_states(ctx), death.both_up, 30)
    finally:
        for game in GAMES:
            with cleanup(ctx):
                ctx.console_on(game, "player.restoreav health 10000")


def scenario_kill_move_runs_full_length(ctx):
    """Both guest bodies must survive until the moving backstab's HitFrame."""
    copy = play.player_copy(ctx, "")
    host_copy = play.player_copy(ctx, "client")
    ctx.give_sword("")
    try:
        ctx.draw("")
        facing = play.heading(ctx.player_snapshot("client").get("placement") or {})
        ctx.place_before("", copy, 140, (facing + 180) % 360)
        health = play.player_health(ctx, "client")
        ctx.console_on("client", f"player.damageav health {health - 3:.3f}")
        play.copy_near_death(ctx, "", copy, 10, 5)
        actors = {"": {0x14: "attacker", copy: "victim"}, "client": {0x14: "victim", host_copy: "attacker"}}
        with AnimTrace(ctx, "kill-move-runs-full-length", actors, video=False) as trace:
            start = moving_backstab(ctx, trace, copy)
            blow = trace.wait("", "attacker", "HitFrame", 5, after=start["time"])
            died = trace.wait("client", "victim", "KillActor", 6, after=start["time"])
            early = [e["time"] for e in trace.entries if e["game"] == "" and e["who"] == "victim"
                     and e["kind"] == "graph" and e["event"] == "KillActor" and e["time"] < blow["time"]]
            check(ctx, "the backstab runs through the blow",
                  dict(start=start["time"], blow=blow["time"], death=died["time"], early=early), combat.backstab)
        play.wait_down(ctx, "client", "the guest respawns", 30, False)
    finally:
        with cleanup(ctx):
            ctx.console_on("client", "player.restoreav health 10000")


def moving_backstab(ctx, trace, copy):
    held = []
    try:
        ctx.press("", "forward")
        held.append(("", "forward"))
        ctx.press("client", "strafe_left")
        held.append(("client", "strafe_left"))
        ctx.face("", copy)
        ctx.press("", "right")
        held.insert(0, ("", "right"))  # the attack comes up before either movement
        return trace.wait("", "attacker", "pa_KillMove1HMBackStab", 2, kind="action")
    finally:
        for game, button in held:
            with cleanup(ctx):
                ctx.release(game, button)


def paired(ctx, label):
    until(ctx, f"[host] {label}", lambda: play.graph_flag(ctx, "", "bIsSynced"),
          lambda value: combat.expected(value, True, "bIsSynced"), 3)


def scenario_spectator_watches_kill_move(ctx):
    """The guest keeps a clear third-person view of the host throughout a wolf kill move."""
    npc, _, _ = ctx.spawn_host_npc(WOLF, restrained=True)
    try:
        ctx.give_sword("")
        ctx.draw("")
        ctx.console_on("client", "player.kill")
        until(ctx, "[guest] the dead guest spectates the host", lambda: ctx.death_state("client").get("spectating"),
              lambda who: [] if combat.require(who, "spectating", int) else ["no spectator target"], 15)
        weaken_wolf(ctx, npc)
        front = play.heading(ctx.host_world(npc).get("placement") or {})
        ctx.place_before("", npc, MELEE_GAP, front)
        ctx.attack("")
        paired(ctx, "the kill move pairs the host with the wolf")
        while True:
            play.camera(ctx, "client", "spectating a kill move", third=True)
            if not play.graph_flag(ctx, "", "bIsSynced"):
                break
        play.actor_dead(ctx, "", npc, "[host] the wolf dies", 8)
        ctx.sheathe("")
        play.wait_down(ctx, "client", "the guest respawns beside the host", 30, False)
    finally:
        with cleanup(ctx):
            ctx.console_on("client", "player.restoreav health 10000")
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def scenario_flames_client_hits_host_npc(ctx):
    """The guest's Flames hit the host NPC. Only the host applies them."""
    ctx.spell_hits_host_npc(FLAMES, "Flames")


def scenario_host_kill_move(ctx):
    """The host starts a pair. Its guest sees both halves within one frame and the same slow motion."""
    npc, _, copy = ctx.spawn_host_npc(WOLF, restrained=True)
    host = play.player_copy(ctx, "client")
    actors = {"": {npc: "wolf", 0x14: "player"}, "client": {copy: "wolf", host: "player", 0x14: "watcher"}}
    trace = AnimTrace(ctx, "host-kill-move", actors)
    with GodMode(ctx):
        ctx.give_sword("")
        ctx.draw("")
        ctx.console_on("", f"{npc:08X}.setrestrained 0")
        ctx.console_on("", f"{npc:08X}.startcombat player")
        until(ctx, "[host] the wolf fights the host's player", lambda: (ctx.host_world(npc).get("ai") or {}).get("combat_target"),
              lambda target: combat.expected(target, 0x14, "target"), 8, setup=True)
        weaken_wolf(ctx, npc)
        front = play.heading(ctx.host_world(npc).get("placement") or {})
        ctx.place_before("", npc, MELEE_GAP, front)
        ctx.place_before("client", copy, 300, front + 90)
        ctx.face("", npc)
        until(ctx, "[host] a blow now is a kill move", lambda: play.kill_opportunity(ctx, "", npc),
              combat.ready_to_kill, 3, setup=True)
        result = trace_wolf(ctx, trace, "", npc, copy)
    result["slowest"] = {}
    for game in GAMES:
        clocks = [e["state"].get("time") for e in trace.entries if e["kind"] == "game" and e["game"] == game]
        result["slowest"][game or "host"] = min(clocks) if clocks and all(type(t) in (float, int) for t in clocks) else None
    judge_pair(ctx, trace, result)


def scenario_client_kill_move(ctx):
    """The guest starts the pair. The host kills by request and credits the guest."""
    npc, _, copy = ctx.spawn_host_npc(WOLF, restrained=True)
    guest = play.player_copy(ctx, "")
    actors = {"": {npc: "wolf", guest: "player", 0x14: "watcher"}, "client": {copy: "wolf", 0x14: "player"}}
    trace = AnimTrace(ctx, "client-kill-move", actors)
    swords = play.count_item(ctx, "client", IRON_SWORD)
    with GodMode(ctx):
        try:
            ctx.give_sword("client")
            ctx.draw("client")
            weaken_wolf(ctx, npc)
            front = play.heading(play.copy_near_death(ctx, "client", copy, 5, 3, strict=True))
            ctx.place_before("client", copy, MELEE_GAP, front)
            ctx.place_before("", npc, 300, front + 90)
            until(ctx, "[guest] a blow now is a kill move", lambda: play.kill_opportunity(ctx, "client", copy),
                  combat.ready_to_kill, 3, setup=True)
            result = trace_wolf(ctx, trace, "client", npc, copy)
        finally:
            with cleanup(ctx):
                ctx.take_back("client", IRON_SWORD, swords)
    result.update(killer=(ctx.host_world(npc).get("ai") or {}).get("killer"), expected_killer=guest)
    judge_pair(ctx, trace, result)


def weaken_wolf(ctx, npc):
    health = play.measured((ctx.host_world(npc).get("values") or {}).get("health"), "wolf health")
    ctx.console_on("", f"{npc:08X}.damageav health {health - 3:.0f}")


def start_pair(ctx, trace, attacker):
    other = "" if attacker else "client"
    trace.mark("before the swing")
    ctx.press(attacker, "right")
    try:
        started = trace.wait_state(attacker, "player", "kill_move", True, 3)
    finally:
        with cleanup(ctx):
            ctx.release(attacker, "right")
    killer = trace.action_before(started)
    if not killer:
        raise ctx.failure(f"[{attacker or 'host'}] the player entered a kill move without an action")
    pair = {who: trace.wait_state(other, who, "kill_move", True, 3) for who in ("player", "wolf")}
    # The host records the guest's action one frame after it plays. Its two halves arrive separately.
    replay = (trace.wait("", "player", killer["event"], 3, kind="action", after=started["time"])
              if attacker else trace.action_before(pair["player"]))
    key = "time" if attacker else "f"
    entry = dict(player=pair["player"].get(key), wolf=pair["wolf"].get(key),
                 idle=replay and replay.get("idle"), expected_idle=killer.get("idle"))
    check(ctx, f"[{other or 'host'}] both halves enter one pair", entry,
          lambda row: combat.paired(row, by_frames=not attacker, entry_seconds=PAIR_ENTRY_S))
    marks = {attacker: started["time"], other: replay["time"]}
    trace.mark("the kill move starts", marks[""], marks["client"])
    return {attacker: killer["time"], other: replay["time"]}, {attacker: started["time"], other: pair["player"]["time"]}


def trace_wolf(ctx, trace, attacker, npc, copy):
    with trace:
        starts, entered = start_pair(ctx, trace, attacker)
        if attacker:
            guest = trace.wait("client", "wolf", "KillActor", 5)
            host = trace.wait_state("", "wolf", "life", 1, 5)
        else:
            host = trace.wait("", "wolf", "KillActor", 5)
            guest = trace.wait("client", "wolf", "KillActor", 5)
        result = {"attacker": "guest" if attacker else "host"}
        for game, who, blow in (("", "host", host), ("client", "guest", guest)):
            try:
                layout = trace.layout(game, "player", "wolf", blow["time"] - 0.3)
            except (ValueError, KeyError, IndexError, TypeError) as error:
                raise Inconclusive(f"[{who}] no complete pair layout: {error}") from error
            result[who] = dict(start=starts[game], blow=blow["time"], layout=layout)
        trace.mark("the blow lands", host["time"], guest["time"])
        died = host if attacker else trace.wait_state("", "wolf", "life", 1, 3)
        copy_died = trace.wait_state("client", "wolf", "life", 1, 3)
        trace.mark("the wolf dies", died["time"], copy_died["time"])
        result["host"]["died"] = died["time"]
        result["guest"]["died"] = copy_died["time"]
        if not attacker:
            over = {g: trace.wait_state(g, "player", "kill_move", False, 5, after=entered[g]) for g in GAMES}
            trace.mark("the kill move is over", over[""]["time"], over["client"]["time"])
        play.body_at_rest(ctx, npc, copy)
        trace.mark("after")
    return result


def judge_pair(ctx, trace, result):
    log("\n" + trace.timeline())
    watcher = [e for e in trace.entries if e["who"] == "watcher" and e["kind"] == "state"]
    result["watcher_samples"] = sum(type(e["state"].get("kill_move")) is bool for e in watcher)
    result["pulled"] = next((dict(time=e["time"], state=e["state"]) for e in watcher
                             if e["state"].get("kill_move") or e["state"].get("bIsSynced")), None)
    check(ctx, "the wolf's pair keeps its pace, layout and participants", result,
          lambda row: combat.wolf_pair(row, PAIR_TOLERANCE))
    ctx.hold()


def scenario_xp_stays_personal(ctx):
    """A guest's hit raises its own One-Handed skill. The host gains nothing."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    try:
        ctx.give_sword("client")
        ctx.draw("client")
        ctx.place_before("client", copy, MELEE_GAP)
        before = {game: ctx.skill(game, 6) for game in GAMES}
        health = play.npc_health(ctx, npc)
        ctx.attack("client")
        ctx.hit_lands(npc, health, "the guest's swing", 2)
        until(ctx, "the guest's One-Handed gains experience",
              lambda: dict(before=before["client"], after=ctx.skill("client", 6)),
              lambda row: combat.experience(row, True), 5)
        ctx.screen_marker("client", "")
        check(ctx, "the host gains no XP", dict(before=before[""], after=ctx.skill("", 6)),
              lambda row: combat.experience(row, False))
    finally:
        with cleanup(ctx):
            ctx.sheathe("client")
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def scenario_client_spell_kill_credit(ctx):
    """The host credits the guest's spell kill."""
    ctx.kill_credit("spell")


def scenario_client_melee_kill_credit(ctx):
    """The host credits the guest's sword kill after copy and HUD feedback."""
    ctx.kill_credit("melee")


def melee_bash(ctx, attacker):
    """A shield bash staggers and damages its victim exactly once."""
    victim = "" if attacker else "client"
    shield = 0x12EB6
    held = play.count_item(ctx, attacker, shield)
    swords = play.count_item(ctx, attacker, IRON_SWORD)
    try:
        restore_health(ctx)
        ctx.give_sword(attacker)
        if not held:
            ctx.console_on(attacker, f"player.additem {shield:X} 1")
        ctx.console_on(attacker, f"player.equipitem {shield:X}")
        ctx.draw(attacker)
        copy = ctx.player_copy(attacker)
        if not copy:
            raise Inconclusive("no victim copy for bash")
        ctx.place_before(attacker, copy, MELEE_GAP)
        bash(ctx, attacker, victim)
    finally:
        for button in ("right", "left"):
            with cleanup(ctx):
                ctx.release(attacker, button)
        with cleanup(ctx):
            ctx.sheathe(attacker)
        with cleanup(ctx):
            ctx.console_on(victim, "player.restoreav health 10000")
        if not held:
            with cleanup(ctx):
                ctx.console_on(attacker, f"player.removeitem {shield:X} 1")
        with cleanup(ctx):
            ctx.take_back(attacker, IRON_SWORD, swords)


def bash(ctx, attacker, victim):
    seen = dict(health=play.player_health(ctx, victim), drops=[], staggering=False, staggers=0)

    def observe():
        nonlocal seen
        row = status(ctx, victim)
        actor = (row.get("world") or {}).get("20") or {}
        health = (actor.get("values") or {}).get("health")
        seen = combat.bash_step(seen, health, play.graph_flag(ctx, victim, "IsStaggering"))
        if combat.bash_counts(seen):
            check(ctx, "a single bash", seen, combat.bash_counts)
        return dict(seen, frame=(row.get("frames") or {}).get("frames"))

    ctx.press(attacker, "left")
    until(ctx, "the attacker blocks with its shield", lambda: play.graph_flag(ctx, attacker, "IsBlocking"),
          lambda value: combat.expected(value, True, "blocking"), 5)
    ctx.press(attacker, "right")
    until(ctx, "the victim's game plays the bash stagger", observe,
          lambda row: combat.expected(row["staggers"], 1, "staggers"), 5)
    ctx.release(attacker, "right")
    ctx.release(attacker, "left")
    until(ctx, "the victim's game takes the bash damage", observe,
          lambda row: combat.expected(len(row["drops"]), 1, "health drops"), 5)
    until(ctx, "the stagger finishes on its owner", observe,
          lambda row: combat.expected(row["staggering"], False, "staggering"), 10)
    start = frame(ctx, victim)
    final = until(ctx, "the victim's game runs 60 frames more", observe,
                  lambda row: combat.frames(row["frame"], start, 61), 10)
    check(ctx, "one bash", final, lambda row: combat.bash_counts(row, complete=True))
