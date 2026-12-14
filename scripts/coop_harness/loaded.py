"""A fresh pair has no actor fixture, baseline save or graph monitor to restore."""
import json
import time
import traceback
from contextlib import nullcontext

from . import controls
from .common import BOOT_FILE
from .errors import Inconclusive, TestFailure
from .observations import check_lock_orders
from .reporting import FlowResult, deployed_hashes
from .utilities import atomic_write, log
from .video import review

STATUS_WAIT = 12


def check_crashes(ctx, before):
    # The periodic check may have already reported one crash. Keep both games' files.
    if reports := ctx.collect_crashes(before, ctx.run_dir):
        raise ctx.failure(" | ".join(f"{r['game']} crashed: {r['log']}" for r in reports))


def load_launch(ctx, name, before):
    path = ctx.host.control / BOOT_FILE
    if not path.is_file():
        log("No duo launch record. Revision and pre-launch crash history are unknown.")
        return {}
    boot = json.loads(path.read_text())
    atomic_write(ctx.run_dir / BOOT_FILE, json.dumps(boot, indent=2) + "\n")
    for instance, prior in boot.get("prior_crashes", {}).items():
        # The scenario process starts later than the games. Only pre-launch crashes are old.
        before[instance] = {p for p in before[instance] if p.name in prior}
    check_crashes(ctx, before)
    for instance, pid in boot.get("processes", {}).items():
        if ctx.game_process(instance) != pid:
            raise Inconclusive(f"{instance or 'host'} process changed since launch")
    if "dll_sha256" in boot and deployed_hashes(ctx.host.install) != boot["dll_sha256"]:
        raise Inconclusive("deployed DLLs changed since the recorded launch")
    if not boot.get("load_only"):
        raise Inconclusive("start the duo with --load-only --keep-running before this scenario")
    previous = boot.get("scenario")
    if previous and not previous == name == "placed-pickup":
        raise Inconclusive(f"start a fresh duo after {previous}")
    cell = ctx.registry[name].cell
    if name != "placed-pickup" and cell and (boot.get("cell") or "").casefold() != cell.casefold():
        raise Inconclusive(f"{name} needs --cell {cell}, launched in {boot.get('cell')}")
    return boot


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


def run_loaded(ctx, name, options, quitter, recording):
    from .scenarios import visit_quit

    flow = ctx.registry[name]
    ctx.run_dir = folder = ctx.new_run_dir("review" if recording else name)
    log(f"=== {name}: {flow.doc}\nEvidence: {folder}")
    result = FlowResult(name, 0, [], None, {})
    previous_capture = ctx.STATUS_AT_FAILURE
    ctx.STATUS_AT_FAILURE = True
    ctx.FAILING = False
    ctx.cleanup_errors = []
    started, wall_start = time.monotonic(), time.time()
    ctx.CURRENT_STEP.update(description=None, time=wall_start)
    boot = {}
    marks = {}
    prior_crashes = {name: set(paths) for name, paths in ctx.KNOWN_CRASHES.items()}

    def finding(phase, error):
        if not isinstance(error, TestFailure):
            log("harness error:\n" + "".join(traceback.format_exception(error)[-6:]).rstrip())
        if not result.failures:
            result.checkpoint = dict(ctx.CURRENT_STEP)
            try:
                ctx.keep_failure(name, error, directory=folder)
            except Exception as problem:
                log(f"Evidence capture failed: {problem}")
        result.failures.append((phase, error))
        ctx.observe("finding", name=name, phase=phase, error=str(error))

    def step(phase, action, *args, **kwargs):
        ctx.phase = phase
        ctx.observe("phase", name=name, phase=phase)
        try:
            return action(*args, **kwargs)
        except Exception as error:
            finding(phase, error)

    def inspect(games):
        # One missing sample must not hide a measured problem on the other game.
        samples = {game.name: step("status", final_status, ctx, game) for game in games}
        live = {instance: sample for instance, sample in samples.items() if sample}
        if live:
            step("copies", ctx.check_copy_waits, live)
        for instance, sample in live.items():
            step("locks", inspect_locks, instance, sample)
        step("crashes", check_crashes, ctx, prior_crashes)
        return samples

    def inspect_locks(instance, sample):
        # A loaded launch owns the startup reports too.
        check_lock_orders(ctx, ctx.lock_order_reports({instance: sample}).values())

    def start():
        # Consume a fresh launch only when recording and preconditions have succeeded.
        if boot:
            atomic_write(ctx.host.control / BOOT_FILE, json.dumps(dict(boot, scenario=name), indent=2) + "\n")
        return flow.run(ctx, **options)

    try:
        ctx.observe("start", name=name, index=0)
        boot = step("launch", load_launch, ctx, name, prior_crashes) or {}
        if not result.failures:
            marks = step("log trail", ctx.trail_marks)
            try:
                with review(ctx, [name], folder) if recording else nullcontext():
                    if not result.failures:
                        entered = step("action", start)
                    for error in ctx.cleanup_errors:
                        if not any(error is original for _, original in result.failures):
                            finding("cleanup", error)
                    final = inspect(ctx.games)
                    if quitter and not result.failures:
                        step("quit", visit_quit.run, ctx, quitter, entered)
                        final.update(inspect([game for game in ctx.games if game is not ctx.game(quitter)]))
                    step("status file", atomic_write, folder / "final.json", json.dumps(final, indent=2) + "\n")
            except Exception as error:
                finding("recording", error)
        # Keep shutdown lines from the quitter and both logs even if recording could not start.
        for game in ctx.games:
            step("logs", ctx.collect_logs, folder, _game=game)
        if result.failures and marks:
            error = result.failures[0][1]
            try:
                summary = ctx.failure_digest(marks, wall_start, getattr(error, "time", time.time()))
                (folder / "trail.txt").write_text(summary)
            except Exception as problem:
                log(f"Failure digest unavailable: {problem}")
    finally:
        ctx.phase = None
        ctx.STATUS_AT_FAILURE = previous_capture
        del ctx.run_dir

    result.seconds = time.monotonic() - started
    result.controls = controls.evidence(ctx, ctx.control_start)
    ctx.record_flow_history(result, commit=boot.get("revision", ""), directory=folder)
    ctx.observe("result", name=name, seconds=result.seconds, result=result.text, controls=result.controls)
    log(f"=== {name} controls — {controls.describe(result.controls)}")
    log(f"=== {name}: {result.text} ({result.seconds:.1f}s)")
    if result.failures:
        kind = TestFailure if result.verdict == "FAIL" else Inconclusive
        raise kind(" | ".join(f"{phase}: {error}" for phase, error in result.failures)) from result.failures[0][1]
