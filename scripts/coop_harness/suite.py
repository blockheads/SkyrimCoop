"""Select complete scenarios, run their required launches and keep a single history verdict."""
import argparse
from collections import Counter
from contextlib import redirect_stderr, redirect_stdout
import json
import random
import time
import traceback
import unittest

from .common import BOOT_TIMEOUT, CLIENT_USER, HOME_CELL, WORLD_TIMEOUT
from .errors import Inconclusive, TestFailure
from .loaded import loaded_result
from .reporting import FlowResult
from .save_folders import launch_saves
from .utilities import atomic_write


def add_commands(commands):
    listing = commands.add_parser("list", help="show scenarios and their fixtures")
    run = commands.add_parser("run", help="launch and release the duo for complete scenarios")
    for command in (listing, run):
        command.add_argument("--tag", help="feature or comma-separated tags")
    run.add_argument("names", nargs="*")
    mode = run.add_mutually_exclusive_group()
    mode.add_argument("--dry-run", action="store_true", help="show every required launch")
    mode.add_argument("--offline", action="store_true", help="run associated Python tests without Skyrim")
    run.add_argument("--shuffle", action="store_true")
    run.add_argument("--seed", type=int)
    run.add_argument("--repeat", type=int, default=1)


def select(registry, names, tag):
    tags = set(tag.split(",")) if tag is not None else set()
    features = {flow.feature for flow in registry.values()}
    known = set().union(*(flow.tags for flow in registry.values())) | features
    if unknown := tags - (known - {""}):
        raise TestFailure(f"unknown tags: {sorted(unknown)}")
    if unknown := set(names) - registry.keys():
        raise TestFailure(f"unknown scenarios: {sorted(unknown)}")
    selected = []
    for name in dict.fromkeys(names or registry):
        flow = registry[name]
        if not tags or flow.feature in tags or not (tags - features).isdisjoint(flow.tags):
            selected.append(flow)
    if not selected:
        raise TestFailure("No matching scenarios")
    return selected


def offline(flows):
    modules = sorted({test for flow in flows for test in flow.tests})
    if missing := [flow.name for flow in flows if not flow.tests]:
        raise TestFailure(f"missing offline tests for {missing}")
    suite = unittest.TestSuite()
    for module in modules:
        tests = unittest.defaultTestLoader.loadTestsFromName(f"coop_harness.{module}")
        if not tests.countTestCases():
            raise TestFailure(f"no tests in {module}")
        suite.addTests(tests)
    if not unittest.TextTestRunner(verbosity=0, buffer=True).run(suite).wasSuccessful():
        raise SystemExit(1)


def launch_args(flow, folder):
    return argparse.Namespace(command="run", load_only=flow.fixture == "loaded", cell=flow.cell or HOME_CELL,
                              save=flow.save or None, keep_running=True, plugins="", npc="000A2C8E",
                              level=None, boot_timeout=BOOT_TIMEOUT, world_timeout=WORLD_TIMEOUT,
                              seconds=30, visible=False, run_dir=folder)


def launch(ctx, flow, folder):
    """Let other checkouts take their turn between fresh pairs, even within one scenario."""
    if "two-accounts" in flow.tags and not CLIENT_USER:
        error = Inconclusive("this scenario needs a second Steam account (COOP_CLIENT_USER)")
        return FlowResult(flow.name, 0, [("setup", error)], None, {}, directory=folder)
    args = launch_args(flow, folder)
    ctx.hold_duo_for(args)
    try:
        if (lock := ctx.duo_lock()) and lock.role != "holder":
            raise Inconclusive("another command in this checkout owns the duo")
        if ctx.duo_games_running():
            raise Inconclusive("a pair is already running in this checkout")
        result = None
        try:
            with launch_saves(ctx, flow.name):
                result = play(ctx, flow, args)
        except Exception as error:
            if result is None:
                return FlowResult(flow.name, 0, [("setup", error)], None, {}, directory=folder)
            result.failures.append(("cleanup", error))
            traceback.print_exc()
        return result
    finally:
        ctx.duo_finish()


def play(ctx, flow, args):
    """Only the owner of a fresh launch may stop its games."""
    folder = args.run_dir
    result = FlowResult(flow.name, 0, [], None, {}, directory=folder)
    phase = "launch"
    started = time.monotonic()
    deaths = len(ctx.launch_deaths)
    try:
        ctx.command_duo(args)
        if flow.fixture == "loaded":
            phase = "action"
            result = loaded_result(ctx, flow.name, {}, None, False)
        else:
            phase = "baseline"
            baseline = ctx.prepare_baseline(argparse.Namespace(no_restart=True), [flow.name])
            phase = "action"
            result = ctx.run_flow(flow.name, baseline)
    except Exception as error:
        result.failures.append((phase, error))
        traceback.print_exc()
    finally:
        try:
            ctx.stop_duo()
            if ctx.duo_games_running():
                raise RuntimeError("Skyrim did not exit")
        except Exception as error:
            result.failures.append(("shutdown", error))
            traceback.print_exc()
        result.seconds = time.monotonic() - started
        result.launch_deaths = ctx.launch_deaths[deaths:]
    return result


def combine(name, results, folder):
    """A partial pass, a dirty launch or a revision change cannot earn gate credit."""
    total = FlowResult(name, sum(r.seconds for r in results), [], None, {}, directory=folder)
    first = results[0]
    if all((r.commit, r.harness_commit) == (first.commit, first.harness_commit) for r in results):
        total.commit, total.harness_commit = first.commit, first.harness_commit
    total.launch_dirty = any(r.launch_dirty is not False for r in results)
    total.harness_dirty = any(r.harness_dirty is not False for r in results)
    total.restored = all(r.restored is not False for r in results)
    total.launch_deaths = [death for result in results for death in result.launch_deaths]
    for result in results:
        total.failures.extend(result.failures)
        total.rounds.append(dict(name=result.name, verdict=result.verdict, status=result.status, seconds=result.seconds,
                                 result=result.text, evidence=str(result.directory),
                                 controls=result.controls, action_controls=result.action_controls))
    return total


def report(result):
    print(f"{result.status:12} {result.name}  {result.seconds:.1f}s")
    for death in result.launch_deaths:
        print(f"    relaunched  {death['time']} {death['game']} died in Wine's start-up: {death['signature']} "
              f"(logs {death['logs']})")
    if result.failures:
        for phase, error in result.failures:
            print(f"    {phase}  {error}")
        print(f"    Evidence  {result.directory}")


def run_one(ctx, flow, seed):
    folder = ctx.new_run_dir(flow.name + "-suite")
    results = []
    for part in ctx.registry.required_launches(flow):
        print(f"Starting {part.name} ({part.fixture})", flush=True)
        boot = folder / part.name
        boot.mkdir()
        with (boot / "run.log").open("w", buffering=1) as log, redirect_stdout(log), redirect_stderr(log):
            result = launch(ctx, part, boot)
        if flow.rounds:
            report(result)
            atomic_write(result.directory / "result.json", json.dumps(
                dict(name=part.name, verdict=result.verdict, status=result.status, result=result.text, seconds=result.seconds,
                     controls=result.controls, action_controls=result.action_controls,
                     launch_deaths=result.launch_deaths), indent=2) + "\n")
        results.append(result)
        if result.shutdown_failed:
            break
    total = combine(flow.name, results, folder) if flow.rounds else results[0]
    ctx.record_flow_history(total, shuffled=seed is not None, seed=seed)
    report(total)
    return total


def execute(ctx, args):
    names = getattr(args, "names", ())
    if args.command == "run" and not names and not args.tag:
        raise TestFailure("choose a scenario or --tag")
    flows = select(ctx.registry, names, args.tag)
    if args.command == "list":
        for flow in flows:
            print(f"{flow.name:44} {flow.fixture:12} {' '.join(flow.doc.split())}")
        return
    if args.repeat < 1 or (args.seed is not None and not args.shuffle):
        raise TestFailure("use a positive --repeat and supply --shuffle with --seed")
    if args.offline:
        return offline(flows)
    order = flows * args.repeat
    seed = None
    if args.shuffle:
        seed = args.seed if args.seed is not None else random.randrange(1 << 30)
        random.Random(seed).shuffle(order)
        print(f"Shuffle seed {seed}")
    if args.dry_run:
        for flow in order:
            print(flow.name)
            for launch in ctx.registry.required_launches(flow):
                print(f"    {launch.launch()}  →  scenario {launch.name} {launch.example_args}".rstrip())
        return
    counts = Counter()
    for flow in order:
        result = run_one(ctx, flow, seed)
        counts[result.status] += 1
        counts["launch deaths"] += len(result.launch_deaths)
        if result.shutdown_failed:
            break
    print(f"\n{counts['PASS']} passed, {counts['FAIL']} failed, {counts['INCONCLUSIVE']} inconclusive"
          + (f", {counts['ERROR']} harness errors" if counts['ERROR'] else "")
          + (f", {counts['launch deaths']} launches relaunched after dying in Wine's start-up"
             if counts['launch deaths'] else ""))
    if counts["PASS"] != len(order):
        raise SystemExit(1)
