"""Collision trials: the same push in a game with no session and in the duo (docs/design/physics-sync.md, "The vanilla
baseline"). A trial stages objects ahead of a player on one lane, the player walks into them, and every game's bodies
are traced each frame; collision_metrics turns the traces into numbers, and a vanilla game's runs set their range."""
import gzip
import json
import math
import time

from .. import collision_metrics
from ..checks import Missing, bodies, collisions
from ..checks.inventory import equals
from ..common import ROOT
from ..duo_lock import home_of
from ..comparisons import first_body
from ..errors import GameCrash, Inconclusive, TestFailure
from ..evidence import check, observing, sample, until
from .physics import place_before, record_bodies
from ..utilities import log

BASELINE = ROOT / "scripts/coop_harness/baselines/collisions.json"
# What the baseline is: our plugin with no session (its physics intercepts do nothing there; a game without the plugin
# cannot run a trial), the second game running beside it (vanilla_start beside=true) as on the duo: alone, a frame never
# hitches and the hold's spring lets go another way (drop_on_bottles 20261221, physics.md). The sample is called beside.
FLOOR = "with the plugin, no session, the second game running beside"


def baseline_paths():
    """Each baseline round's paths, so a changed metric scores vanilla again offline (<kind>-<sample>.json.gz): out of
    git, in the main checkout's build/coop-test, which every worktree shares."""
    return home_of(ROOT, ROOT / "build/coop-test") / "baselines/collision-paths"
# The lane every trial runs on, in QASmoke (the hall's floor from the coc spot, clear for 600 units): the same line in
# a game alone and in the duo, whoever walks it.
LANE = {"from": [-363.0, 2035.0, 6976.0], "along": [1.0, 0.0]}
# Two games' rests of one object agree within this (the send rule's limit is 2 units).
REST_APART = 2.0

CHEESE_WHEEL, CABBAGE, BUCKET, APPLE, BREAD, POTATO, TOMATO, SWEET_ROLL = "64B33", "64B3F", "747FB", "64B2F", "65C97", "64B41", "64B42", "64B3D"
NORD_MEAD, ALTO_WINE, CAST_IRON_POT, KETTLE = "34C5D", "3133B", "318FA", "318FB"


def _grid(bases, columns, first=120, spacing=32):
    """Items in rows across the lane, `columns` wide, the first row `first` units ahead."""
    return [(base, first + (n // columns) * spacing, (n % columns - (columns - 1) / 2) * spacing) for n, base in enumerate(bases)]


# What a trial stages: items as (base to spawn or "ref:<id>" of the cell's own, units along the lane, units across),
# the height they drop from (above the tallest item's centre: a cabbage set 6 units up was in the floor and shot out
# sideways), and how long the player walks. `group`: held to vanilla as a whole (a pile's objects
# trade places run to run), not object by object.
TRIALS = {
    "push_line": {"items": [("ref:32AFE", 120, 0), ("ref:32AFF", 170, 0)], "lift": 20, "walk": 1.5},
    "push_mixed": {"items": [(CHEESE_WHEEL, 120, 0), (CABBAGE, 165, 0), (BUCKET, 215, 0)], "lift": 8, "walk": 2.0},
    # A tavern table's worth on the floor: bottles standing, food, pots.
    "tavern": {"items": _grid([CHEESE_WHEEL, NORD_MEAD, CABBAGE, ALTO_WINE, BREAD, BUCKET, APPLE, KETTLE, NORD_MEAD, POTATO,
                                CAST_IRON_POT, SWEET_ROLL, TOMATO, ALTO_WINE, CHEESE_WHEEL, APPLE], columns=4),
               "lift": 14, "walk": 3.0, "group": True},
    # The player picks up a bucket (Activate held), carries it into a pile of clutter and lets go in it.
    "carry_into_pile": {"items": [(BUCKET, 90, 0)] + _grid([CHEESE_WHEEL, NORD_MEAD, CABBAGE, ALTO_WINE, BREAD, KETTLE, APPLE, CAST_IRON_POT,
                                                            NORD_MEAD, POTATO, SWEET_ROLL, TOMATO], columns=4, first=210, spacing=26),
                        "lift": 14, "walk": 3.0, "group": True, "carry": True},
    # A cheese wheel stacked on another (the fourth number: dropped that much higher), the top one grabbed, held still
    # for `hold` seconds against the one under it and let go: it falls back (docs/bugs.md, "A released wheel freezes").
    "stack_release": {"items": [(CHEESE_WHEEL, 100, 0), (CHEESE_WHEEL, 100, 0, 16)], "lift": 8, "walk": 0, "grab": 1, "hold": 1.5},
    # As the playtest's (2026-11-16): the top wheel of a stack in a pile of wheels, carried forward through the pile and
    # back (`moves`), lifted, held still over the stack and let go.
    "pile_carry_release": {"items": [(CHEESE_WHEEL, 100, 0), (CHEESE_WHEEL, 100, 0, 16)] + _grid([CHEESE_WHEEL] * 4, columns=2, first=135, spacing=34),
                           "lift": 8, "walk": 0, "grab": 1, "moves": [(["forward"], 0.5), (["back"], 0.4)], "hold": 1.5, "group": True},
    # Picked up and dropped on a pile: the first item grabbed, lifted (`raise` degrees, before the walk: `lift_first`),
    # carried over the pile, held still there and let go, so it falls onto a pile asleep (docs/re/systems/physics.md,
    # "A body landing on a sleeping pile"). A bucket onto a tavern pile, a cheese wheel onto wheels, a cabbage onto
    # standing bottles.
    "drop_on_pile": {"items": [(BUCKET, 90, 0)] + _grid([CHEESE_WHEEL, NORD_MEAD, CABBAGE, ALTO_WINE, BREAD, KETTLE, APPLE, CAST_IRON_POT,
                                                         POTATO], columns=3, first=140, spacing=24),
                     "lift": 14, "walk": 0, "grab": 0, "raise": 28, "lift_first": True, "moves": [(["forward"], 0.3)], "hold": 0.8, "group": True},
    "drop_wheel_on_wheels": {"items": [(CHEESE_WHEEL, 90, 0)] + _grid([CHEESE_WHEEL] * 6, columns=3, first=140, spacing=30),
                             "lift": 8, "walk": 0, "grab": 0, "raise": 28, "lift_first": True, "moves": [(["forward"], 0.3)], "hold": 0.8,
                             "group": True},
    "drop_on_bottles": {"items": [(CABBAGE, 90, 0)] + _grid([NORD_MEAD, ALTO_WINE, NORD_MEAD, ALTO_WINE, NORD_MEAD, ALTO_WINE], columns=3,
                                                            first=140, spacing=20),
                        "lift": 14, "walk": 0, "grab": 0, "raise": 28, "lift_first": True, "moves": [(["forward"], 0.3)], "hold": 0.8, "group": True},
}


def walk_trial(ctx, walker, kind, objects, mine):
    trial = TRIALS[kind]
    first = objects[0][mine]
    if trial.get("carry"):
        ctx.grab(walker, first)
    if "grab" in trial:
        held = objects[trial["grab"]][mine]
        ctx.grab(walker, held)

        def lift():
            pitch = ctx.camera_view(walker)[2]
            ctx.turn_to(walker, pitch=pitch - trial.get("raise", 12), rate=30, keep=[{"holding": held}], name="lifts it")

        if trial.get("lift_first"):
            lift()
        for buttons, seconds in trial.get("moves", []):
            ctx.carry(walker, held, buttons, seconds)
        if not trial.get("lift_first"):
            lift()
        ctx.carry(walker, held, [], trial["hold"])
        let_go = check(ctx, "position before release", ctx.body_of(walker, held), bodies.located)
        release(ctx, walker, held)
        return dict(position=let_go["position"])
    if trial["walk"]:
        ready = ["takes_input"] if trial.get("carry") else ["takes_input", "on_ground"]
        ctx.act(walker, {"name": f"walks into the {kind} objects", "ready": ready,
                         "buttons": ["forward"], "until": [{"for": trial["walk"]}], "seconds": trial["walk"] + 2})
    if trial.get("carry"):
        grabbed = check(ctx, "carried the bucket into the pile", ctx.local_player(walker).get("grabbed"),
                        lambda value: equals(value, first, "grabbed"))
        release(ctx, walker, first)
        return dict(held_to_the_end=grabbed == first)
    return {}


# A carried object resting a few tenths of a degree off level is grabbed at another point and hangs about 10 units
# higher (carry_into_pile, 20261221); a stacked wheel knocked off its base during staging cannot be grabbed over the
# stack (pile_carry_release, 20261221-072731). When a carry object lands slightly off level (LEVEL_TILT..RELEVEL_MAX_TILT),
# re-level only objects[0] from RELEVEL_LIFT without disturbing the rest; otherwise stage all objects again.
LEVEL_TILT = 0.1
RELEVEL_MAX_TILT = 5.0
RELEVEL_LIFT = 2
STACK_HORIZ = 6.0
STACK_TILT = 15.0
LEVEL_TRIES = 8


def _staging_problem(ctx, kind, objects, mine):
    trial = TRIALS[kind]
    tilt = None
    if trial.get("carry"):
        tilt = collision_metrics.tilt_degrees(ctx.body_of(mine, objects[0][mine])["rotation"])
    items = trial["items"]
    for index, (_, along, side, *above) in enumerate(items):
        height = sum(above)
        if height <= 0:
            continue
        base_index = next((i for i, (_, a, s, *up) in enumerate(items) if not sum(up) and (a, s) == (along, side)), 0)
        body = ctx.body_of(mine, objects[index][mine])
        below = ctx.body_of(mine, objects[base_index][mine])
        pos, under = body["position"], below["position"]
        horiz = math.hypot(pos[0] - under[0], pos[1] - under[1])
        dz = pos[2] - under[2]
        stack_tilt = collision_metrics.tilt_degrees(body["rotation"])
        if horiz > STACK_HORIZ or dz < height / 2 or stack_tilt > STACK_TILT:
            at = [round(x, 1) for x in pos]
            return (f"stacked object {index} lay at {at} ({horiz:.1f} units off stack, dz {dz:.1f}, tilted {stack_tilt:.1f} degrees)",
                    False)
    if tilt is not None and tilt >= LEVEL_TILT:
        return f"the carried object rests tilted {tilt:.2f} degrees", tilt <= RELEVEL_MAX_TILT
    return None, False


def dropping(ctx, ref, spot):
    """Reads the dropped object, waking it again each second it still sleeps in the air at the drop point: a wake before
    its last setpos landed does nothing (20261221-143717)."""
    woken = [time.monotonic()]

    def read():
        body = ctx.body_of("", ref)
        if (body and body.get("awake") is False and math.dist(body["position"], spot) <= 0.05
                and time.monotonic() > woken[0] + 1):
            log(f"[host] {ref:X} still sleeps at the drop point: woken again")
            ctx.player_command("", {"cmd": "wake", "ref": ref})
            woken[0] = time.monotonic()
        return body
    return read


def stage_level(ctx, kind, objects, games, mine):
    """Stages the trial's objects; a carried object slightly off level re-levels only objects[0] from RELEVEL_LIFT,
    while a tipped carry or fallen stack stages all objects again, at most LEVEL_TRIES stagings, else Inconclusive."""
    relevel = False
    for attempt in range(1, LEVEL_TRIES + 1):
        if relevel:
            ctx.stage_objects(kind, objects, games, only=(0,), lift=RELEVEL_LIFT)
        else:
            ctx.stage_objects(kind, objects, games)
        problem, relevel = _staging_problem(ctx, kind, objects, mine)
        if not problem:
            return
        log(f"[{mine or 'host'}] {kind}: {problem} (staging {attempt} of {LEVEL_TRIES})")
    raise Inconclusive(f"{kind}: {problem} after {LEVEL_TRIES} stagings")


class Taken(Inconclusive):
    """The release's tap took the held object into the player's inventory."""


TAKEN_TRIES = 3


def release(ctx, walker, held):
    """Taps Activate to let go. 42420 acts on the key's release: a grab still going lets go, else the pending activation
    takes the object; a hand that let go in the tap's frames took the bucket (carry_into_pile 20261221-150030)."""
    who = walker or "host"
    if not ctx.local_player(walker).get("grabbed"):
        log(f"[{who}] the hand already let go of {held:X}: no tap")
        return
    ctx.tap(walker, "activate")
    until(ctx, f"[{who}] lets go of it", lambda: ctx.local_player(walker).get("grabbed"),
          lambda value: equals(value, 0, "grabbed"), 4)
    if ctx.body_of(walker, held) is None:
        raise Taken(f"[{who}] the tap that let go of {held:X} took it: the hand let go before Activate's key-up (42420)")


def wait_for_pile(ctx, games, objects, drain):
    # A body leaning on the player can stay awake. Compare half-unit bins for a full second.
    anchor = since = None

    moved, last = [], None

    def read():
        nonlocal anchor, since, moved, last
        drain()
        positions = {}
        try:
            for game in games:
                ids = [o[game] for o in objects]
                rows = ctx.world_state(game, ids)
                positions[game] = [bodies.position(first_body(rows.get(i)), f"[{game or 'host'}] {i:X}") for i in ids]
        except (Missing, Inconclusive):
            anchor = None
            raise
        bins = [[round(x * 2) for x in p] for group in positions.values() for p in group]
        now = time.monotonic()
        if bins != anchor:
            if last:
                moved = [f"[{game or 'host'}] {o[game]:X} by {math.dist(p, last[game][i]):.2f}"
                         for game, group in positions.items() for i, (o, p) in enumerate(zip(objects, group))
                         if p != last[game][i]]
            anchor, since = bins, now
        last = positions
        return dict(positions=positions, seconds=now - since, moved=moved)

    return until(ctx, "every object rests in every game", read, collisions.still, 45)["positions"]


def round_metrics(trial, paths, held_z=None):
    """One game's round from its objects' paths (collision_metrics.path_of), in the trial's order: the metrics each
    key is judged by, and each object's rest. `held_z`: where the hand let the grabbed object go."""
    each = {str(n): collision_metrics.measure(path) for n, path in enumerate(paths)}
    keys = {"all": collision_metrics.measure_group(list(each.values()))} if trial.get("group") else dict(each)
    if trial.get("carry"):
        keys["carried"] = {k: v for k, v in each["0"].items() if k != "rest"}
    if "grab" in trial:
        released = each[str(trial["grab"])]
        keys["released"] = {**{k: v for k, v in released.items() if k != "rest"},
                            "fell": held_z - released["rest"][2]}
    return keys, [m["rest"] for m in each.values()]


def compact_path(path):
    """A path as kept with the baseline: [seconds, x, y, z, speed] a frame."""
    return [[round(t, 6), *(round(x, 4) for x in position), round(speed, 3)] for t, position, speed in path]


def compact_pose(poses):
    """A pose path as kept with the baseline: [seconds, x, y, z, w, spin x, spin y, spin z] a frame."""
    return [[round(t, 6), *(round(q, 6) for q in rotation), *(round(w, 4) for w in spin)] for t, rotation, spin in poses]


def baseline_runs(kind, rounds):
    """A baseline sample's runs from its kept rounds ({"paths", "held_z"}): what collisions.json keeps for each."""
    trial = TRIALS[kind]
    runs = []
    for kept in rounds:
        paths = [[(t, [x, y, z], speed) for t, x, y, z, speed in path] for path in kept["paths"]]
        keys, _ = round_metrics(trial, paths, kept.get("held_z"))
        runs.append({i: {k: v for k, v in m.items() if k != "rest"} if m else None for i, m in keys.items()})
    return runs


def baseline_from_paths(baseline):
    """collisions.json again from the kept paths of every sample that has them: runs and ranges."""
    for kind, entry in baseline.items():
        for name in entry["runs"]:
            kept = baseline_paths() / f"{kind}-{name}.json.gz"
            if kept.exists():
                entry["runs"][name] = baseline_runs(kind, json.loads(gzip.decompress(kept.read_bytes())))
        every = [run for each in entry["runs"].values() for run in each]
        entry["rounds"] = len(every)
        entry["ranges"] = {i: collision_metrics.envelope([run[i] for run in every]) for i in every[0]}
    return baseline


def measure_trial(ctx, kind, walker, objects, samples, folder, action, rest):
    trial = TRIALS[kind]
    result = {"kind": kind, "walker": walker or "host", "trace": str(folder), "rests": {},
              "objects": [f"{base} {o['']:X}" for o, (base, *_) in zip(objects, trial["items"])]}
    distances = {}
    if trial.get("carry"):
        result["held_to_the_end"] = action["held_to_the_end"]
    if "grab" in trial:
        result["fell"] = round(action["position"][2] - rest[trial["grab"]][2], 1)
        result["held_z"] = action["position"][2]
    for game, entries in samples.items():
        label = game or "host"
        with observing(f"{kind} ({folder})"):
            collisions.paths(entries, [o[game] for o in objects], label)
        paths = [collision_metrics.path_of(entries, o[game]) for o in objects]
        result[label], result["rests"][label] = round_metrics(trial, paths, result.get("held_z"))
        distances[label] = [collision_metrics.measure(path)["moved"] for path in paths]
        if "grab" in trial:
            result.setdefault("slept_moving", {})[label] = collision_metrics.slept_moving(entries, objects[trial["grab"]][game])
    check(ctx, f"{kind} moved objects", distances, collisions.movement)
    return result


def vanilla_problems(row):
    """Replay the same per-round limits and median checks used to judge the lane."""
    runs, trial = row["runs"], TRIALS[row["kind"]]
    wrong, gaps = [], []
    if not runs or len(runs) != row["rounds"]:
        gaps.append(f"measured {len(runs)} of {row['rounds']} rounds")
    count = len(trial["items"])
    owner = runs[0].get("walker") if runs else None
    for n, run in enumerate(runs, 1):
        try:
            findings = collisions.round_problems(run, count, REST_APART, "grab" in trial, trial.get("carry"))
            wrong += [f"round {n}: {p}" for p in findings]
        except Missing as error:
            gaps.append(f"round {n}: {error}")
    for game in ("host", "client"):
        for key, bounds in row["ranges"].items():
            values, missing = collisions.measurements(runs, game, key, bounds)
            gaps += missing
            # A jump or shake is decisive even when a lost round makes a median impossible.
            ranges = bounds if len(values) == row["rounds"] else {}
            off = []
            if game != owner and owner in ("host", "client"):
                # The copy: how fast against its owner's game, round by round.
                ranges = {metric: span for metric, span in ranges.items()
                          if metric not in collision_metrics.OWNER_JUDGED}
                if "seconds" in ranges:
                    low, high = ranges["seconds"]
                    ranges["seconds"] = [low, high + collision_metrics.COPY_LAG]
                owners, _ = collisions.measurements(runs, owner, key, bounds)
                if len(values) == len(owners) == row["rounds"]:
                    off += collision_metrics.against_owner(values, owners, group=key == "all")
            if values:
                off += collision_metrics.compare(values, ranges, row["limits"])
            if off:
                objects = runs[0].get("objects") or []
                what = collision_metrics.object_name(key, objects) if len(objects) == count else key
                wrong.append(f"[{game}] {what}: " + ", ".join(off))
    if gaps and not wrong:
        raise Missing(" | ".join(gaps))
    return wrong + gaps


class CollisionActions:

    def collision_objects(ctx, kind, alone=False):
        """The trial's objects, spawned by the host once a session (staged: unstage removes them) or the cell's own:
        [{"": host id, "client": guest id}] in the trial's order."""
        made = ctx.__dict__.setdefault("COLLISION_OBJECTS", {})
        # Made in these games: ids start over in games booted again, where they name other objects.
        games = [""] if alone else ["", "client"]
        games_now = []
        for game in games:
            status = ctx.game(game).read_status() or {}
            games_now.append(((status.get("session") or {}).get("request"), status.get("pid"), (status.get("frames") or {}).get("frames", 0)))
        made_in = ctx.__dict__.get("COLLISION_GAMES")
        if made_in is not None and ([g[:2] for g in made_in] != [g[:2] for g in games_now] or any(now[2] < then[2] for now, then in zip(games_now, made_in))):
            made.clear()
            ctx.staged().clear()  # staged in games that are gone
        ctx.COLLISION_GAMES = games_now
        # Still there in every game (a guest that joined again has not got the earlier session's).
        if kind in made and all(game in o and (o[game] in (state := ctx.world_state(game, [o[game]]))) and first_body(state[o[game]])
                                for o in made[kind] for game in games):
            return made[kind]
        # One trial's objects on the lane at a time: another's left lying there would be staged into.
        if made:
            try:
                ctx.unstage()
            except GameCrash:
                raise
            except TestFailure as error:
                raise Inconclusive(f"could not clear previous collision trial: {error}") from error
            made.clear()
        objects = []
        for base, *_ in TRIALS[kind]["items"]:
            if base.startswith("ref:"):
                ref = int(base[4:], 16)
                ctx.staged().append(("put_back", ctx.where_now([ref])))  # the cell's own: off the lane again after
                objects.append({"": ref, "client": ref})
            elif alone:
                before = set(ctx.world_state(""))
                ctx.console_on("", f"player.placeatme {base} 1")
                host = next(iter(ctx.wait_for(f"[host] the new {base}", lambda: set(ctx.world_state("")) - before, 5)))
                ctx.staged().append(("object", host))
                objects.append({"": host})
            else:
                placed = ctx.place_object(base)
                objects.append({"": placed["host"], "client": placed["guest"]})
        made[kind] = objects
        return objects

    def stage_objects(ctx, kind, objects, games, *, only=None, lift=None):
        """The host sets the trial's objects (or only the indices in `only`) upright over their spots on the lane and
        lets them drop; returns once each rests there in every game."""
        trial, me, away = TRIALS[kind], LANE["from"], LANE["along"]
        across = [-away[1], away[0]]
        drop_lift = trial["lift"] if lift is None else lift
        indices = range(len(objects)) if only is None else only
        staged = []
        for index in indices:
            ids = objects[index]
            _, along, side, *above = trial["items"][index]
            ref = ids[""]
            spot = [me[0] + away[0] * along + across[0] * side, me[1] + away[1] * along + across[1] * side,
                    me[2] + drop_lift + sum(above)]
            staged.append((ids, spot))
            for axis in "xyz":
                ctx.console_on("", f"{ref:X}.setangle {axis} 0")
            for axis, value in zip("xyz", spot):
                ctx.console_on("", f"{ref:X}.setpos {axis} {value:.0f}")
        # The console leaves each asleep in the air, so all are in place before any drops: woken, they fall onto the
        # floor and settle.
        for ids, _ in staged:
            ctx.player_command("", {"cmd": "wake", "ref": ids[""]})
        for ids, spot in staged:
            ref = ids[""]
            rest = until(ctx, f"[host] {ref:X} rests on the lane", dropping(ctx, ref, spot),
                         lambda body: bodies.on_floor(body, spot, 120, dropped=True), 20, setup=True)
            for game in games[1:]:
                def shown(body, rest=rest):
                    problems = bodies.at_rest(body) if only is not None else []
                    return problems + bodies.nearby(body.get("position"), rest["position"], 2)
                until(ctx, f"[guest] shows {ids[game]:X} there", lambda: ctx.body_of(game, ids[game]),
                      shown, 8, setup=True)

    def collision_trial(ctx, walker="", kind="push_line", alone=False):
        """Stage one lane, perform the recorded input once and follow every item to rest."""
        trial = TRIALS[kind]
        games = [""] if alone else ["", "client"]
        mine = "client" if walker in ("client", "guest") else ""
        start, away = LANE["from"], LANE["along"]
        ctx.player_command(walker, {"cmd": "place", "position": start})
        if not alone:
            ctx.player_command("" if mine else "client", {"cmd": "place", "position": [start[0] - away[0] * 150, start[1] - away[1] * 150, start[2]]})
        objects = ctx.collision_objects(kind, alone)
        if len(objects) != len(trial["items"]) or any(len({o.get(game) for o in objects} - {None}) != len(objects) for game in games):
            raise Inconclusive(f"{kind} missing or duplicate staged objects: {objects}")
        stage_level(ctx, kind, objects, games, mine)
        first = objects[0][mine]
        place_before(ctx, walker, first, trial["items"][0][1], bearing=math.degrees(math.atan2(-away[0], -away[1])) % 360)
        if trial.get("grab"):
            ctx.face(walker, objects[trial["grab"]][mine])
        if not trial.get("carry") and "grab" not in trial:
            check(ctx, "walker behind the lane", dict(player=ctx.my_position(walker), first=ctx.body_of(walker, first)),
                  lambda row: collisions.lane(row, away), setup=True)

        refs = {game: sorted(o[game] for o in objects) + [0x14] for game in games}
        samples = {game: [] for game in games}
        with record_bodies(ctx, f"collision-{kind}", refs, samples, objects=objects, items=trial["items"]) as (folder, drain):
            action = walk_trial(ctx, walker, kind, objects, mine)
            if probe := ctx.__dict__.get("COLLISION_PROBE"):
                probe(walker, [o[mine] for o in objects])
            rest = wait_for_pile(ctx, games, objects, drain)
        return measure_trial(ctx, kind, walker, objects, samples, folder, action, rest[mine])

    def collision_restless(ctx, walker="client", kind="drop_wheel_on_wheels", rounds=6, seconds=4.0, after=4.5):
        """Trials until one leaves `walker`'s game creeping: `after` seconds past the let go its objects still move a
        little (0.1 to 3 units in a second, no rest). Then, still inside that trial, who_wakes on them there for
        `seconds`, with where the walker's player stands: what keeps a pile from its rest. None found: the rounds run."""
        game = "client" if walker in ("client", "guest") else ""
        found = {}
        def probe(_, refs):
            time.sleep(after)
            before = [ctx.body_of(game, ref) for ref in refs]
            time.sleep(1.0)
            now = [ctx.body_of(game, ref) for ref in refs]
            crept = {f"{ref:X}": round(math.dist(a["position"], b["position"]), 2) for ref, a, b in zip(refs, before, now)
                     if a and b and 0.1 < math.dist(a["position"], b["position"]) < 3.0}
            if len(crept) >= 2:
                found.update(crept=crept, player=[round(x, 1) for x in ctx.my_position(walker)],
                             bodies={f"{ref:X}": [round(x, 1) for x in b["position"]] for ref, b in zip(refs, now) if b},
                             wakers=ctx.who_wakes(game, refs, seconds))
        ctx.COLLISION_PROBE = probe
        try:
            for n in range(rounds):
                run = ctx.collision_trial(walker, kind)
                if found:
                    return {"round": n + 1, "trace": run["trace"], **found}
        finally:
            ctx.COLLISION_PROBE = None
        return {"rounds": rounds, "crept": {}}

    def collision_baseline(ctx, kind="push_line", rounds=20, sample="beside", keep_to=""):
        """In a game with no session (vanilla_start plugin=true beside=true: FLOOR): `rounds` trials kept as one sample of the
        baseline, each round's paths kept beside it (baseline_paths). A kind keeps only samples with kept paths, so
        every sample is scored by today's metrics. Returns the ranges and how many of these rounds a single one would
        have failed before. keep_to: a name; the rounds' metrics and paths go to baselines/floors/<kind>-<name>.json.gz instead, the baseline
        left as it is: a floor measured to compare, not adopted."""
        runs, kept = [], []
        for n in range(rounds):
            run = ctx.collision_trial("", kind, alone=True)
            runs.append({i: {k: v for k, v in m.items() if k != "rest"} if m else None for i, m in run["host"].items()})
            trace = json.loads((ROOT / run["trace"] / "bodies.json").read_text())
            kept.append({"paths": [compact_path(collision_metrics.path_of(trace["samples"][""], o[""]))
                                   for o in trace["objects"]],
                         "poses": [compact_pose(collision_metrics.pose_path(trace["samples"][""], o[""]))
                                   for o in trace["objects"]], "held_z": run.get("held_z")})
            log(f"baseline {kind} {n + 1}/{rounds}: " + "; ".join(
                f"#{i} moved {m['moved']:.0f} in {m['seconds']:.1f} s, peak {m['peak']:.0f}, jump {m['jump']:.1f}"
                for i, m in run["host"].items() if m))
        if keep_to:
            path = baseline_paths().parent / "floors" / f"{kind}-{keep_to}.json.gz"
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(gzip.compress(json.dumps({"kind": kind, "runs": runs, "kept": kept}).encode(), mtime=0))
            return {"rounds": rounds, "kept": str(path)}
        baseline = json.loads(BASELINE.read_text()) if BASELINE.exists() else {}
        before = baseline.get(kind, {})
        # Samples of another floor are not this one's.
        earlier = before.get("runs", {}) if before.get("floor") == FLOOR else {}
        # What a single round of these would have failed against the ranges before: the test's own noise.
        noise = sum(1 for run in runs if any(collision_metrics.outside(run[i], r) for i, r in before.get("ranges", {}).items() if run.get(i)))
        baseline_paths().mkdir(parents=True, exist_ok=True)
        (baseline_paths() / f"{kind}-{sample}.json.gz").write_bytes(gzip.compress(json.dumps(kept).encode(), mtime=0))
        # Only samples whose paths are kept, so every sample is scored by today's rule; one without is dropped.
        scored = {name: each for name, each in earlier.items()
                  if (baseline_paths() / f"{kind}-{name}.json.gz").exists()}
        samples = {**scored, sample: runs}
        every = [run for each in samples.values() for run in each]
        ranges = {i: collision_metrics.envelope([run[i] for run in every]) for i in runs[0]}
        baseline[kind] = {"floor": FLOOR, "items": [base for base, *_ in TRIALS[kind]["items"]], "rounds": len(every),
                          "measured": time.strftime("%Y-%m-%d"), "ranges": ranges, "runs": samples}
        BASELINE.parent.mkdir(parents=True, exist_ok=True)
        BASELINE.write_text(json.dumps(baseline, indent=1, sort_keys=True) + "\n")
        return {"ranges": ranges, "outside_before": f"{noise}/{rounds}"}

    def expect_collision_like_vanilla(ctx, walker="", kind="push_line", rounds=3):
        """`rounds` trials in the duo, held to the vanilla baseline (collision_metrics.compare): in each game no object
        ever jumps or shakes beyond vanilla's, the middle round moves within vanilla's ranges (how far, how long, how
        fast), and both games rest each object at one place every round. Fails naming every game, object and metric
        outside."""
        if rounds <= 0:
            raise Inconclusive("collision trial needs at least one round")
        trial = TRIALS[kind]
        keys = {"all"} if trial.get("group") else {str(i) for i in range(len(trial["items"]))}
        if trial.get("carry"):
            keys.add("carried")
        if "grab" in trial:
            keys.add("released")
        try:
            baseline = json.loads(BASELINE.read_text())
            collisions.baseline(baseline.get(kind), keys, [item[0] for item in trial["items"]])
            ranges = baseline[kind]["ranges"]
            limit = collision_metrics.limits(ranges, baseline)
        except (OSError, KeyError, TypeError, ValueError) as error:
            raise Inconclusive(f"no usable vanilla baseline of {kind}: {error}") from error

        runs = []
        row = dict(kind=kind, ranges=ranges, limits=limit, rounds=rounds, runs=runs)
        for n in range(rounds):
            try:
                for tries in range(TAKEN_TRIES, 0, -1):
                    try:
                        run = ctx.collision_trial(walker, kind)
                        break
                    except Taken as error:
                        if tries == 1:
                            raise
                        log(f"{kind} round {n + 1}: {error}: played again")
            except Inconclusive as error:
                if runs:
                    row["interrupted"] = str(error)
                    check(ctx, f"collision {kind} interrupted: {error}", row, vanilla_problems)
                raise
            runs.append(run)
            sample(ctx, f"{kind} round {n + 1}", run)
        traces = ", ".join(run["trace"].rsplit("/", 1)[-1] for run in runs)
        label = f"collision {kind}, {walker or 'host'} walks, {rounds} rounds ({traces})"
        check(ctx, label, row, vanilla_problems)
        log(f"{label}: as vanilla")
        return {"rounds": [{g: run[g] for g in ("host", "client")} for run in runs], "traces": traces}

    def collision_suite(ctx, kinds=None, walkers=("guest", "host")):
        """Every trial with each walker against the vanilla baseline: one line each, "as vanilla" or what is outside."""
        lines = {}
        for kind in kinds or list(TRIALS):
            for walker in walkers:
                try:
                    ctx.expect_collision_like_vanilla("client" if walker == "guest" else "", kind)
                    lines[f"{walker} {kind}"] = "as vanilla"
                except GameCrash:
                    raise
                except TestFailure as failure:
                    lines[f"{walker} {kind}"] = str(failure).rsplit(" (", 1)[0]
                    ctx.FAILING = False
        return lines
