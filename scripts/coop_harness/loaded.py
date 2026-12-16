"""A fresh pair has no actor fixture, baseline save or graph monitor to restore."""
import json

from .attempt import Attempt
from .common import BOOT_FILE
from .errors import Inconclusive, TestFailure
from .utilities import atomic_write, log


def loaded_result(ctx, name, options, quitter, recording):
    from .actions import visit_quit

    def play(run):
        # Consume a fresh launch only after recording and preconditions have succeeded.
        if run.boot:
            path = ctx.host.control / BOOT_FILE
            run.step("launch", atomic_write, path, json.dumps(dict(run.boot, scenario=name), indent=2) + "\n")
            if run.result.failures:
                return
        entered = run.action(**options)
        final = run.inspect(ctx.games)
        if quitter and not run.result.failures:
            run.step("quit", visit_quit.run, ctx, quitter, entered)
            final.update(run.inspect([game for game in ctx.games if game is not ctx.game(quitter)]))
        run.save("final.json", final)

    return Attempt(ctx, name, recording).execute(play)


def run_loaded(ctx, name, options, quitter, recording):
    result = loaded_result(ctx, name, options, quitter, recording)
    ctx.record_flow_history(result)
    ctx.observe("result", name=name, seconds=result.seconds, result=result.text, controls=result.controls)
    log(f"=== {name}: {result.text} ({result.seconds:.1f}s)")
    if result.failures:
        kind = TestFailure if result.verdict == "FAIL" else Inconclusive
        raise kind(" | ".join(f"{phase}: {error}" for phase, error in result.failures)) from result.failures[0][1]
