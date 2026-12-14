"""Record both games around one press. The live waits and the evidence have different lifetimes."""
import json
import time
from contextlib import ExitStack, contextmanager, nullcontext

from ..checks.riders import RideReport, rider_motion
from ..checks.terrain import bank_motion
from ..checks.mounts import PLAYERS
from ..checks.rides import smooth_riders
from ..errors import GameCrash, Inconclusive, TestFailure
from ..evidence import sample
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
    write_report(ride, section, folder, report)


def write_report(ride, section, folder, report):
    (folder / "findings.json").write_text(json.dumps(vars(report), indent=2) + "\n")
    for line in report.notes:
        log(f"{section} {line}")
    for group, findings, target in (("FAIL", report.failures, ride.failures),
                                    ("INCONCLUSIVE", report.missing, ride.missing)):
        for line in findings:
            log(f"{section} {group} {line}")
            target.append(f"{section} {group} {line}")


def watch_drive(ride, driver):
    if not ride.bank and not vars(ride.ctx).get("review_dir"):
        return nullcontext()
    return watch_ride(ride, "W1-host" if driver == "host" else "W2-guest", driver=driver)


def save_drive(ride, section, driver, before, capture, folder):
    """Keep the controller and the drawn horse through the stop, even if they never agree."""
    path = folder / "drive.json"
    path.write_text(json.dumps(dict(driver=driver, subject=ride.subject, before=before, last=ride.last,
                                   frames=capture.rows, gaps=capture.gaps)) + "\n")
    report = bank_motion(driver, ride.subject, before, capture.rows) if ride.bank else RideReport()
    report.missing.extend(capture.gaps)
    write_report(ride, section, folder, report)
    for who, row in ride.last.items():
        # Terrain rays skip actors. The central column is the ground under the horse's root.
        game = ride.ctx.game(who)
        floor = ride.ctx.terrain_scan(game.name, at=row["horse"]["position"], radius=100, cell=25,
                                      up=200, down=300, seconds=3)
        (folder / f"{who}-terrain.json").write_text(json.dumps(floor) + "\n")


@contextmanager
def watch_ride(ride, section, *players, boarding=None, driver=None):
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
                capture.start(cleanup, who, forms or [row["horse"]["form"]])
            for who in PLAYERS:
                ctx.held_a_frame(who)
            ride.recording = capture
            yield capture
    finally:
        active = ride.recording is capture
        ride.recording = None
        if active:
            try:
                if players:
                    save_transition(ride, section, before, players, boarding, capture, animation)
                else:
                    save_drive(ride, section, driver, before, capture, animation.dir)
            except Exception as error:
                # Keep the live failure (or interruption) and surface a second failure to collect evidence.
                message = f"{section} INCONCLUSIVE ride evidence: {error}"
                ride.missing.append(message)
                log(message)


def start_riders(ctx, rows):
    """The recording has separate start and judge verbs. Keep one owner for the two draining buffers."""
    if vars(ctx).get("_rider_watch"):
        raise Inconclusive("rider recording already open")
    forms = {who: [0x14, rows[who]["copy"]["form"]] for who in PLAYERS}
    actors = {ctx.game(who).name: dict(zip(ids, ("player", "copy"))) for who, ids in forms.items()}
    capture = RideCapture(ctx)
    with ExitStack() as stack:
        capture.animation = stack.enter_context(AnimTrace(ctx, "riders", actors, video=False))
        capture.forms = forms
        for who in PLAYERS:
            capture.start(stack, who, forms[who])
        capture.stack = stack.pop_all()
        ctx._rider_watch = capture


def stop_riders(ctx):
    """Drain each buffer once even if the other game stopped answering."""
    capture = vars(ctx).pop("_rider_watch", None)
    if not capture:
        return None
    animation = capture.animation
    try:
        capture.stack.close()
    except GameCrash:
        raise
    except (TestFailure, OSError) as error:
        capture.gaps.append(f"animation trace: {error}")
    events = {who: [e for e in animation.entries if e["game"] == ctx.game(who).name] for who in PLAYERS}
    path = animation.dir / "riders.json"
    try:
        path.write_text(json.dumps(dict(forms=capture.forms, bodies=capture.rows, gaps=capture.gaps)) + "\n")
    except OSError as error:
        capture.gaps.append(f"cannot save {path}: {error}")
    return capture, events, path


def judge_riders(ctx, step, most, snap, forbid, pop):
    recording = stop_riders(ctx)
    if recording is None:
        raise Inconclusive(f"{step}: watch_riders did not start")
    capture, events, path = recording
    report = smooth_riders(capture.forms, capture.rows, events, most, snap, forbid, pop)
    report.missing.extend(capture.gaps)
    for note in report.notes:
        log(note)
    row = dict(trace=str(path), most=most, snap=snap, forbid=list(forbid), pop=pop,
               bodies={who: len(frames) for who, frames in capture.rows.items()}, notes=report.notes)
    sample(ctx, step, row, report.failures, gaps=report.missing)
    if report.failures:
        raise ctx.failure(f"{step}: " + " | ".join(report.failures + report.missing))
    if report.missing:
        raise Inconclusive(f"{step}: " + " | ".join(report.missing))
