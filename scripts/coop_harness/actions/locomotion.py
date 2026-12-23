"""A movement course by real input. One player runs it in third person while the other watches its copy."""
import math
import time
from contextlib import contextmanager

from .magic import wait_frames
from .. import smoothness
from ..checks import combat, movement
from ..checks.movement import compare_strafe, height_path, strafe_path
from ..common import INSTANCE, ON_GROUND
from ..errors import Inconclusive, cleanup
from ..evidence import check, observing, until
from ..objects import AnimTrace
from .input import held_key
from .play_verbs import SPRINT_AFTER

STRAFE_HEADING = {"host": 90, "guest": 290}  # Both ways clear from their home spots in QASmoke.
HALL_HEADING = 85  # East along the clear floor from the end of the guest's strafe in QASmoke.
# The synced locomotion floats, and what the graph damps from them.
LOCOMOTION = ("Direction", "DirectionDamped", "Speed", "SpeedSampled", "SpeedDamped", "TurnDelta")


def other_player(who):
    return "host" if who == "guest" else "guest"


def installed_copy(ctx, viewer):
    """The viewer's copy of the other player."""
    copy = ctx.player_copy(viewer)
    if copy is None:
        raise Inconclusive(f"[{viewer}] no copy of the other player")
    return copy


@contextmanager
def movement_course(ctx, mover):
    """Both bodies are drawn throughout: the mover's in third person, its copy before the watcher's camera."""
    watcher = other_player(mover)
    copy = installed_copy(ctx, watcher)
    actors = {INSTANCE[mover]: {0x14: "owner"}, INSTANCE[watcher]: {copy: "copy"}}
    try:
        ctx.player_command(mover, {"cmd": "third_person"})
        ctx.act_start(watcher, {"name": "faces the copy", "turn": {"face": copy, "rate": 720}, "seconds": 120})
        with AnimTrace(ctx, f"course-{mover}", actors, bools=("bInJumpState",), floats=LOCOMOTION) as trace:
            yield MovementCourse(ctx, trace, mover, watcher)
    finally:
        with cleanup(ctx):
            ctx.player_command(watcher, {"cmd": "act_cancel"})
        with cleanup(ctx):
            ctx.player_command(mover, {"cmd": "first_person"})


class MovementCourse:
    def __init__(self, ctx, trace, mover, watcher):
        self.ctx, self.trace, self.mover, self.watcher = ctx, trace, mover, watcher
        self.legs = {}

    @contextmanager
    def leg(self, name):
        start = time.time()
        yield
        self.legs[name] = (start, time.time())

    def _entries(self, leg=None):
        """Both games from that leg on, or from the start, with a second for the copy to finish moving."""
        wait_frames(self.ctx, self.watcher, f"[{self.watcher}] the copy finishes moving", 60, 5)
        self.trace.take()
        return [entry for entry in self.trace.entries if not leg or entry["time"] >= self.legs[leg][0]]

    def jump_three_times(self):
        self.ground = self.ctx.player_rests(self.mover)[2]
        with self.leg("jump"):
            for jump in (1, 2, 3):
                press_jump(self.ctx, self.trace, self.mover, self.ground, jump)

    def strafe(self):
        """Slowly, then quickly. Each way back covers the same ground."""
        self.ctx.console_on(self.mover, f"player.setangle z {STRAFE_HEADING[self.mover]}")
        with self.leg("strafe"):
            for seconds, times in ((0.8, 3), (0.3, 6)):
                for _ in range(times):
                    self.ctx.hold_key(self.mover, "d", seconds)
                    self.ctx.hold_key(self.mover, "a", seconds)

    def walk(self):
        self.ctx.console_on(self.mover, f"player.setangle z {HALL_HEADING}")
        with self.leg("walk"):
            self.ctx.hold_key(self.mover, "shift+w", 2.5)

    def run(self):
        with self.leg("run"):
            self.ctx.hold_key(self.mover, "w", 2.5)

    def sprint_back(self):
        """Back down the same lane. The watcher can finish its strafe well to one side of it."""
        ctx, mover = self.ctx, self.mover
        ctx.console_on(mover, f"player.setangle z {HALL_HEADING + 180}")
        start = ctx.player_rests(mover)
        # Send both on the same keyboard. Separate input dispatches lose Forward when Alt goes down.
        with self.leg("sprint"), held_key(ctx, mover, "w"):
            until(ctx, f"[{mover}] running before Sprint", lambda: ctx.my_position(mover),
                  lambda at: combat.moved(at, start, SPRINT_AFTER), 3, setup=True)
            with held_key(ctx, mover, "Alt_L"):
                wait_frames(ctx, mover, f"[{mover}] sprints for 90 frames", 90, 10)

    def curve(self):
        yaw = math.degrees(self.ctx.local_player(self.mover)["rotation"][2])
        with self.leg("curve"):
            self.ctx.act(self.mover, {"name": "runs in a curve", "ready": ["takes_input"], "buttons": ["forward"],
                                      "turn": {"yaw": (yaw + 170) % 360, "rate": 90}, "seconds": 3}, expect=None)

    def expect_smooth_jumps(self):
        """The copy rises and falls as its owner does, and never turns back in mid-air."""
        entries = self._entries("jump")
        with observing(f"jump trace {self.trace.dir}"):
            owner = height_path(entries, INSTANCE[self.mover], "owner")
            copy = height_path(entries, INSTANCE[self.watcher], "copy")
            row = movement.jump_summary(owner, copy, self.ground, compare_strafe(owner, copy))
        self._judge("three smooth jumps", row, movement.jumps)

    def expect_strafe_in_step(self):
        """The copy keeps its owner's speed, and its legs change sides when its body does."""
        entries = self._entries("strafe")
        with observing(f"strafe trace {self.trace.dir}"):
            owner, yaw = strafe_path(entries, INSTANCE[self.mover], "owner")
            copy, _ = strafe_path(entries, INSTANCE[self.watcher], "copy", yaw)
            row = movement.strafe_summary(entries, owner, copy, INSTANCE[self.watcher], INSTANCE[self.mover], yaw,
                                          compare_strafe(owner, copy))
        self._judge("steady strafe and timely Direction flips", row, movement.strafe)

    def expect_pose_moves_every_frame(self):
        """Over the whole course, the copy's feet never hold for a frame and then jump two."""
        entries = self._entries()
        owner = smoothness.frame_speeds(smoothness.series(entries, INSTANCE[self.mover], "owner"))
        legs = {name: smoothness.roughness(owner, *span) for name, span in self.legs.items() if name != "jump"}
        pose = smoothness.pose_steps(smoothness.frames(entries, INSTANCE[self.watcher], "copy"))
        self._judge("the copy poses on every moving frame", dict(legs=legs, copy=pose), movement.poses)

    def _judge(self, label, row, problems):
        check(self.ctx, f"[{self.watcher}] {label}", dict(row, trace=str(self.trace.dir)), problems)


def press_jump(ctx, trace, jumper, rest, jump):
    """One Space press, followed up and back down on both games."""
    watcher = other_player(jumper)
    pressed = time.time()
    ctx.hold_key(jumper, "space", 0.1)

    def progress(viewer, who):
        trace.take()
        return movement.jump_progress(height_path(trace.entries, INSTANCE[viewer], who), rest, pressed)

    def jumper_lands():
        row = progress(jumper, "owner")
        if row["landed"]:
            row["character_state"] = ctx.local_player(jumper).get("character_state")
            graph = ctx.game(jumper).rpc({"cmd": "graph_bool", "actor": 0x14, "names": ["bInJumpState"]}) or {}
            if graph.get("ok") and graph.get("missing") == []:
                row["in_jump"] = (graph.get("values") or {}).get("bInJumpState")
        return row

    until(ctx, f"[{jumper}] jump {jump} rises and lands", jumper_lands,
          lambda row: movement.landed(row, ON_GROUND if row["landed"] else None), 5)
    until(ctx, f"[{watcher}] copy rises and lands with jump {jump}", lambda: progress(watcher, "copy"),
          movement.landed, 5)


def measure_smoothness(ctx, mover):
    """Walk, run, strafe and a running curve. The copy's measures in each, and what the games sent meanwhile."""
    def wire():
        return {who: smoothness.wire_sample(ctx, game) for who, game in INSTANCE.items()}

    with movement_course(ctx, mover) as course:
        before = wire()
        with course.leg("walk"):
            ctx.hold_key(mover, "shift+w", 2.5)
        course.run()
        with course.leg("strafe"):
            for key in ("d", "a", "d", "a"):
                ctx.hold_key(mover, key, 0.6)
        course.curve()
        wait_frames(ctx, course.watcher, "the copy has a second to finish", 30, 5)
        after = wire()
    segments = [(name, *span) for name, span in course.legs.items()]
    return {"trace": str(course.trace.dir),
            "measures": smoothness.measure(course.trace.entries, INSTANCE[mover], INSTANCE[course.watcher], segments),
            "wire": {who: {**smoothness.message_bytes(before[who], after[who]),
                           "on the wire": smoothness.wire_rate(before[who], after[who])} for who in INSTANCE}}
