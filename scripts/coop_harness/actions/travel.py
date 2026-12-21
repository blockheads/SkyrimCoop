"""Travel, staging and native water observations."""
import math
import time
from contextlib import contextmanager

from ..checks import Missing, dialogue, travel
from ..checks.inventory import equals
from ..common import DIVE_SECONDS, DO_NOTHING_PACKAGE, ON_GROUND, OUTDOOR_CELL, SURFACE_PACKAGE
from ..comparisons import SLIDE_DISTANCE, SLIDE_RATIO
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, sample, until
from .dialogue import input_state
from .magic import reading, status


def starting_cell(ctx, game):
    try:
        return travel.cell(ctx.player_cell(game), game or "host")
    except Missing as error:
        raise Inconclusive(str(error)) from error


def arrival(ctx, game, before, description, seconds=60, *, setup=False):
    try:
        until(ctx, f"[{game or 'host'}] {description}", lambda: ctx.player_cell(game),
              lambda current: travel.changed(current, before), seconds, setup=setup)
    except GameCrash:
        raise  # a crashed game has no HUD to ask
    except (TestFailure, Inconclusive) as error:
        # A refused trip says why on the HUD (CanFastTravel 40444: enemies near, encumbered, damage, midair...).
        error.args = (f"{error.args[0] if error.args else ''}; last HUD messages: {recent_hud(ctx, game)}", *error.args[1:])
        raise


def recent_hud(ctx, game, count=3):
    try:
        return ctx.hud_messages(game)[-count:]
    except GameCrash:
        raise  # the game died while asked: that is the stronger fact
    except (TestFailure, Inconclusive, OSError, TimeoutError) as error:
        return f"unreadable ({error})"  # the trip's own failure stays the one raised


def _arrivals(ctx, game):
    journal = (ctx.game(game).read_status(live=True) or {}).get("arrivals")
    if not isinstance(journal, list) or not all(isinstance(e, dict) and type(e.get("seq")) is int for e in journal):
        raise Inconclusive(f"[{game or 'host'}] no arrival journal: {journal!r}")
    return journal


def arrivals_cursor(ctx, game):
    """The sequence number the next entry of that game's arrival journal gets."""
    return max((e["seq"] for e in _arrivals(ctx, game)), default=-1) + 1


def arrivals_since(ctx, game, cursor):
    """That game's arrival journal from cursor on, refused when entries since were dropped."""
    journal = _arrivals(ctx, game)
    if journal and journal[0]["seq"] > cursor:
        raise Inconclusive(f"[{game or 'host'}] arrival journal lost entries {cursor} to {journal[0]['seq'] - 1}")
    return [e for e in journal if e["seq"] >= cursor]


def fade(ctx, game, seconds=15):
    until(ctx, f"[{game or 'host'}] the arrival's fade is over", lambda: input_state(ctx, game),
          dialogue.input_problems, seconds)


def arrived_party(ctx):
    return {who: input_state(ctx, who, world=True) for who in travel.PLAYERS}


def arrival_view(ctx, where):
    def camera(game):
        view = reading(ctx, game, "camera", target=0)
        return {k: view.get(k) for k in ("state", "yaw", "pitch", "position")}

    until(ctx, f"{where}, both games show the same view", lambda: {g: camera(g) for g in travel.PLAYERS},
          travel.same_view, 5)


def through_door(ctx, leader, follower, door, where, *, wait_fade=True):
    before = starting_cell(ctx, follower)
    ctx.look_apart()
    ctx.travel(leader, lambda: ctx.activate_on(leader, door), starting_cell(ctx, leader))
    ctx.follows(follower, before)
    ctx.players_together(where)
    if wait_fade:
        fade(ctx, follower)
    arrival_view(ctx, where)


@contextmanager
def forward(ctx, game):
    """Always let go. A failed key-up ends the action even if the observation succeeded."""
    ctx.press(game, "forward")
    try:
        yield
    except BaseException:
        with cleanup(ctx):
            ctx.release(game, "forward")
        raise
    ctx.release(game, "forward")


def _swimmer(ctx, game, form):
    world = status(ctx, game).get("world")
    if not isinstance(world, dict) or not isinstance(world.get("20"), dict):
        raise Inconclusive(f"[{game or 'host'}] no player snapshot")
    if str(form) not in world:
        raise ctx.failure(f"[{game or 'host'}] lost swimmer {form:X}")
    actor = world[str(form)]
    mod = actor.get("mod") or {}
    return dict(water=mod.get("water") or {}, voice=mod.get("voice"), package=mod.get("package_type"),
                position=(actor.get("placement") or {}).get("position"), health=(actor.get("values") or {}).get("health"))


def _dive(ctx, diver, observer, copy, label):
    seen = dict(lines=dict(owner=[], copy=[]), packages=[], healths=[])

    def watch():
        nonlocal seen
        row = dict(owner=_swimmer(ctx, diver, 0x14), copy=_swimmer(ctx, observer, copy))
        seen = travel.dive_sample(seen, row)
        return dict(row, seen=seen)

    # Face south, where the bed is deepest. Hold Forward first down and then up.
    ctx.console_on(diver, "player.setangle z 180")
    ctx.console_on(diver, "player.setangle x 80")
    with forward(ctx, diver):
        for game, form, who in ((diver, None, "player"), (observer, copy, label)):
            until(ctx, f"[{game or 'host'}] {who}'s head under water", lambda: ctx.water(game, form),
                  lambda water: equals(water.get("head_under"), True, "head under"), 5)
        until(ctx, f"[{diver or 'host'}] under for {DIVE_SECONDS}s", watch,
              lambda row: travel.submerged(row, DIVE_SECONDS), DIVE_SECONDS + 5)

    ctx.console_on(diver, "player.setangle x -80")
    with forward(ctx, diver):
        until(ctx, f"[{diver or 'host'}] surfaces and gasps", watch, travel.surfaced, 10)
    ctx.console_on(diver, "player.setangle x 0")
    final = until(ctx, f"[{observer or 'host'}] {label} surfaced and both lines ended", watch, travel.lines_over, 10)
    check(ctx, "one shared gasp, no independent package or damage", final,
          lambda row: travel.dive(row, DO_NOTHING_PACKAGE, SURFACE_PACKAGE))


def _watched(ctx, game):
    actors = ctx._raced(game)
    return [dict(id=form, cell_changes=a.get("cell_changes"), cell_frames=a.get("cell_frames"))
            for form, a in actors.items() if a.get("player") is True]


def _warps(ctx, game):
    result = []
    for form, actor in ctx._raced(game, stop=True).items():
        if type(actor.get("warps")) is not int:
            raise Inconclusive(f"jitter missing warp count for {form}")
        if actor["warps"]:
            result.append(dict(id=f"{int(form):X}", **{k: actor.get(k) for k in ("copy", "warps", "sweep", "race")}))
    return result


class TravelActions:
    def player_cell(ctx, instance):
        world = (ctx.game(instance).read_status(live=True) or {}).get("world") or {}
        return ((world.get("20") or {}).get("placement") or {}).get("cell")

    def both_go(ctx, cell, command=None):
        """A host console move stages the party. Both old copies can still be visible before arrival."""
        before = {game: starting_cell(ctx, game) for game in ("", "client")}
        ctx.console_on("", command or f"coc {cell}")
        for game, old in before.items():
            arrival(ctx, game, old, f"arrived in {cell}", setup=game == "")
        until(ctx, f"in {cell}, each game shows the other player", lambda: arrived_party(ctx),
              lambda rows: travel.together(rows, same_cell=False), 60)
        for game in before:
            fade(ctx, game, 10)

    def watch_races(ctx):
        """Start the native frame watchers before travel."""
        ctx.player_command("", {"cmd": "jitter", "start": True})
        try:
            ctx.player_command("client", {"cmd": "jitter", "start": True})
        except BaseException:
            with cleanup(ctx):
                ctx._raced("", stop=True)
            raise

    def _raced(ctx, instance, stop=False):
        actors = reading(ctx, instance, "jitter", stop=stop).get("actors")
        if not isinstance(actors, dict) or (stop and not actors):
            raise Inconclusive(f"[{instance or 'host'}] no actors in jitter reading")
        return actors

    def races(ctx, seconds=10.0):
        """Let the frame watchers run for the requested window, then drain both once."""
        waiting = ["", "client"]
        found = {}
        try:
            time.sleep(seconds)
            while waiting:
                game = waiting.pop(0)
                found[game or "host"] = _warps(ctx, game)
            return found
        finally:
            for game in waiting:
                with cleanup(ctx):
                    ctx._raced(game, stop=True)

    def expect_no_copy_races(ctx, seconds=10.0, frames=2, sampled=60):
        try:
            for game in ("", "client"):
                until(ctx, f"[{game or 'host'}] the player copy is watched in its new cell",
                      lambda: _watched(ctx, game), lambda actors: travel.watched(actors, sampled), 30)
        except BaseException:
            for game in ("", "client"):
                with cleanup(ctx):
                    ctx._raced(game, stop=True)
            raise
        found = ctx.races(seconds)
        for actors in found.values():
            for actor in actors:
                actor["race"] = [{k: e[k] for k in ("frame", "step", "at", "latest", "hidden", "root", "camera", "seen") if k in e}
                                 for e in actor["race"] or [] if e["step"] > 1]
        check(ctx, "no standing copy raced across the screen", found, lambda row: travel.races(row, frames))

    def solo_move(ctx, instance, x, y):
        """Place one player above the floor without queuing party travel."""
        high = 30000.0
        ctx.console_on(instance, "tgm")
        try:
            ctx.player_command(instance, {"cmd": "place", "position": [x, y, high]})
            ray = until(ctx, f"[{instance or 'host'}] the floor at ({x:.0f}, {y:.0f}) is loaded",
                        lambda: reading(ctx, instance, "ray", **{"from": [x, y, high], "to": [x, y, -high]}).get("ray"),
                        travel.floor, 30, setup=True)
            z = ray["point"][2]
            ctx.player_command(instance, {"cmd": "place", "position": [x, y, z + 20]})
            until(ctx, f"[{instance or 'host'}] stands on the ground there",
                  lambda: ctx.local_player(instance).get("character_state"),
                  lambda state: equals(state, ON_GROUND, "character state"), 10, setup=True)
        except BaseException:
            with cleanup(ctx):
                ctx.console_on(instance, "tgm")
            raise
        ctx.console_on(instance, "tgm")
        return {"at": [x, y, z], "cell": ctx.player_cell(instance)}

    def water(ctx, instance, form_id=None):
        return _swimmer(ctx, instance, 0x14 if form_id is None else form_id)["water"]

    def travel(ctx, instance, how, cell_before):
        if type(cell_before) is not int or cell_before <= 0:
            raise Inconclusive(f"[{instance or 'host'}] no starting cell")
        how()
        arrival(ctx, instance, cell_before, "arrived somewhere new")
        fade(ctx, instance)

    def players_together(ctx, where):
        until(ctx, f"{where}: both in one cell, each game shows the other player",
              lambda: arrived_party(ctx), travel.together, 30)

    def follows(ctx, instance, cell_before):
        arrival(ctx, instance, cell_before, "follows the party")
        fade(ctx, instance)

    def open_menus(ctx, instance):
        return (ctx.game(instance).read_status() or {}).get("menus") or []


def _positions(ctx, game, original=None):
    frame = status(ctx, game)
    player, actors = frame.get("player"), frame.get("actors")
    if not isinstance(player, dict) or not isinstance(actors, dict):
        raise Inconclusive("no player or copy snapshot")
    form = ctx.other_player(actors)
    if original is not None and form != original:
        raise ctx.failure(f"lost the other player's copy {original:X}, now {form}")
    return dict(player=player.get("position"), other=(actors.get(str(form)) or {}).get("actual"), copy=form)


def walk_off_stack(ctx, cell):
    for game in ("client", ""):
        row = until(ctx, f"[{game or 'host'}] players stand on one spot in {cell}", lambda: _positions(ctx, game),
                    lambda r: travel.stacked(r) if r["copy"] else ["no other player"], 5)
        if game:
            copy = row["copy"]
    arrival_view(ctx, f"in {cell}")
    rotation = ctx.local_player("client").get("rotation")
    if not isinstance(rotation, list) or len(rotation) != 3 or type(rotation[2]) not in (int, float):
        raise Inconclusive(f"guest arrival rotation unavailable: {rotation}")
    ctx.console_on("client", f"player.setangle z {math.degrees(rotation[2]) % 360:.0f}")
    cells = {who: starting_cell(ctx, who) for who in travel.PLAYERS}
    with forward(ctx, "client"):
        until(ctx, "guest walks off the stack", lambda: _positions(ctx, "client", copy),
              lambda row: travel.clear(row, 100), 10)
    # DecideOverlaps drops the exemption once the two actors are no longer within 60 units.
    until(ctx, "guest stays off the arrival spot after key-up", lambda: _positions(ctx, "client", copy),
          lambda row: travel.clear(row, 60), 5)
    check(ctx, "walking off opened no menu and took neither player elsewhere", arrived_party(ctx),
          lambda pair: dialogue.input_both(pair) + [p for who in travel.PLAYERS
                      for p in equals(pair[who].get("cell"), cells[who], f"{who} cell")])
    return copy


def walk_back(ctx, copy):
    ctx.face("client", copy)
    closest = anchor = since = None

    def read():
        nonlocal closest, anchor, since
        row = _positions(ctx, "client", copy)
        gap = travel.separation(row)
        closest = min(closest, gap) if closest is not None else gap
        now = time.monotonic()
        if closest < 80 and (anchor is None or math.dist(row["player"], anchor) > 2):
            anchor, since = row["player"], now
        row.update(closest=closest, gap=gap, still=0 if since is None else now - since, anchor=anchor)
        if problems := travel.collision(row):
            sample(ctx, "collision returned after walking off", row, problems)
            raise ctx.failure(" | ".join(problems))
        return row

    with forward(ctx, "client"):
        until(ctx, "guest walks back and stops or passes beside the host", read, travel.walk_back, 10)


def _gait(ctx, game):
    world = (ctx.game(game).read_status(live=True) or {}).get("world") or {}
    actors = reading(ctx, game, "gait", seconds=2.0).get("actors")
    if not isinstance(actors, dict):
        raise Inconclusive(f"[{game or 'host'}] missing gait observations")
    row = {}
    for form, steps in actors.items():
        if type(steps.get("travelled")) in (int, float) and steps["travelled"] < SLIDE_DISTANCE:
            continue
        actor = world.get(form) or {}
        mod = actor.get("mod") or {}
        row[form] = dict(role=actor.get("role") or "actor", name=(actor.get("identity") or {}).get("name") or "?",
                         process_level=mod.get("process_level"), package_type=mod.get("package_type"),
                         **{k: steps.get(k) for k in ("travelled", "feet", "frames", "hidden_frames")})
    return row


def watch_walks(ctx, cell, walked):
    """Keep the first slide per actor even when later two-second windows are clean."""
    ctx.both_go(cell)
    started = last = time.monotonic()
    issues, gaps = {}, []

    def observed():
        nonlocal last
        now = time.monotonic()
        if now - last >= 2:
            for game in ("", "client"):
                label = f"[{game or 'host'}] drawn steps in {cell}"
                try:
                    row = _gait(ctx, game)
                    distance, slides = travel.gait(row, SLIDE_DISTANCE, SLIDE_RATIO)
                except (Missing, Inconclusive) as error:
                    gaps.append(f"{label}: {error}")
                    sample(ctx, label, None, gap=str(error))
                    continue
                sample(ctx, label, row, slides.values())
                who = game or "host"
                walked[who] = max(walked.get(who, 0), distance)
                for form, problem in slides.items():
                    issues.setdefault((game, form), f"[{who}] {problem}")
            last = now
        return now - started >= 12

    # GaitWatch follows rendered copies. Host-owned NPCs cannot exercise the host's reader.
    if cell == OUTDOOR_CELL:
        ctx.hold_key("client", "w", 0.8)  # separate the two players after the coc
        for observer in ("", "client"):
            other = ctx.player_copy(observer)
            if not other:
                raise Inconclusive(f"[{observer or 'host'}] no other player to watch in {cell}")
            ctx.face(observer, other)
        ctx.hold_key("client", "s", 1.3)
        observed()
        ctx.hold_key("", "w", 1.1)
    ctx.wait_for(f"walking observations complete in {cell}", observed, 15)
    if issues:
        raise ctx.failure(f"in {cell}, {len(issues)} actors moved without walking: " + " | ".join(issues.values()))
    if gaps:
        raise Inconclusive(" | ".join(gaps))
