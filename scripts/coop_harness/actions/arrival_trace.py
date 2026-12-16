"""Every frame of the host's player while the guest arrives on its spot."""
import json
import math
import time
from contextlib import contextmanager

from ..checks import Missing, join
from ..checks.session import field
from ..common import TRACES
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until


@contextmanager
def watched_host(ctx):
    """Trace the host from before the join. The frames stay on disk, even after a failed one."""
    host = WatchedHost(ctx)
    try:
        host.start()
        yield host
    finally:
        with cleanup(ctx):
            host.drain(stop=True)
        with cleanup(ctx):
            host.save()


class WatchedHost:
    def __init__(self, ctx):
        self.ctx = ctx
        self.path = TRACES / f"{time.strftime('%Y%m%d-%H%M%S')}-guest-arrival" / "bodies.json"
        self.frames = []
        self.trace = dict(path=str(self.path), count=0, dropped=0, unreadable=0, first=None, last=None)
        self.at = check(ctx, "host position before arrival", self._position(),
                        lambda pos: [] if join.point(pos) else ["no position"], setup=True)
        _, self.mark = ctx.log_trail("", 1 << 62)

    def _position(self):
        return (self.ctx.player_snapshot("").get("placement") or {}).get("position")

    def start(self):
        started = self.ctx.host.rpc({"cmd": "body_trace", "refs": [0x14]})
        if not started or started.get("ok") is not True:
            raise Inconclusive("[host] the body trace did not start")

    def drain(self, **request):
        """Every call drains the queue, including the one that adds the copy to the watch."""
        trace = self.trace
        reply = self.ctx.host.rpc(dict(cmd="body_trace", **request), timeout=10)
        if not reply or not isinstance(reply.get("entries"), list):
            trace["unreadable"] += 1
            return None
        dropped = reply.get("dropped")
        if type(dropped) is int and dropped >= 0:
            trace["dropped"] += dropped
        else:
            trace["unreadable"] += 1
        if reply.get("ok") is not True:
            trace["unreadable"] += 1
        self.frames.extend(reply["entries"])
        for frame in reply["entries"]:
            self._count(frame)
        return dict(trace)

    def _count(self, frame):
        trace = self.trace
        if not isinstance(frame, dict) or type(frame.get("id")) is not int:
            trace["unreadable"] += 1
            return
        if frame["id"] != 0x14:
            return
        try:
            stamp = field(frame, "t", int) / 1e6
            place = join.point(frame.get("position"))
        except Missing:
            trace["unreadable"] += 1
            return
        trace["count"] += 1
        gap = math.dist(self.at[:2], place[:2])
        if gap > trace.get("furthest", 0):
            trace.update(furthest=gap, at=stamp, position=place)
        trace["first"] = trace["first"] or stamp
        trace["last"] = stamp

    def save(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self.path.write_text(json.dumps(self.frames))

    def expect_not_pushed(self):
        """The host stays put from before the join until two seconds after it."""
        ctx = self.ctx
        if copy := ctx.player_copy(""):
            self.drain(refs=[copy])
        self.trace["arrival"] = time.time()
        try:
            until(ctx, "[host] its frames cover 2 s after the arrival", self.drain,
                  lambda row: [] if field(row, "last") > row["arrival"] + 2 else ["waiting for host frames"], 10,
                  setup=True)
        except Inconclusive as error:
            # Still compare the endpoints. A known displacement wins over an incomplete trace.
            self.trace["gap"] = str(error)
        row = dict(self.trace, start=self.at, end=self._position())
        label = "[host] stays in place during arrival"
        try:
            issues = join.host_movement(row)
        except Missing as error:
            sample(ctx, label, row, gap=str(error))
            raise Inconclusive(f"{label}: {error}") from error
        sample(ctx, label, row, issues)
        if issues:
            detail = f"frames at {self.path}"
            with cleanup(ctx):
                detail = self._movement(row)
            raise ctx.failure(f"{label}: {' | '.join(issues)}. {detail}")
        check(ctx, "[host] complete arrival trace", self.trace, join.trace_problems)

    def _movement(self, row):
        host = [f for f in self.frames if isinstance(f, dict) and f.get("id") == 0x14 and f.get("position")]
        if not host:
            return f"no host frames in {self.path}"
        moves = [(b["t"] / 1e6, gap) for a, b in zip(host, host[1:])
                 if (gap := math.dist(a["position"], b["position"])) > 0.1]
        first = moves[0][0] if moves else row["last"]
        lines, _ = self.ctx.log_trail("", self.mark)
        around = [f"{line['time_ms'] / 1000 - first:+.2f}s {line['text']}" for line in lines
                  if abs(line["time_ms"] / 1000 - first) < 1.5]
        return (f"{len(host)} frames from {host[0]['position']} to {host[-1]['position']}, {len(moves)} moved, "
                f"first at {time.strftime('%H:%M:%S', time.localtime(first))} "
                f"({', '.join(f'{d:.1f}' for _, d in moves[:8])} units), host log: "
                + " | ".join(around[-25:]) + f" (frames: {self.path})")

    def expect_guest_on_spot(self):
        """The guest comes to rest where the host stands, not beside it."""
        ctx = self.ctx
        guest = ctx.wait_for("[guest] comes to rest after arriving",
                             ctx.comes_to_rest(lambda: ctx.my_position("client"), still=1), 10)
        check(ctx, "the guest stands on the host's spot", dict(host=ctx.my_position(""), guest=guest), join.shared_spot)
