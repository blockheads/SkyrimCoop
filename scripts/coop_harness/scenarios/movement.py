"""Scenarios movement for the co-op harness."""
import json
import time
from ..actions.dialogue import frame
from ..actions.magic import reading
from ..checks import Missing, movement
from ..checks.actors import positioned
from ..checks.dialogue import after_frames
from ..checks.inventory import equals
from ..checks.movement import (
    animation_lags as animation_lags, compare_strafe, frame_lengths as frame_lengths, frame_speeds as frame_speeds,
    height_path, jump_reversals as jump_reversals, lateral_at as lateral_at, strafe_path, strafe_stutters as strafe_stutters,
)
from ..common import ON_GROUND
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..utilities import log
from ..objects import AnimTrace


def scenario_furniture_client_player(ctx):
    """Client uses the cooking spit and leaves it; the host's copy must follow both ways."""
    ctx.furniture_roundtrip("client", "", "client's character")


def scenario_sneak_client_player(ctx):
    """Client sneaks and stands up; the host's copy of the client must follow."""
    ctx.sneak_roundtrip("client", "", "client's character")


def scenario_cast_client_player(ctx):
    """Client casts Flames (held) and stops; the host's copy of the client must follow."""
    ctx.cast_roundtrip("client", "", "client's character")


def scenario_quick_sheathe_client_player(ctx):
    """Client raises and at once lowers a spell; the host's copy must end with the hands down."""
    ctx.quick_sheathe("client", "", "client's character")


def scenario_hands_survive_reload_host_player(ctx):
    """Host's hands up/down across hot reloads; the client's respawned copy must match."""
    ctx.hands_survive_reload("", "client", "host's character")


def scenario_other_player_looking_leaves_eye_hidden(ctx):
    """One player sneaks, the other stands and turns to face it: in the sneaker's game the other player's copy is left
    out of the stealth eye (boolFlags kDoNotShowOnStealthMeter, which 41408 skips; docs/re/systems/stealth.md), whatever
    its detection holds, and the eye stays hidden. First both sneak facing each other, nobody else about: each game's
    stealth eye (41408) stays hidden (the 2026-10-31 playtest S6)."""
    try:
        ctx.show("", ctx.other_player)
        ctx.show("client", ctx.other_player)
        ctx.sneak("", True)
        ctx.sneak("client", True)
        wait_frames(ctx, "", "both sneak for 120 frames", 120, 10)
        for game in ("", "client"):
            check(ctx, f"[{game or 'host'}] sneaking eye hidden", meter(ctx, game), movement.hidden_eye)
    finally:
        for game in ("", "client"):
            with cleanup(ctx):
                ctx.sneak(game, False)
    for sneaker, looker in (("", "client"), ("client", "")):
        watched_sneaker(ctx, sneaker, looker)


def wait_frames(ctx, game, description, count, seconds):
    start = frame(ctx, game)
    until(ctx, description, lambda: frame(ctx, game), lambda now: after_frames(now, start, count), seconds)


def meter(ctx, game):
    return reading(ctx, game, "crime", action="stealth_meter")


def watched_sneaker(ctx, sneaker, looker):
    name = sneaker or "host"
    copy = ctx.other_player(ctx.actors_on(sneaker))
    target = ctx.other_player(ctx.actors_on(looker))
    if not copy or not target:
        raise Inconclusive(f"[{name}] no copy of the other player to watch")

    def sightline():
        known = reading(ctx, sneaker, "crime", action="knowledge", actor=copy, target=0x14)
        status = ctx.game(sneaker).read_status(live=True) or {}
        actor = (status.get("actors") or {}).get(str(copy)) or {}
        return dict(high=known.get("high"), excluded=known.get("not_on_meter"), copy=actor.get("actual"),
                    rotation=actor.get("rotation"), player=(status.get("player") or {}).get("position"))

    try:
        ctx.sneak(sneaker, True)
        ctx.sneak(looker, False)
        ctx.face(looker, target)
        seen = until(ctx, f"[{name}] nearby copy in high process faces the sneaker",
                     sightline, movement.watching, 10, setup=True)
        check(ctx, f"[{name}] observer excluded from the stealth eye", seen,
              lambda row: equals(row["excluded"], True, "not_on_meter"))
        check(ctx, f"[{name}] sneaker stays hidden while watched", meter(ctx, sneaker),
              lambda row: movement.hidden_eye(row, watching=True))
    finally:
        with cleanup(ctx):
            ctx.sneak(sneaker, False)


# The locomotion graph's floats: the synced ones (Master_Behavior's) and what the graph damps from them.
LOCOMOTION = ("Direction", "DirectionDamped", "Speed", "SpeedSampled", "SpeedDamped", "TurnDelta")


def scenario_copy_strafes_with_owner(ctx, strafer=""):
    """S10 (the 2026-10-31 playtest, "lagging out when moving side to side"): the strafer's player strafes
    left and right with real keys, slow then quick; the other game's copy follows its path side to side."""
    watcher = "client" if strafer == "" else ""
    copy = ctx.player_copy(watcher)
    if copy is None:
        raise Inconclusive(f"[{watcher or 'host'}] no copy of the other player")
    with AnimTrace(ctx, f"strafe-{strafer or 'host'}", {strafer: {0x14: "owner"}, watcher: {copy: "copy"}}, video=False,
                   floats=LOCOMOTION) as trace:
        for seconds, times in ((0.8, 3), (0.3, 6)):
            for _ in range(times):
                ctx.hold_key(strafer, "d", seconds)
                ctx.hold_key(strafer, "a", seconds)
        wait_frames(ctx, watcher, "the copy has a second to finish", 60, 5)
    try:
        owner, yaw = strafe_path(trace.entries, strafer, "owner")
        theirs, _ = strafe_path(trace.entries, watcher, "copy", yaw)
        result = compare_strafe(owner, theirs)
        row = movement.strafe_summary(trace.entries, owner, theirs, watcher, strafer, yaw, result)
    except Missing as error:
        raise Inconclusive(f"strafe trace {trace.dir}: {error}") from error

    log(f"[{watcher or 'host'}] the copy against its owner: {result}; trace {trace.dir}")
    (trace.dir / "strafe.json").write_text(json.dumps({"owner": owner, "copy": theirs, "result": result,
                                                       "entries": [e for e in trace.entries if e["kind"] == "pos"]}))
    check(ctx, f"[{watcher or 'host'}] steady strafe and timely Direction flips",
          dict(row, trace=str(trace.dir)), movement.strafe)


def scenario_copy_poses_every_frame(ctx, mover=""):
    """The mover's player walks, runs, strafes and runs a curve by real input, in third person, while the other player
    faces its copy: the pose the copy shows moves on with each of its frames, never holding for a frame and then
    jumping two (actor-movement.md, "A copy's pose between its owner's updates")."""
    from .. import smoothness
    result = smoothness.run_course(ctx, mover, AnimTrace)
    measures = result.get("measures") or {}
    log(f"poses: {json.dumps(measures.get('pose'))}; trace {result['trace']}")
    row = {name: (measures.get(name) or {}).get("owner") for name in movement.COURSE}
    check(ctx, "the copy poses on every moving frame", dict(row, pose=measures.get("pose"), trace=result["trace"]),
          movement.poses)


def scenario_copy_jumps_smoothly(ctx, jumper=""):
    """The jumper's player jumps in place three times (real space presses): the other game's copy rises and falls
    with it as a vanilla jump does, never stuttering mid-air (turning back and forth, or lagging off its owner)."""
    watcher = "client" if jumper == "" else ""
    copy = ctx.player_copy(watcher)
    if copy is None:
        raise Inconclusive(f"[{watcher or 'host'}] no copy of the other player")
    ctx.show(watcher, lambda actors: copy)
    rest = check(ctx, "height before jumping", ctx.local_player(jumper).get("position"), positioned, setup=True)[2]
    with AnimTrace(ctx, f"jump-{jumper or 'host'}", {jumper: {0x14: "owner"}, watcher: {copy: "copy"}}, video=False,
                   bools=("bInJumpState",)) as trace:
        for jump in range(1, 4):
            press_jump(ctx, trace, jumper, watcher, rest, jump)

    try:
        owner = height_path(trace.entries, jumper, "owner")
        theirs = height_path(trace.entries, watcher, "copy")
        result = compare_strafe(owner, theirs)
        row = movement.jump_summary(owner, theirs, rest, result)
    except Missing as error:
        raise Inconclusive(f"jump trace {trace.dir}: {error}") from error

    log(f"[{watcher or 'host'}] jump heights and turns: {row}, trace {trace.dir}")
    (trace.dir / "jump.json").write_text(json.dumps({"owner": owner, "copy": theirs, "result": result}))
    check(ctx, f"[{watcher or 'host'}] three smooth jumps", dict(row, trace=str(trace.dir)), movement.jumps)


def press_jump(ctx, trace, jumper, watcher, rest, jump):
    pressed = time.time()
    ctx.hold_key(jumper, "space", 0.1)

    def progress(game, who):
        trace.take()
        row = movement.jump_progress(height_path(trace.entries, game, who), rest, pressed)
        if who == "owner" and row["landed"]:
            row["character_state"] = ctx.local_player(game).get("character_state")
            graph = ctx.game(game).rpc({"cmd": "graph_bool", "actor": 0x14, "names": ["bInJumpState"]}) or {}
            if graph.get("ok") and graph.get("missing") == []:
                row["in_jump"] = (graph.get("values") or {}).get("bInJumpState")
        return row

    until(ctx, f"[{jumper or 'host'}] jump {jump} rises and lands", lambda: progress(jumper, "owner"),
          lambda row: movement.landed(row, ON_GROUND if row["landed"] else None), 5)
    until(ctx, f"[{watcher or 'host'}] copy rises and lands with jump {jump}",
          lambda: progress(watcher, "copy"), movement.landed, 5)
