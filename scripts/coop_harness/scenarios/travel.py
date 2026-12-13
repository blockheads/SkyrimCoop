"""Scenarios travel for the co-op harness."""
import math
import time
from contextlib import ExitStack

from ..comparisons import distance, is_close
from ..common import (
    ESCAPE_KEY,
    HOME_CELL,
    INN,
    INN_DOOR_INSIDE,
    INN_DOOR_OUTSIDE,
    LYDIA,
    OUTDOOR_CELL,
    RIVER_BANK,
    RIVER_CELL,
    RIVER_SPOT,
)
from ..utilities import log


def scenario_teleport_keeps_copies(ctx):
    """The client teleports within the cell (moveto): its game keeps the copies it shows (the host's
    character and NPC stay the same actors). A respawned copy loses its state and id."""
    _, session_id, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    host_copy = ctx.other_player(ctx.actors_on("client"))
    log_file = ctx.plugin_log("client")
    start = log_file.stat().st_size
    ctx.console_on("client", f"player.moveto {copy:08X}")
    ctx.wait_for("[client] the teleport arrives (cell arrival)",
             lambda: "Arrived in cell" in log_file.read_bytes()[start:].decode(errors="replace"), 10)
    end = time.monotonic() + 1.5
    while time.monotonic() < end:
        actors = ctx.actors_on("client")
        if ctx.other_player(actors) != host_copy:
            raise ctx.failure(f"the host's character was respawned: copy {host_copy:08X} is now {ctx.other_player(actors)}")
        now = next((int(a) for a, s in actors.items() if s.get("session_id") == session_id), None)
        if now != copy:
            raise ctx.failure(f"the host's NPC was respawned: copy {copy:08X} is now {now}")
        time.sleep(0.1)

def scenario_copy_leaves_water_with_owner(ctx):
    """The host swims in the river and then stands on its bank (put there, as a script's MoveTo would): its copy
    on the client swims while it does and stops swimming with it, though a copy's own controller never gets the
    support that ends a swim (Character::sub_37946, docs/progress.md)."""
    _game = ctx.game()
    # The river's wildlife stays out of it (tcai, from before the arrival until the party is home: dive_roundtrip).
    ctx.console_on("", "tcai")
    try:
        ctx.both_go("river", RIVER_CELL)
        for name, spot in (("", RIVER_SPOT), ("client", RIVER_BANK)):
            for axis, value in zip("xyz", spot):
                ctx.console_on(name, f"player.setpos {axis} {value}")
        ctx.wait_for("[host] swims", lambda: ctx.water("").get("swimming"), 10, _game=_game)
        ctx.show("client", ctx.other_player)
        _game = ctx.game('client')
        copy = ctx.other_player((_game.read_status() or {}).get("actors", {}))
        ctx.wait_for("[client] the host's character swims", lambda: ctx.water("client", copy).get("swimming"), 10, _game=_game)
        for axis, value in zip("xyz", (RIVER_BANK[0] + 150, RIVER_BANK[1], RIVER_BANK[2])):
            ctx.console_on("", f"player.setpos {axis} {value}")
        ctx.wait_for("[host] stands on the bank, not swimming", lambda: not ctx.water("").get("swimming"), 10, _game=_game)
        ctx.wait_for("[client] the host's character stops swimming with it", lambda: not ctx.water("client", copy).get("swimming"), 10, _game=_game)
        ctx.hold()
    finally:
        try:
            ctx.both_go(HOME_CELL)
        finally:
            ctx.console_on("", "tcai")
            # A fight the wildlife started keeps the host's player as its group's target past the trip home, its AI
            # frozen: every fight against it ends (ProcessLists::StopCombatAndAlarmOnActor 41340).
            ctx.console_on("", "player.stopcombatalarmonactor")


def scenario_dive_client_player(ctx):
    """Client dives, stays under, surfaces; the host's copy of the client follows without its own decisions."""
    ctx.dive_roundtrip("client", "", "client's character")


def scenario_party_stacks_on_arrival(ctx, *, _game=None):
    """The party arrives on one spot (a coc puts the host on the cell's marker, the tether the client where the
    host arrived): both stand on it, passing through each other on both games, and both games
    show the same view, though each player looked its own way before. The client walks off it (nothing
    else happens) and then into the host, which stops it: its collision is back. And again after travelling home."""
    _game = ctx.game(_game)
    home = False
    try:
        for cell in (INN, HOME_CELL):
            ctx.look_apart()
            ctx.both_go(cell)
            home = cell == HOME_CELL
            ctx.stacked(f"in {cell}, the players stand on one spot")
            ctx.same_view(f"In {cell}, both games show the same view")
            # Ahead, the way the arrival faces (into the room).
            at, heading = ctx.my_position("client"), ctx.local_player("client")["rotation"][2]
            ctx.walk_off("client", (at[0] + 400 * math.sin(heading), at[1] + 400 * math.cos(heading)), "walks off the stack", _game=_game)
            ctx.bumps_into_other("client")
            ctx.hold()
    finally:
        if not home:
            ctx.both_go(HOME_CELL)

def scenario_party_uses_door(ctx):
    """The host walks out of the inn through its door and the client follows (the party tether); then the
    client leads back in and the host follows. Each time both games end up showing the other player and the
    same view (the follower faces the way the leader arrived), and outside the client shows the host's NPCs."""
    try:
        ctx.both_go(INN)
        client_before = ctx.player_cell("client")
        ctx.look_apart()
        ctx.travel("", lambda: ctx.activate_on("", INN_DOOR_INSIDE), ctx.player_cell(""))
        ctx.follows("client", client_before)
        ctx.players_together("outside the inn")
        ctx.wait_for("[client] the arrival's fade is over", lambda: ctx.takes_input("client"), 15)
        ctx.same_view("Outside the inn, both games show the same view")
        ctx.wait_on("client", "shows the host's NPCs outside", lambda actors: ctx.remote_npcs(actors), 30)
        host_before = ctx.player_cell("")
        ctx.look_apart()
        ctx.travel("client", lambda: ctx.activate_on("client", INN_DOOR_OUTSIDE), ctx.player_cell("client"))
        ctx.follows("", host_before)
        ctx.players_together("back in the inn")
        ctx.wait_for("[host] the arrival's fade is over", lambda: ctx.takes_input(""), 15)
        ctx.same_view("Back in the inn, both games show the same view")
        ctx.hold()
    finally:
        ctx.both_go(HOME_CELL)

def scenario_party_quick_travel(ctx):
    """The client walks out of the inn and straight back in while the host's game stalls (a hitch, a slow
    load), so the host gets both travels at once: it ends up where the party went last (the inn), and the
    party settles there instead of bouncing between the two (a follower's stop on the way must not lead).
    Loads here take ~0.2 s, too short for the race without the stall."""
    try:
        ctx.both_go(INN)
        inn = ctx.player_cell("")
        with ctx.game_stalled(""):
            ctx.activate_on("client", INN_DOOR_INSIDE)
            ctx.wait_for("[client] out of the inn", lambda: ctx.player_cell("client") not in (None, inn), 30)
            ctx.wait_for("[client] the arrival's fade is over", lambda: ctx.takes_input("client"), 15)
            ctx.activate_on("client", INN_DOOR_OUTSIDE)
            ctx.wait_for("[client] back in the inn", lambda: ctx.player_cell("client") == inn, 30)
        ctx.players_together("back in the inn")
        ctx.wait_for("[host] the arrival's fade is over", lambda: ctx.takes_input(""), 15)
        # Settled: for 5 s nobody travels again.
        end = time.monotonic() + 5
        while time.monotonic() < end:
            cells = {name or "host": ctx.player_cell(name) for name in ("", "client")}
            if set(cells.values()) != {inn}:
                raise ctx.failure(f"the party moved on after settling in the inn ({inn}): {cells}")
            time.sleep(0.2)
        ctx.hold()
    finally:
        ctx.both_go(HOME_CELL)


# hand-written: compare 41337 with a native ActiveEffect through a shared rest and both map leaders.
_PLAYERS = ("host", "guest")
_BLESSING = 0xFB99A  # Same timed blessing as guest_keeps_own_state_on_reload.
_DISPELLED = 0x40000  # ActiveEffect::kDispelled


def _hours(clock):
    return 24 * clock["raw_days"] + clock["hour"]


def _blessing(effects):
    active = (e for e in effects if e["spell"] == _BLESSING and not (e["flags"] & _DISPELLED)
              and 0 <= e["elapsed"] < e["duration"])
    return max(active, key=lambda e: (e["duration"], e["effect"]), default=None)


def _timer(ctx, who):
    # A fresh status RPC pairs the raw effect with its clock in one frame, even during a pause.
    status = ctx.player_command(who, {"cmd": "status"})
    game = status["game"]
    effects = status.get("world", {}).get("20", {}).get("effects")
    seconds, clock = game.get("process_seconds"), game.get("time", {})
    scale = clock.get("scale")
    if (effects is None or seconds is None or not math.isfinite(seconds) or seconds < 0
            or scale is None or not math.isfinite(scale) or scale <= 0):
        raise ctx.failure(f"[{who}] need player effects and a live process_seconds clock, got {seconds}, {clock}")
    effect = _blessing(effects)
    if not effect:
        return None
    return dict(process=seconds, effect=effect["effect"], duration=effect["duration"],
                elapsed=effect["elapsed"], scale=scale, hour=_hours(clock),
                paused=game.get("pauses"), remaining=game.get("sleep_seconds"))


def _timers(ctx):
    samples = {who: _timer(ctx, who) for who in _PLAYERS}
    for who, timer in samples.items():
        if not timer:
            raise ctx.failure(f"[{who}] timed blessing {_BLESSING:X} missing or expired")
    return samples


def _timer_deltas(before, after, wall, *, wait_hours=0, leader=None):
    """40485 puts wait time in 41337. Only 40445's leader gets a separate update outside that clock."""
    scale = before["host"]["scale"]
    process = {who: after[who]["process"] - before[who]["process"] for who in _PLAYERS}
    effects = {who: after[who]["elapsed"] - before[who]["elapsed"] for who in _PLAYERS}
    calendar = (after["host"]["hour"] - before["host"]["hour"]) * 3600 / scale
    # The host calendar also includes ordinary play while leaving and arriving. Subtract that once.
    trip = calendar - process["host"] if leader else 0
    estimate = process["host"] + (trip if leader == "guest" else 0)
    summary = (f"wall {wall:.2f}s, scale {scale:g}, calendar/scale {calendar:.2f}s, trip {trip:.2f}s, "
               f"host clock/effect {process['host']:.2f}/{effects['host']:.2f}s, "
               f"guest clock/effect {process['guest']:.2f}/{effects['guest']:.2f}s, "
               f"host estimate for guest {estimate:.2f}s (error {estimate - effects['guest']:+.2f}s)")
    if leader and trip * scale < 1800:
        raise ValueError(f"less than half an hour skipped on the trip, {summary}")
    if wait_hours and not math.isclose(calendar, process["host"], abs_tol=1):
        raise ValueError(f"wait advanced the calendar and host clock differently, {summary}")
    waited = wait_hours * 3600 / scale
    for who in _PLAYERS:
        start, end = before[who], after[who]
        if start["scale"] != scale or any(start[k] != end[k] for k in ("scale", "effect", "duration")):
            raise ValueError(f"[{who}] scale or blessing changed, {start} -> {end}")
        # Wall time only bounds ordinary play. A load may stop one game's clock longer than the other's.
        # Allow float rounding in the wait steps and a frame already in progress at the sample.
        if not max(0, waited - 0.05) <= process[who] <= waited + wall + 1:
            raise ValueError(f"[{who}] unexpected process clock advance, {summary}")
        if not wait_hours and not leader and min(process[who], effects[who]) < 0.5:
            raise ValueError(f"[{who}] no sustained ordinary play, {summary}")
        expected = process[who] + (trip if who == leader else 0)
        # Each player can still be between actor updates at the two endpoints.
        if effects[who] < 0 or not math.isclose(effects[who], expected, abs_tol=0.5):
            raise ValueError(f"[{who}] expected {expected:.2f}s on the blessing, {summary}")
    return summary


def _check_timers(ctx, phase, before, started, **action):
    after = _timers(ctx)
    try:
        summary = _timer_deltas(before, after, time.monotonic() - started, **action)
    except ValueError as error:
        raise ctx.failure(f"Actor timers during {phase}: {error}") from None
    log(f"Actor timers during {phase}: {summary}")


def _check_pause(ctx):
    # The countdown owns a real pause. Compare frames between native steps, never across one.
    first = None

    def still():
        nonlocal first
        now = _timers(ctx)
        if not all(s["paused"] and s["remaining"] for s in now.values()):
            first = None
            return False
        if not first or any(first[0][who]["remaining"] != now[who]["remaining"] for who in _PLAYERS):
            first = now, time.monotonic()
            return False
        start, at = first
        if time.monotonic() - at < 0.2:
            return False
        for who in _PLAYERS:
            if any(start[who][k] != now[who][k] for k in ("process", "elapsed", "effect", "duration")):
                raise ctx.failure(f"[{who}] actor timers changed while paused: {start[who]} -> {now[who]}")
        log(f"Actor timers paused for {time.monotonic() - at:.2f}s at {now}")
        return True

    ctx.wait_for("both clocks and effects stay still between wait steps", still, 4,
                 explain=lambda: f"last paused readings {first}")


def _walk_and_wait(ctx):
    position = ctx.wait_for("the guest is on the starting floor", lambda: ctx.my_position("guest"), 5)
    started, before = time.monotonic(), _timers(ctx)
    ctx.press("guest", "forward")
    try:
        def moved():
            current = ctx.my_position("guest")
            if not current or distance(position[:2], current[:2]) < 64:
                return False
            now = _timers(ctx)
            return all(now[who]["process"] - before[who]["process"] >= 1.5 for who in _PLAYERS)

        ctx.wait_for("the guest walks with the timed blessing", moved, 5)
    finally:
        ctx.release("guest", "forward")
    _check_timers(ctx, "walking", before, started)

    hours = 2  # Leave a second pause window if the first countdown step coincides with opening the menu.
    started, before = time.monotonic(), _timers(ctx)
    try:
        ctx.begin_shared_wait("guest", hours)
        _check_pause(ctx)
        ctx.wait_for("both games finish waiting", lambda: all(ctx.takes_input(who) for who in _PLAYERS), 15)
        ctx.wait_for("both calendars agree after waiting", ctx.same_calendar, 5)
        _check_timers(ctx, "the shared wait", before, started, wait_hours=hours)
    finally:
        for who in _PLAYERS:
            if ctx.shared_wait_menu(who):
                ctx.tap_key(who, ESCAPE_KEY)


def scenario_party_fast_travels(ctx):
    """Walk, wait and follow the same timed blessing as each player leads the party to Riverwood.
    Console FastTravel queues the same move with the marker as the map."""

    def dispel(who):
        ctx.console_on(who, f"player.dispel {_BLESSING:X}")
        ctx.wait_for(f"[{who}] the fixture blessing is gone", lambda: not _timer(ctx, who), 5)

    home = ctx.player_cell("host")

    def return_home():
        if ctx.player_cell("host") != home:
            ctx.both_go(HOME_CELL)

    with ExitStack() as cleanup:
        for who in _PLAYERS:
            if _timer(ctx, who):
                raise ctx.failure(f"[{who}] start without the fixture blessing {_BLESSING:X}")
            cleanup.callback(dispel, who)
            ctx.console_on(who, f"player.cast {_BLESSING:X} player left")
            ctx.wait_for(f"[{who}] the timed blessing is active", lambda who=who: _timer(ctx, who), 5)
        _walk_and_wait(ctx)
        cleanup.callback(return_home)
        for leader, follower in (("host", "guest"), ("guest", "host")):
            ctx.both_go("river", RIVER_CELL)
            other_cell = ctx.player_cell(follower)
            started, before = time.monotonic(), _timers(ctx)
            ctx.travel(leader, lambda leader=leader: ctx.console_on(leader, f"fasttravel {INN_DOOR_OUTSIDE:X}"),
                       ctx.player_cell(leader))
            ctx.follows(follower, other_cell)
            phase = f"fast travel with the {leader} leading"
            ctx.players_together(f"in Riverwood after {phase}")
            ctx.wait_for("the trip advances the host calendar",
                         lambda: _hours(ctx.calendar("host")) - before["host"]["hour"] >= 0.5, 10)
            ctx.wait_for("the guest keeps the host's days passed and date", ctx.same_calendar, 10,
                         explain=lambda: ctx.calendars("after fast travel"))
            ctx.wait_for("the guest keeps the host's hour",
                         lambda: is_close(ctx.calendar("guest")["hour"], ctx.calendar("host")["hour"], 0.1), 10)
            _check_timers(ctx, phase, before, started, leader=leader)
        ctx.hold()


ARRIVAL_GAP = 500.0  # units from a MoveTo's target: the party arrives beside the one moved


def scenario_guest_quest_teleport(ctx):
    """The quest MoveTo native on a guest's own body leads the party to its destination: both players at its door."""
    try:
        before = ctx.player_cell("")
        ctx.player_command("client", {"cmd": "papyrus_call", "class": "ObjectReference", "function": "MoveTo",
                                  "self": 0x14, "args": [{"form": INN_DOOR_INSIDE}, 0.0, 0.0, 0.0, True],
                                  "player_action": True})
        ctx.wait_for("the guest's quest-native teleport arrives", lambda: ctx.player_cell("client") != before, 30)
        ctx.follows("", before)
        ctx.players_together("the guest's quest teleport carries the party")
        # Both at the MoveTo's destination, the inn's door, not only somewhere new.
        for name in ("client", ""):
            gap = distance(ctx.my_position(name), ctx.place_of(name, INN_DOOR_INSIDE))
            if gap > ARRIVAL_GAP:
                raise ctx.failure(f"[{name or 'host'}] the party arrived {gap:.0f} units from the MoveTo's door "
                                  f"{INN_DOOR_INSIDE:X}, more than {ARRIVAL_GAP:.0f}")
    finally:
        ctx.both_go(HOME_CELL)


def scenario_party_travel_with_menu(ctx):
    """A following player can be in the inventory menu when the leader travels."""
    home = ctx.player_cell("")
    try:
        for leader, follower in (("", "client"), ("client", "")):
            ctx.both_go(INN)
            before = ctx.player_cell(follower)
            ctx.tap_key(follower, 0x17)  # I: the native inventory shortcut
            ctx.wait_for("the follower opens InventoryMenu", lambda: "InventoryMenu" in ctx.open_menus(follower), 10)
            ctx.travel(leader, lambda: ctx.console_on(leader, f"coc {HOME_CELL}"), ctx.player_cell(leader))
            ctx.follows(follower, before)
            ctx.players_together("the player in the menu follows the leader")
            if "InventoryMenu" in ctx.open_menus(follower):
                ctx.tap_key(follower, 0x0F)
                ctx.wait_for("the follower closes its inventory", lambda: "InventoryMenu" not in ctx.open_menus(follower), 10)
    finally:
        for name in ("", "client"):
            if "InventoryMenu" in ctx.open_menus(name):
                ctx.tap_key(name, 0x0F)
        if ctx.player_cell("") != home or ctx.player_cell("client") != home:
            ctx.both_go(HOME_CELL)


def scenario_actors_walk_after_arrival(ctx):
    """The party arrives in Riverwood, then in the Sleeping Giant: for 12 s in each, every actor that moves while drawn
    walks on both games (its feet move against its body about as far as it goes). An NPC sliding with its feet still,
    or walking in slow motion, fails it, the host's own actors and the guest's copies alike (check_gait). A culled
    actor's skeleton keeps its last pose by engine design, so its steps are not counted (actor-movement.md)."""
    walked = {}
    try:
        for cell in (OUTDOOR_CELL, INN):
            seen = ctx.gait_after_arrival(cell, walked=walked)
            if seen:
                raise ctx.failure(f"in {cell}, {len(seen)} actors moved without walking: " + " | ".join(seen))
        # Each game saw someone walk in view somewhere: an all-culled run checks nothing.
        if unseen := ctx.unwatched(walked):
            raise ctx.failure(" | ".join(unseen))
    finally:
        ctx.both_go(HOME_CELL)
