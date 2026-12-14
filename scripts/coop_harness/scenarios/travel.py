"""Cell arrivals, party travel and the clocks that advance during it."""
import time

from ..actions.exchanges import exchanges
from ..actions.interface import wait_menu
from ..actions.magic import status
from ..actions.travel import (
    arrival, fade, forward, river, set_position, starting_cell, swim, through_door, walk_back, walk_off_stack, watch_walks,
)
from ..actions.world import calendars, dismiss_rest, finish_rest
from ..checks import Missing, actors, travel, world
from ..checks.exchanges import door_events, guest_door
from ..checks.inventory import equals
from ..checks.session import differences
from ..checks.travel import BLESSING, PLAYERS
from ..common import HOME_CELL, INN, INN_DOOR_INSIDE, INN_DOOR_OUTSIDE, LYDIA, OUTDOOR_CELL, POSITION_TOLERANCE, RIVER_BANK, RIVER_CELL
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from ..utilities import log

_blessing, _hours = travel.blessing, travel.hours
ARRIVAL_GAP = 500.0


def scenario_teleport_keeps_copies(ctx):
    """A guest MoveTo within the cell keeps both the host copy and Lydia."""
    _, session_id, copy = ctx.spawn_host_npc(LYDIA, restrained=True)

    def observe():
        frame = status(ctx, "client")
        actors, player = frame.get("actors"), frame.get("player")
        if not isinstance(actors, dict) or not isinstance(player, dict):
            raise Inconclusive("missing guest snapshot during MoveTo")
        npc = next((int(a) for a, row in actors.items() if row.get("session_id") == session_id), None)
        return dict(host=ctx.other_player(actors), npc=npc, position=player.get("position"), cell=player.get("cell"),
                    target=(actors.get(str(copy)) or {}).get("actual"))

    before = check(ctx, "guest starts away from Lydia", observe(),
                   lambda row: travel.teleport_started(row, POSITION_TOLERANCE), setup=True)

    def kept():
        row = observe()
        if problems := travel.copies(row, before["host"], copy):
            sample(ctx, "guest keeps both copies", row, problems)
            raise ctx.failure(" | ".join(problems))
        return row

    # The rewritten travel path has no arrival log. Observe the actual destination and cell.
    ctx.console_on("client", f"player.moveto {copy:08X}")
    until(ctx, "[guest] reaches Lydia in the same cell", kept,
          lambda row: travel.teleport(row, before, POSITION_TOLERANCE), 10)
    end = time.monotonic() + 1.5
    while time.monotonic() < end:
        sample(ctx, "guest keeps both copies after arrival", kept())
        time.sleep(0.1)


def _actors(ctx, game):
    actors = status(ctx, game).get("actors")
    if not isinstance(actors, dict):
        raise Inconclusive(f"[{game or 'host'}] no actor list")
    return actors


def scenario_copy_leaves_water_with_owner(ctx):
    """The host moves from swimming to the bank. Its copy stops swimming too."""
    with river(ctx, "", "client") as copy:
        swim(ctx, "client", copy)
        set_position(ctx, "", (RIVER_BANK[0] + 150, *RIVER_BANK[1:]))
        swim(ctx, "", swimming=False)
        swim(ctx, "client", copy, swimming=False)
        ctx.hold()


def scenario_dive_client_player(ctx):
    """The guest dives, stays under and surfaces. Only the owner decides to gasp."""
    ctx.dive_roundtrip("client", "", "client's character")


def scenario_party_stacks_on_arrival(ctx, *, _game=None):
    """Stack in the inn and at home, then walk away and back into the other player."""
    home = False
    try:
        for cell in (INN, HOME_CELL):
            ctx.look_apart()
            ctx.both_go(cell)
            home = cell == HOME_CELL
            copy = walk_off_stack(ctx, cell)
            walk_back(ctx, copy)
            ctx.hold()
    finally:
        if not home:
            with cleanup(ctx):
                ctx.both_go(HOME_CELL)


def guest_leaves_inn(ctx):
    games = {"host": "", "guest": "client"}
    start = {who: ctx.engine_events(game)[1] for who, game in games.items()}
    with exchanges(ctx) as read:
        through_door(ctx, "client", "", INN_DOOR_INSIDE, "outside again with the guest leading")
        until(ctx, "guest led the door trip and arrived", read, guest_door, 10)
        events = {}
        for who, game in games.items():
            window, _ = ctx.engine_events(game, start[who], strict=True)
            events[who] = [e for e in window if e["kind"] == "activate"]
        check(ctx, "the host followed without replaying the door activation", events,
              lambda row: door_events(row, INN_DOOR_INSIDE))


def scenario_party_uses_door(ctx):
    """The host leads out and the guest leads back. Both arrivals restore the same view."""
    try:
        ctx.both_go(INN)
        through_door(ctx, "", "client", INN_DOOR_INSIDE, "outside the inn")
        until(ctx, "[guest] shows the host's NPCs outside", lambda: sorted(ctx.remote_npcs(_actors(ctx, "client"))),
              lambda npcs: [] if npcs else ["no visible NPC copies"], 30)
        through_door(ctx, "client", "", INN_DOOR_OUTSIDE, "back in the inn")
        guest_leaves_inn(ctx)
        ctx.hold()
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def scenario_party_quick_travel(ctx):
    """The guest exits and returns during a host stall. The party must stay at the last destination."""
    try:
        ctx.both_go(INN)
        inn = starting_cell(ctx, "")
        with ctx.game_stalled(""):
            ctx.activate_on("client", INN_DOOR_INSIDE)
            arrival(ctx, "client", inn, "out of the inn", 30)
            fade(ctx, "client")
            ctx.activate_on("client", INN_DOOR_OUTSIDE)
            until(ctx, "[guest] back in the inn", lambda: ctx.player_cell("client"),
                  lambda c: equals(travel.cell(c), inn, "cell"), 30)
        ctx.players_together("back in the inn")
        fade(ctx, "")
        end = time.monotonic() + 5
        while time.monotonic() < end:
            cells = {who: ctx.player_cell(who) for who in PLAYERS}
            check(ctx, "the party stays in the inn", cells, lambda row: differences(row, dict.fromkeys(PLAYERS, inn)))
            time.sleep(0.2)
        ctx.hold()
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


# hand-written: compare 41337 with a native ActiveEffect through a shared rest and both map leaders.
def scenario_party_fast_travels(ctx):
    """Walk, wait and follow the timed blessing as each player leads a trip to Riverwood."""
    home = starting_cell(ctx, "host")
    cast = []
    travelled = False
    try:
        for who in PLAYERS:
            check(ctx, f"[{who}] starts without the fixture blessing", _fixture(ctx, who),
                  lambda row: travel.blessing_active(row, False), setup=True)
            cast.append(who)
            ctx.console_on(who, f"player.cast {BLESSING:X} player left")
            until(ctx, f"[{who}] timed blessing is active", lambda: _fixture(ctx, who), travel.blessing_active, 5, setup=True)
        _walk_and_wait(ctx)
        travelled = True
        _fast_travel(ctx, "host", "guest")
        _fast_travel(ctx, "guest", "host")
        ctx.hold()
    finally:
        with cleanup(ctx):
            if travelled and ctx.player_cell("host") != home:
                ctx.both_go(HOME_CELL)
        for who in reversed(cast):
            with cleanup(ctx):
                ctx.console_on(who, f"player.dispel {BLESSING:X}")
                until(ctx, f"[{who}] fixture blessing is gone", lambda: _fixture(ctx, who),
                      lambda row: travel.blessing_active(row, False), 5)


def _fixture(ctx, who):
    try:
        return {who: travel.timer(status(ctx, who))}
    except Missing as error:
        raise Inconclusive(f"[{who}] {error}") from error


def _timer(ctx, who):
    """Strict single-frame diagnostic for the actor clock probe."""
    try:
        return travel.timer(ctx.player_command(who, {"cmd": "status"}))
    except Missing as error:
        raise ctx.failure(f"[{who}] {error}") from error


def _timers(ctx, *, walking=False):
    frames = {who: status(ctx, who) for who in PLAYERS}
    try:
        pair = {who: travel.timer(frames[who]) for who in PLAYERS}
    except Missing as error:
        raise Inconclusive(f"actor clocks: {error}") from error
    if any(timer is None for timer in pair.values()):
        check(ctx, "both timed blessings remain active", pair, travel.blessing_active)
    if walking:
        return pair, (frames["guest"].get("player") or {}).get("position")
    return pair


def _timer_deltas(before, after, wall, **action):
    summary, problems = travel.timer_deltas(before, after, wall, **action)
    if problems:
        raise ValueError(" | ".join([*problems, summary]))
    return summary


def _check_timers(ctx, phase, before, started, **action):
    row = dict(before=before, after=_timers(ctx), wall=time.monotonic() - started, **action)
    summary, problems = travel.timer_deltas(**row)
    description = f"Actor timers during {phase}"
    sample(ctx, description, row, problems, summary=summary)
    if problems:
        raise ctx.failure(f"{description}: " + " | ".join([*problems, summary]))
    log(f"{description}: {summary}")


def _check_pause(ctx):
    """Use a new reference after each native wait step. Fail immediately on drift within a step."""
    first = None

    def read():
        nonlocal first
        try:
            pair = _timers(ctx)
            waiting = travel.countdown(pair)
        except (Inconclusive, Missing):
            first = None
            raise
        if waiting:
            first = None
            return dict(after=pair, elapsed=0)
        now = time.monotonic()
        if not first or any(first[0][who]["remaining"] != pair[who]["remaining"] for who in PLAYERS):
            first = pair, now
        row = dict(before=first[0], after=pair, elapsed=now - first[1])
        if row["elapsed"] >= 0.2:
            check(ctx, "actor timers stay still while paused", row, travel.paused)
        return row

    def still(row):
        if row["elapsed"] < 0.2:
            return travel.countdown(row["after"]) or ["need 0.2 seconds within one countdown step"]
        return []

    until(ctx, "both clocks and effects stay still between wait steps", read, still, 4)


def _walk_and_wait(ctx):
    position = until(ctx, "the guest is on the starting floor", lambda: ctx.my_position("guest"),
                     actors.positioned, 5, setup=True)
    started, before = time.monotonic(), _timers(ctx)

    def walk():
        now, at = _timers(ctx, walking=True)
        return dict(start=position, position=at, before=before, now=now)

    with forward(ctx, "guest"):
        until(ctx, "the guest walks with the timed blessing", walk, travel.walking, 5)
    _check_timers(ctx, "walking", before, started)

    hours = 2
    started, before = time.monotonic(), _timers(ctx)
    try:
        ctx.begin_shared_wait("guest", hours)
        _check_pause(ctx)
        finish_rest(ctx, "both games finish waiting", 15)
        until(ctx, "both calendars agree after waiting", lambda: calendars(ctx), world.calendar_problems, 5)
        _check_timers(ctx, "the shared wait", before, started, wait_hours=hours)
    finally:
        dismiss_rest(ctx)


def _fast_travel(ctx, leader, follower):
    ctx.both_go("river", RIVER_CELL)
    other_cell = starting_cell(ctx, follower)
    started, before = time.monotonic(), _timers(ctx)
    ctx.travel(leader, lambda: ctx.console_on(leader, f"fasttravel {INN_DOOR_OUTSIDE:X}"), starting_cell(ctx, leader))
    ctx.follows(follower, other_cell)
    phase = f"fast travel with the {leader} leading"
    ctx.players_together(f"in Riverwood after {phase}")
    until(ctx, "the trip advances the host calendar", lambda: ctx.calendar("host"),
          lambda clock: travel.advanced(clock, before["host"]["hour"]), 10)
    until(ctx, "the guest keeps the host's days passed and date", lambda: calendars(ctx), world.calendar_problems, 10)
    until(ctx, "the guest keeps the host's hour", lambda: calendars(ctx), travel.hour_agreement, 10)
    _check_timers(ctx, phase, before, started, leader=leader)


def scenario_guest_quest_teleport(ctx):
    """A quest MoveTo on the guest's own body leads both players to the inn's door."""
    try:
        before = starting_cell(ctx, "")
        ctx.player_command("client", {"cmd": "papyrus_call", "class": "ObjectReference", "function": "MoveTo",
                                      "self": 0x14, "args": [{"form": INN_DOOR_INSIDE}, 0.0, 0.0, 0.0, True],
                                      "player_action": True})
        arrival(ctx, "client", before, "the guest's quest-native teleport arrives", 30)
        ctx.follows("", before)
        ctx.players_together("the guest's quest teleport carries the party")
        pair = {}
        for who in ("guest", "host"):
            at = ctx.my_position(who)
            door = ctx.world_state(who, [INN_DOOR_INSIDE]).get(INN_DOOR_INSIDE)
            pair[who] = dict(position=at, target=(door or {}).get("position"))
        check(ctx, f"both players at the MoveTo door {INN_DOOR_INSIDE:X}", pair,
              lambda rows: travel.at_door(rows, ARRIVAL_GAP))
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def scenario_party_travel_with_menu(ctx):
    """Each player follows once with the inventory menu open."""
    home = starting_cell(ctx, "")
    try:
        for leader, follower in (("", "client"), ("client", "")):
            ctx.both_go(INN)
            before = starting_cell(ctx, follower)
            ctx.tap_key(follower, 0x17)
            wait_menu(ctx, follower, "InventoryMenu", True, 10)
            ctx.travel(leader, lambda: ctx.console_on(leader, f"coc {HOME_CELL}"), starting_cell(ctx, leader))
            ctx.follows(follower, before)
            ctx.players_together("the player in the menu follows the leader")
            if "InventoryMenu" in ctx.menus(follower, required=True):
                ctx.tap_key(follower, 0x0F)
                wait_menu(ctx, follower, "InventoryMenu", False, 10)
    finally:
        for game in ("", "client"):
            with cleanup(ctx):
                if "InventoryMenu" in ctx.open_menus(game):
                    ctx.tap_key(game, 0x0F)
        with cleanup(ctx):
            if ctx.player_cell("") != home or ctx.player_cell("client") != home:
                ctx.both_go(HOME_CELL)


def scenario_actors_walk_after_arrival(ctx):
    """Observe each drawn actor for 12 seconds per cell. Each game needs at least one visible walk."""
    walked = {}
    try:
        for cell in (OUTDOOR_CELL, INN):
            watch_walks(ctx, cell, walked)
        if unseen := ctx.unwatched(walked):
            raise Inconclusive(" | ".join(unseen))
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)
