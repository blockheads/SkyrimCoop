"""Select complete scenarios, run their required launches and keep a single history verdict."""
import argparse
from collections import Counter
from contextlib import ExitStack, redirect_stderr, redirect_stdout
import json
import random
import sys
import time
import traceback
import unittest
import uuid

from .attempt import launch_record
from .common import BOOT_TIMEOUT, CLIENT_USER, HOME_CELL, ROOT, WORLD_TIMEOUT
from .comparisons import world_pairs
from .duo_lock import waited_minutes
from .errors import GameCrash, Inconclusive, TestFailure
from .loaded import loaded_result
from .pair_reuse import (FLOWS_PER_PAIR, KEPT_FILE, Decision, adoption_problem, decide, describe, game_readings,
                         rebase, source_hashes)
from .reporting import FlowResult
from .save_folders import EMPTY, launch_saves
from .utilities import atomic_write, log, machine_reading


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
        if (lock := ctx.duo_lock()) and lock.role == "joined" and lock.take_kept():
            forget_kept(ctx)  # this checkout's kept pair: a fresh pair of its own instead
            try:
                ctx.stop_duo()
            except Exception as error:
                return FlowResult(flow.name, 0, [("setup", error)], None, {}, directory=folder)
        if lock and lock.role != "holder":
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


def shareable(flow):
    """A scenario that may follow another on the same running pair: one connected launch at the baseline."""
    return flow.fixture == "baseline" and not flow.rounds and "two-accounts" not in flow.tags and flow.name not in EMPTY


def boot_key(flow):
    return {key: value for key, value in vars(launch_args(flow, None)).items() if key != "run_dir"}


def batches(order):
    """The run order cut into runs of consecutive shareable scenarios with the same boot arguments; others alone."""
    runs = []
    for flow in order:
        if runs and shareable(flow) and shareable(runs[-1][0]) and boot_key(flow) == boot_key(runs[-1][0]):
            runs[-1].append(flow)
        else:
            runs.append([flow])
    return runs


class SharedPair:
    """One booted pair that consecutive scenarios share, and the runs after this one adopt (kept between runs):
    its hold, its save folders, its baseline world, how many flows it played and each game's reading after the
    first settle."""

    def __init__(self, ctx):
        self.ctx = ctx
        self.saves = ExitStack()
        self.booted = self.adopted = False
        self.since = self.held = None
        self.uses = 0
        self.known = set()
        self.reference = {}
        self.settled = {}
        self.sources = {}
        self.key = None
        self.id = uuid.uuid4().hex[:8]

    def open(self, flow, args):
        """Holds the duo, then adopts this checkout's kept pair or boots, settles and saves the baseline: None, or
        the failure as (phase, error)."""
        ctx = self.ctx
        ctx.hold_duo_for(args)
        self.since, self.held = time.time(), time.monotonic()
        phase = "setup"
        try:
            lock = ctx.duo_lock()
            if lock and lock.role == "joined" and lock.take_kept():
                self.booted = True  # the running games are this run's to stop, adopted or not
                if self.adopt(flow):
                    return None
                ctx.stop_duo()
                self.booted = False
            if lock and lock.role != "holder":
                raise Inconclusive("another command in this checkout owns the duo")
            if ctx.duo_games_running():
                raise Inconclusive("a pair is already running in this checkout")
            forget_kept(ctx)
            self.saves.enter_context(launch_saves(ctx, flow.name))
            phase, self.booted = "launch", True
            self.sources = source_hashes()
            ctx.command_duo(args)
            phase = "baseline"
            self.known = ctx.prepare_baseline(argparse.Namespace(no_restart=True), [flow.name])
            games, machine = game_readings(ctx), machine_reading()
            self.reference = rebase({}, games)
            self.settled = dict(games=games, machine=machine)
            log(f"pair settled: {describe(games, machine)}")
            return None
        except Exception as error:
            traceback.print_exc()
            return phase, error

    def adopt(self, flow):
        """The pair this checkout's previous run kept, if its record, deployed sources and games allow and it is
        at the baseline (prepare_baseline, else a load of coop-baseline); the guards then count on from its life."""
        ctx = self.ctx
        record = read_kept(ctx)
        forget_kept(ctx)
        problem = adoption_problem(record, boot_key(flow), source_hashes(), launch_record(ctx))
        if not problem:
            try:
                known = ctx.prepare_baseline(argparse.Namespace(no_restart=True), [flow.name])
            except Exception as error:
                log(f"the kept pair is off the baseline: {error}")
                try:
                    world, how = ctx.restore_baseline({tuple(pair) for pair in record["known"]}, reboot=False)
                except Exception as restore_error:
                    world, how = None, f"restoring the baseline failed: {restore_error}"
                problem = None if world is not None else how
                known = world_pairs(world) if world is not None else set()
        if not problem:
            games, machine = game_readings(ctx), machine_reading()
            reference = rebase({name: game for name, game in record["reference"].items()}, games)
            self.since = record["since"]
            decision = decide(uses=record["uses"], reference=reference, games=games, machine=machine,
                              waited_minutes=self.waited())
            problem = None if decision.go else decision.reason
        if problem:
            log(f"the kept pair is not adopted: {problem}; booting a fresh one")
            return False
        self.saves.enter_context(launch_saves(ctx, flow.name))
        self.adopted = True
        self.id, self.uses, self.known, self.reference = record["id"], record["uses"], known, reference
        self.settled, self.sources = record["settled"], record["sources"]
        log(f"adopted the kept pair {self.id} after {self.uses} flows: {describe(games, machine)}")
        return True

    def keep(self):
        """Leaves the pair running for this checkout's next run: its record, then a keeper holds the duo
        (duo_lock.keeper_stop: idle KEPT_IDLE_MINUTES, or anyone queuing, stops it). False if no keeper took it."""
        ctx = self.ctx
        lock = ctx.duo_lock()
        if not lock or lock.role != "holder" or not self.booted:
            return False
        boot = launch_record(ctx)
        record = dict(id=self.id, key=self.key, sources=self.sources, boot_started=boot.get("started"),
                      uses=self.uses, since=self.since, known=sorted(self.known), reference=self.reference,
                      settled=self.settled, kept_at=time.time())
        atomic_write(ctx.host.control / KEPT_FILE, json.dumps(record, indent=1) + "\n")
        try:
            self.saves.close()
        except Exception as error:
            log(f"the save folders were not put back: {error}")
        lock.mark_kept()
        if lock.park([sys.executable, str(ROOT / "scripts/duo.py"), "keep"]) is True:
            log(f"the pair {self.id} is kept for this checkout's next run")
            return True
        forget_kept(ctx)
        return False

    def close(self, result):
        """Stops the games, puts the save folders back and frees the duo; problems go to `result`."""
        ctx = self.ctx
        try:
            if self.booted:
                try:
                    ctx.stop_duo()
                    if ctx.duo_games_running():
                        raise RuntimeError("Skyrim did not exit")
                except Exception as error:
                    result.failures.append(("shutdown", error))
                    traceback.print_exc()
            try:
                self.saves.close()
            except Exception as error:
                result.failures.append(("cleanup", error))
                traceback.print_exc()
        finally:
            ctx.duo_finish()

    def waited(self):
        """Minutes held with someone in the queue, None when nobody waits."""
        try:
            lock = self.ctx.duo_lock()
            return waited_minutes(self.since, lock.status()["queue"]) if lock else None
        except Exception as error:
            log(f"the duo's queue could not be read: {error}")
            return None

    def next(self, flow, result, ending=False):
        """After a flow: back to the baseline if it left it, then whether the next flow may play here (ending: whether
        the pair is kept for the next run)."""
        ctx = self.ctx
        if result.restored is None:
            return Decision(False, "the attempt stopped before restoration")
        if any(isinstance(error, GameCrash) for _, error in result.failures):
            return Decision(False, "a game crashed")
        if not result.restored:
            started = time.monotonic()
            try:
                world, how = ctx.restore_baseline(self.known, reboot=False)
            except Exception as error:
                world, how = None, f"restoring the baseline failed: {error}"
            if world is None:
                return Decision(False, f"{flow.name} left the games off the baseline and {how}")
            self.known = world_pairs(world)
            result.pair["restored"] = dict(how=how, seconds=round(time.monotonic() - started, 1))
            log(f"{flow.name} left the games off the baseline: {how}")
        games, machine = game_readings(ctx), machine_reading()
        self.reference = rebase(self.reference, games)
        result.pair["after"] = dict(games=games, machine=machine)
        log(f"pair after {flow.name}: {describe(games, machine)}")
        return decide(uses=self.uses, reference=self.reference, games=games, machine=machine,
                      waited_minutes=self.waited(), ending=ending)


def read_kept(ctx):
    try:
        return json.loads((ctx.host.control / KEPT_FILE).read_text())
    except (OSError, ValueError):
        return None


def forget_kept(ctx):
    (ctx.host.control / KEPT_FILE).unlink(missing_ok=True)


def play_shared(ctx, flow, folder, pair, last, final=False):
    """One flow on `pair`, booting or adopting one first if it is None. Returns the result and the pair still
    running, if any. final: the run's last flow, after which a pair the guards allow is kept."""
    started = time.monotonic()
    deaths = len(ctx.launch_deaths)
    result = FlowResult(flow.name, 0, [], None, {}, directory=folder)
    fresh, decision = pair is None, None
    try:
        if fresh:
            pair = SharedPair(ctx)
            failure = pair.open(flow, launch_args(flow, folder))
            pair.key = boot_key(flow)
            started = pair.held  # as a fresh launch: its time in the queue is not the scenario's
            if failure:
                result.failures.append(failure)
                result.pair = dict(use=1, id=pair.id)
                decision = Decision(False, "the pair did not boot to the baseline")
        if decision is None:
            pair.uses += 1
            try:
                result = ctx.run_flow(flow.name, pair.known, first=fresh and not pair.adopted)
            except Exception as error:
                result.failures.append(("action", error))
                traceback.print_exc()
            result.pair = dict(use=pair.uses, id=pair.id, **({"settled": pair.settled} if fresh else {}),
                               **({"adopted": True} if fresh and pair.adopted else {}))
            try:
                if last and not final:
                    decision = Decision(False, "the last of these scenarios")
                else:
                    decision = pair.next(flow, result, ending=last)
            except Exception as error:
                decision = Decision(False, f"reading the pair failed: {error}")
                traceback.print_exc()
            if decision.kept and not pair.keep():
                decision = Decision(False, "no keeper took the pair")
            result.pair["next"] = decision.row()
            log(f"pair use {pair.uses}: {decision.row()['action']} ({decision.reason})")
    except BaseException:
        pair.close(result)
        raise
    if decision.kept:
        pair = None
    elif not decision.go:
        pair.close(result)
        pair = None
    result.seconds = time.monotonic() - started
    result.launch_deaths = ctx.launch_deaths[deaths:]
    return result, pair


def run_shared(ctx, flows, seed, final=False):
    """Consecutive shareable scenarios on one pair while pair_reuse.decide allows; one history row each. final: the
    run ends with them, and the pair may be kept for the next run."""
    results, pair = [], None
    for index, flow in enumerate(flows):
        print(f"Starting {flow.name} ({flow.fixture}{', on the running pair' if pair else ''})", flush=True)
        try:
            folder = ctx.new_run_dir(flow.name + "-suite")
            boot = folder / flow.name
            boot.mkdir()
            log_file = (boot / "run.log").open("w", buffering=1)
        except BaseException:
            if pair is not None:  # play_shared closes the pair itself once it has it
                pair.close(FlowResult(flow.name, 0, [], None, {}))
            raise
        with log_file, redirect_stdout(log_file), redirect_stderr(log_file):
            result, pair = play_shared(ctx, flow, boot, pair, last=index + 1 == len(flows), final=final)
        ctx.record_flow_history(result, shuffled=seed is not None, seed=seed)
        report(result)
        results.append(result)
        if result.shutdown_failed:
            break
    return results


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
    if after := result.pair.get("next"):
        print(f"    pair use {result.pair['use']}, then {after['action']}: {after['reason']}")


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
    total.pair = dict(use=1)  # each of its launches on a fresh pair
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
        for batch in batches(order):
            if len(batch) > 1:
                print(f"one pair, up to {FLOWS_PER_PAIR} flows each: {' '.join(flow.name for flow in batch)}")
            for flow in batch:
                print(flow.name)
                for launch in ctx.registry.required_launches(flow):
                    print(f"    {launch.launch()}  →  scenario {launch.name} {launch.example_args}".rstrip())
        return
    counts = Counter()
    order_batches = batches(order)
    for number, batch in enumerate(order_batches, 1):
        results = run_shared(ctx, batch, seed, final=number == len(order_batches)) if shareable(batch[0]) \
            else [run_one(ctx, batch[0], seed)]
        for result in results:
            counts[result.status] += 1
            counts["launch deaths"] += len(result.launch_deaths)
        if results[-1].shutdown_failed:
            break
    print(f"\n{counts['PASS']} passed, {counts['FAIL']} failed, {counts['INCONCLUSIVE']} inconclusive"
          + (f", {counts['ERROR']} harness errors" if counts['ERROR'] else "")
          + (f", {counts['launch deaths']} launches relaunched after dying in Wine's start-up"
             if counts['launch deaths'] else ""))
    if counts["PASS"] != len(order):
        raise SystemExit(1)
