"""One attempt, whether it starts at the batch baseline, in a scene or in fresh games."""
from contextlib import nullcontext
from dataclasses import asdict, is_dataclass
import json
import time
import traceback

from . import controls
from .common import BOOT_FILE
from .errors import GameCrash, Inconclusive, TestFailure
from .observations import check_lock_orders, fresh_orders, fresh_waits
from .reporting import FlowResult, deployed_hashes
from .utilities import atomic_write, log
from .video import review

STATUS_WAIT = 12


def final_status(ctx, game):
    """A load can occupy the frame thread for longer than one status RPC."""
    if status := game.read_status(live=True):
        return status
    label = game.name or "host"
    pid = ctx.game_process(game.name)

    def answer():
        if ctx.game_exited(game.name, pid):
            raise TestFailure(f"{label} exited before the final status request completed")
        return game.read_status(live=True)

    return ctx.wait_for(f"{label} final status", answer, STATUS_WAIT, _game=game,
                        explain=lambda: f"{label} process {pid} is running but did not answer")


def launch_record(ctx):
    path = ctx.host.control / BOOT_FILE
    return json.loads(path.read_text()) if path.is_file() else {}


def validate_fixture(flow, boot):
    if flow.fixture == "loaded":
        if not boot.get("load_only"):
            raise Inconclusive("start the duo with --load-only --keep-running before this scenario")
        previous = boot.get("scenario")
        if previous and not previous == flow.name == "placed-pickup":
            raise Inconclusive(f"start a fresh duo after {previous}")
        if flow.name != "placed-pickup" and flow.cell and (boot.get("cell") or "").casefold() != flow.cell.casefold():
            raise Inconclusive(f"{flow.name} needs --cell {flow.cell}, launched in {boot.get('cell')}")
    elif boot.get("load_only"):
        raise Inconclusive("a load-only launch has no connected baseline")
    if flow.save and boot.get("save") != flow.save:
        raise Inconclusive(f"{flow.name} requires duo --save {flow.save}, launched with {boot.get('save')}")


def validate_games(ctx, boot):
    for game, pid in boot.get("processes", {}).items():
        if not pid or ctx.game_process(game) != pid:
            raise Inconclusive(f"{game or 'host'} process changed since launch")
    if "dll_sha256" in boot and deployed_hashes(ctx.host.install) != boot["dll_sha256"]:
        raise Inconclusive("deployed DLLs changed since the recorded launch")


def json_value(value):
    if is_dataclass(value):
        return asdict(value)
    if isinstance(value, (set, frozenset)):
        return sorted(value)
    raise TypeError(f"cannot record {type(value).__name__} in a checkpoint")


class Attempt:
    """Keep the first failure in place while still checking both games and all cleanup."""

    def __init__(self, ctx, name, recording):
        self.ctx = ctx
        self.name = name
        self.flow = ctx.registry.launches[name]
        ctx.host_stop = None
        self.recording = recording
        self.folder = ctx.new_run_dir(f"{name}-review" if recording else name)
        self.result = FlowResult(name, 0, [], None, {}, directory=self.folder)
        self.boot = {}
        self.prior_crashes = {game: set(paths) for game, paths in ctx.KNOWN_CRASHES.items()}
        self.known_locks = {}
        self.known_waits = {}
        self.interrupted = None

    def finding(self, phase, error):
        ctx = self.ctx
        if not isinstance(error, TestFailure):
            log("harness error:\n" + "".join(traceback.format_exception(error)[-6:]).rstrip())
        if not self.result.failures:
            self.result.checkpoint = dict(ctx.CURRENT_STEP)
            try:
                ctx.keep_failure(self.name, error)
            except Exception as problem:
                log(f"Evidence capture failed: {problem}")
        self.result.failures.append((phase, error))
        ctx.observe("finding", name=self.name, phase=phase, error=str(error))

    def step(self, phase, action, *args, **kwargs):
        ctx = self.ctx
        ctx.phase = phase
        ctx.observe("phase", name=self.name, phase=phase)
        try:
            return action(*args, **kwargs)
        except KeyboardInterrupt as error:
            if self.interrupted:
                raise
            self.interrupted = error
            self.finding(phase, Inconclusive("interrupted"))
        except Exception as error:
            self.finding(getattr(error, "phase", None) or phase, error)

    def action(self, **options):
        ctx = self.ctx
        start = controls.mark(ctx)
        try:
            return self.step("action", self.flow.run, ctx, **options)
        finally:
            self.result.action_controls = controls.evidence(ctx, start)
            self.cleanup_findings()

    def cleanup_findings(self):
        for error in self.ctx.cleanup_errors:
            if not any(error is original for _, original in self.result.failures):
                self.finding("cleanup", error)

    def crashes(self):
        if reports := self.ctx.collect_crashes(self.prior_crashes, self.folder):
            details = " | ".join(f"{r['game']} crashed: {r['log']}" for r in reports)
            raise GameCrash(details)

    def launch(self):
        ctx = self.ctx
        boot = launch_record(ctx)
        if not boot:
            log("No duo launch record. Revision and pre-launch crash history are unknown.")
            if self.flow.save:
                raise Inconclusive(f"{self.name} requires duo --save {self.flow.save}")
            return
        atomic_write(self.folder / BOOT_FILE, json.dumps(boot, indent=2) + "\n")
        for game, prior in boot.get("prior_crashes", {}).items():
            # A game may have crashed before this command began. A launch death's crash was kept with it.
            kept = {name for death in boot.get("launch_deaths", []) if death.get("game") == (game or "host")
                    for name in death.get("crashes", [])}
            self.prior_crashes[game] = {p for p in self.prior_crashes[game] if p.name in set(prior) | kept}
        self.crashes()
        validate_games(ctx, boot)
        validate_fixture(self.flow, boot)
        self.boot = boot
        self.result.commit = boot.get("revision", "")
        self.result.launch_dirty = boot.get("dirty")

    def inspect(self, games):
        """One lost reply must not hide a measured problem on the other game."""
        ctx = self.ctx
        samples = {game.name: self.step("status", final_status, ctx, game) for game in games}
        live = {instance: row for instance, row in samples.items() if row}
        if live:
            fresh = {instance: fresh_waits(row, self.known_waits.get(instance, {})) for instance, row in live.items()}
            self.step("copies", ctx.check_copy_waits, fresh, self.result.notes)
        for instance, row in live.items():
            self.step("locks", self.locks, instance, row)
        self.step("crashes", self.crashes)
        return samples

    def locks(self, instance, row):
        reports = self.ctx.lock_order_reports({instance: row})
        check_lock_orders(self.ctx, fresh_orders(reports, self.known_locks))

    def save(self, name, rows):
        self.step(name, lambda: atomic_write(self.folder / name, json.dumps(rows, indent=2) + "\n"))

    def execute(self, play, index=0):
        ctx = self.ctx
        log(f"=== {self.name}: {self.flow.doc}\nEvidence: {self.folder}")
        previous, previous_capture = ctx.observe, ctx.STATUS_AT_FAILURE
        self.result.harness_commit, self.result.harness_dirty = ctx.harness_state()
        timeline = (self.folder / "steps.jsonl").open("w", buffering=1, encoding="utf-8")
        ctx.run_dir = self.folder
        ctx.control_start = controls.mark(ctx)
        ctx.STATUS_AT_FAILURE = True
        ctx.FAILING = False
        ctx.cleanup_errors = []
        started, wall_start = time.monotonic(), time.time()
        ctx.CURRENT_STEP.update(description=None, time=wall_start)

        def observe(event, **data):
            # Freeze each sample before the next poll can change its buffers.
            row = dict(t=data.get("requested_us", time.time_ns() // 1000), event=event, **data)
            timeline.write(json.dumps(row, default=json_value) + "\n")
            if event != "sample":
                previous(event, **data)

        marks = {}
        ctx.observe = observe
        try:
            ctx.observe("start", name=self.name, index=index)
            self.step("launch", self.launch)
            if not self.result.failures:
                marks = self.step("log trail", ctx.trail_marks)
                try:
                    with review(ctx, [self.name], self.folder) if self.recording else nullcontext():
                        if not self.result.failures:
                            try:
                                play(self)
                            except Exception as error:
                                self.finding(ctx.phase or "harness", error)
                            self.cleanup_findings()
                except Exception as error:
                    self.finding("recording", error)
            for game in ctx.games:
                self.step("logs", ctx.collect_logs, self.folder, _game=game)
            if self.result.failures and marks:
                ctx.CURRENT_STEP.update(self.result.checkpoint)
                error = self.result.failures[0][1]
                try:
                    summary = ctx.failure_digest(marks, wall_start, getattr(error, "time", time.time()))
                    (self.folder / "trail.txt").write_text(summary)
                    log(summary)
                except Exception as problem:
                    log(f"Failure digest unavailable: {problem}")
        finally:
            ctx.phase = None
            ctx.observe = previous
            ctx.STATUS_AT_FAILURE = previous_capture
            del ctx.run_dir
            timeline.close()

        result = self.result
        result.seconds = time.monotonic() - started
        result.controls = controls.evidence(ctx, ctx.control_start)
        for note in result.notes:
            log(f"note  {note}")
        log(f"=== {self.name} controls — {controls.describe(result.controls)}")
        if self.interrupted:
            ctx.record_flow_history(result)
            raise self.interrupted
        return result
