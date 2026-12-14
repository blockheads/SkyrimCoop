"""Record both games around one press. The live waits and the evidence have different lifetimes."""
import json
import time
from contextlib import ExitStack, contextmanager

from ..checks.riders import rider_motion
from ..checks.mounts import PLAYERS
from ..objects import AnimTrace
from ..utilities import log


class RideCapture:
    """One reader for each native buffer. Each read consumes its rows."""

    def __init__(self, ctx):
        self.ctx = ctx
        self.rows = {who: [] for who in PLAYERS}
        self.gaps = []
        self.last_drain = time.monotonic()
        self.pressed = None

    def start(self, cleanup, who, actors):
        cleanup.callback(self.read, who, stop=True)
        self.ctx.player_command(who, {"cmd": "body_trace", "refs": list(actors)})

    def read(self, who, *, stop=False):
        try:
            reply = self.ctx.game(who).rpc({"cmd": "body_trace", "stop": stop}, timeout=10) or {}
            if not reply.get("ok") or reply.get("dropped") != 0:
                self.gaps.append(f"[{who}] body trace: {reply.get('error', 'missing or dropped samples')}")
            for row in reply["entries"]:
                # Discard the Havok part arrays. Keep the original time, pose and actor identity.
                self.rows[who].append({k: v for k, v in row.items() if k != "bodies"})
        except Exception as error:
            self.gaps.append(f"[{who}] body trace read failed: {error}")

    def drain_if_due(self):
        # One frame can contain many parts. A stalled exit can exhaust the shared 32,768 part budget.
        if time.monotonic() - self.last_drain >= 2:
            for who in PLAYERS:
                self.read(who)
            self.last_drain = time.monotonic()


def save_transition(ride, section, before, players, boarding, capture, animation):
    events = {who: [e for e in animation.entries if e["game"] == ride.ctx.game(who).name] for who in PLAYERS}
    folder = animation.dir
    pressed = capture.pressed
    evidence = dict(section=section, pressed_us=pressed, before=before, last=ride.last,
                    frames=capture.rows, gaps=capture.gaps)
    if boarding:
        evidence.update(boarding=boarding, riders=players)
    else:
        evidence.update(departing=players)
    (folder / ("entry.json" if boarding else "exit.json")).write_text(json.dumps(evidence) + "\n")
    if pressed is None:
        log(f"{section} interrupted before E completed")
        return
    report = rider_motion(before, players, capture.rows, events, pressed, boarding=boarding)
    report.missing.extend(capture.gaps)
    for who, (process, path, start) in animation.captures.items():
        if process.returncode or start is None or not path.is_file():
            report.missing.append(f"[{who or 'host'}] video unavailable")
        else:
            report.notes.append(f"[{who or 'host'}] E requested at {pressed / 1e6 - start:.3f}s in {path.name}")
    (folder / "findings.json").write_text(json.dumps(vars(report), indent=2) + "\n")
    for line in report.notes:
        log(f"{section} {line}")
    for group, findings in (("FAIL", report.failures), ("INCONCLUSIVE", report.missing)):
        for line in findings:
            log(f"{section} {group} {line}")
            ride.findings.append(f"{section} {group} {line}")


@contextmanager
def watch_ride(ride, section, *players, boarding=None):
    if ride.recording:
        raise ride.ctx.failure("Cannot share a live rider body trace")
    ctx, before = ride.ctx, ride.last
    actors = {}
    for screen, row in before.items():
        riders = {row["riders"][PLAYERS[player]]["form"]: player for player in players}
        actors[ctx.game(screen).name] = {**riders, row["horse"]["form"]: "horse"}

    capture = RideCapture(ctx)
    animation = AnimTrace(ctx, section, actors, video=False)
    try:
        with animation, ExitStack() as cleanup:
            for who, row in before.items():
                forms = [row["riders"][PLAYERS[player]]["form"] for player in players]
                capture.start(cleanup, who, forms)
            for who in PLAYERS:
                ctx.held_a_frame(who)
            ride.recording = capture
            yield capture
    finally:
        active = ride.recording is capture
        ride.recording = None
        if active:
            try:
                save_transition(ride, section, before, players, boarding, capture, animation)
            except Exception as error:
                # Keep the live failure (or interruption) and surface a second failure to collect evidence.
                message = f"{section} INCONCLUSIVE ride evidence: {error}"
                ride.findings.append(message)
                log(message)
