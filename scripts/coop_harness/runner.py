"""Runner for the co-op harness."""
from . import controls
from .source_tags import all_tags
import argparse
import contextlib
import json
import random
import subprocess
import sys
import time
import traceback
import uuid
from .common import (
    BASELINE_SAVE,
    PREFIX_STEM,
    BOOT_FILE,
    BOOT_OPTIONS,
    CLIENT_USER,
    HISTORY_FILE,
    KEPT_APART,
    ROOT,
    TEST_HOME,
    TEST_ITEMS,
)
from .errors import Inconclusive, TestFailure
from .registry import ScenarioPlan
from .video import review
from .comparisons import (
    describe_world_differences,
    world_pairs,
)
from .utilities import log


from dataclasses import dataclass, field


def report_text(name, result):
    """Fit one /bug line in the 200-byte chat limit, including the five-byte command prefix."""
    text = "".join(c if c.isprintable() else " " for c in f"{name}: {result}")
    return text.encode("utf-8")[:195].decode("utf-8", errors="ignore").strip()


def passed(result):
    """A run's verdict without its notes: "PASS [broke the baseline: duo booted again]" passed."""
    return result.split(" [", 1)[0] == "PASS"


def read_history(path):
    """Loads JSONL records from `path`, ignoring missing/corrupt lines."""
    try:
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError:
        return []
    records = []
    for line in lines:
        if line.strip():
            with contextlib.suppress(ValueError):
                records.append(json.loads(line))
    return records


def summarize_history(records, *, gate_streak=5):
    """Per-flow stats from chronological history records: runs, passes, avg_seconds, shuffled_streak, gate_ready."""
    stats = {}
    for record in records:
        name = record.get("name")
        if not name:
            continue
        entry = stats.setdefault(name, {
            "runs": 0, "passes": 0, "seconds": 0.0, "streaks": {},
            "last_passed": False, "last_ts": "",
        })
        entry["runs"] += 1
        ok = bool(record.get("passed")) and record.get("restored", True)
        if ok:
            entry["passes"] += 1
        entry["seconds"] += float(record.get("seconds") or 0.0)
        entry["last_passed"] = ok
        entry["last_ts"] = record.get("ts") or entry["last_ts"]
        # The streak is one revision's (worktrees' runs interleave in one file): a failure starts it over.
        commit = entry["commit"] = record.get("commit")
        streak = entry["streaks"].get(commit, 0)
        entry["streaks"][commit] = 0 if not ok else streak + 1 if record.get("shuffled") else streak
    for entry in stats.values():
        entry["shuffled_streak"] = entry["streaks"].get(entry.get("commit"), 0)
        entry["avg_seconds"] = round(entry["seconds"] / entry["runs"], 2) if entry["runs"] else 0.0
        entry["gate_ready"] = entry["shuffled_streak"] >= gate_streak
    return stats


@dataclass
class FlowResult:
    name: str
    seconds: float
    failures: list
    restored: bool
    checkpoint: dict
    controls: dict = field(default_factory=dict)

    @property
    def verdict(self):
        if not self.failures:
            return "PASS"
        if any(isinstance(error, TestFailure) and not isinstance(error, Inconclusive) for _, error in self.failures):
            return "FAIL"
        return "INCONCLUSIVE"

    @property
    def text(self):
        details = " | ".join(f"{phase}: {error}" for phase, error in self.failures)
        return f"{self.verdict} ({details})" if details else self.verdict


class Runner:
    def validate_source_tags(ctx):
        known = set().union(*(flow.tags for flow in ctx.registry.values())) | {'core'}
        for where, tags in all_tags():
            if unknown := tags - known:
                raise ctx.failure(f"source_tags.py {where}: unknown tag(s) {sorted(unknown)}")

    def with_accounts(ctx, names, requested=()):
        """Without a second Steam account (COOP_CLIENT_USER), the scenarios needing one only when named."""
        return names if CLIENT_USER else [n for n in names if "two-accounts" not in ctx.registry[n].tags or n in requested]

    def scenario_plan(ctx, requested, tag):
        unknown = [name for name in requested if name not in ctx.registry]
        if unknown:
            raise ctx.failure(f"unknown scenario(s) {unknown}; known: {', '.join(ctx.registry)}")
        wanted = set(tag.split(",")) if tag else set()
        if wanted:
            known = set().union(*(flow.tags for flow in ctx.registry.values()))
            if wanted - known:
                raise ctx.failure(f"unknown tag(s) {sorted(wanted - known)}; known: {', '.join(sorted(known))}")
        plan = ScenarioPlan()
        for name in dict.fromkeys(requested or ctx.registry):
            plan.consider(ctx.registry[name], wanted, named=bool(requested), two_accounts=bool(CLIENT_USER))
        return plan

    def scenario_names(ctx, requested, tag):
        return ctx.scenario_plan(requested, tag).selected

    def describe_plan(ctx, plan):
        def launches(flows):
            groups = {}
            for flow in flows:
                groups.setdefault(flow.launch(), []).append(flow)
            for command, group in groups.items():
                print(f"  scripts/coop_test.py {command}")
                for flow in group:
                    print(f"    scripts/coop_test.py scenario {flow.name} {flow.example_args}".rstrip())

        if plan.separate:
            print(f"Run separately by name ({len(plan.separate)}). Start fresh for each loaded scenario.")
            launches(plan.separate)
        for reason, names in plan.excluded.items():
            print(f"Excluded ({len(names)}) — {reason}")
            print("  " + ", ".join(names))
        special = [ctx.registry[n] for n in plan.selected if ctx.registry[n].fixture != "baseline"]
        if special:
            print("Starts for selected scenarios. Run different saves in separate launches.")
            launches(special)

    def history_path(ctx):
        """The main checkout's, where every worktree's runs land (beside the duo lock)."""
        from .actions.repro import duo_home
        return duo_home() / HISTORY_FILE

    def fold_local_history(ctx):
        """This checkout's runs from before the history was shared (its own build/coop-test), into the shared file;
        rows already there are skipped, so it can run again."""
        local, shared = TEST_HOME / HISTORY_FILE, ctx.history_path()
        if not local.exists() or local.resolve() == shared.resolve():
            return
        def key(record):
            return record.get("ts"), record.get("name"), record.get("commit"), record.get("seconds")
        have = {key(record) for record in read_history(shared)}
        new = [record for record in read_history(local) if key(record) not in have]
        if not new:
            return
        branch = ctx.git_head(ref="--abbrev-ref")
        shared.parent.mkdir(parents=True, exist_ok=True)
        with shared.open("a", encoding="utf-8") as fh:
            fh.writelines(json.dumps({"branch": branch, **record}) + "\n" for record in new)

    def git_head(ctx, *, ref="--short"):
        try:
            res = subprocess.run(["git", "-C", str(ROOT), "rev-parse", ref, "HEAD"],
                                 capture_output=True, text=True, timeout=5)
            return res.stdout.strip() if res.returncode == 0 else ""
        except OSError:
            return ""

    def record_flow_history(ctx, result, *, shuffled=False, seed=None, commit=""):
        entry = {
            "ts": time.strftime("%Y-%m-%dT%H:%M:%S"),
            "name": result.name,
            "seconds": round(result.seconds, 2),
            "passed": not result.failures,
            "verdict": result.verdict,
            "fixture": getattr(ctx.registry.get(result.name), "fixture", None),
            "result": result.text,
            "restored": result.restored,
            "controls": result.controls,
            "shuffled": bool(shuffled),
            "seed": seed,
            "commit": commit,
            "branch": ctx.git_head(ref="--abbrev-ref"),
        }
        try:
            ctx.fold_local_history()
            path = ctx.history_path()
            path.parent.mkdir(parents=True, exist_ok=True)
            with path.open("a", encoding="utf-8") as fh:
                fh.write(json.dumps(entry) + "\n")
        except OSError as error:
            log(f"flow history write failed: {error}")

    def reports_folder(ctx, name):
        """Where that game writes its bug report parts (Diagnostics::Folders::Reports)."""
        return TEST_HOME / f"{PREFIX_STEM}-{name or 'host'}/pfx/drive_c/users/steamuser/Documents/My Games/Skyrim Special Edition/SkyrimCoop/reports"

    def capture_failure(ctx, name, result, error):
        """A failed scenario as a player's /bug from the host: each game still up writes its part (log, messages,
        snapshot, the host's save) and its status as the failure was raised (at-failure.json, before the scenario's
        cleanup), then coop_report.py reads them as one timeline. Returns the report's id."""
        before = set(ctx.reports_folder("").glob("*"))
        ctx.player_command("", {"cmd": "bug_report", "text": report_text(name, result)})
        folder = ctx.wait_for("[host] the failure's bug report is written",
                          lambda: next((p for p in set(ctx.reports_folder("").glob("*")) - before if any(p.glob("host-*/note.txt"))), None), 30)
        with contextlib.suppress(TestFailure):
            ctx.wait_for("[client] its part of the report is written",
                     lambda: any((ctx.reports_folder("client") / folder.name).glob("guest-*/note.txt")), 15)
        for game, status in error.status.items():
            for part in (ctx.reports_folder(game) / folder.name).glob("*-*"):
                if status and not part.is_symlink() and (part / "note.txt").is_file():
                    (part / "at-failure.json").write_text(json.dumps(status))
        sys.path.insert(0, str(ROOT / "scripts"))
        import coop_report
        coop_report.main([str(ctx.reports_folder("")), str(ctx.reports_folder("client")), "--id", folder.name, "--since", "30"])
        return folder.name

    def check_copy_waits(ctx):
        """A forced reveal can briefly show an undressed or unposed actor. Catch it even after a reload."""
        problems = []
        for game in ctx.games:
            name = game.name or "host"
            status = game.read_status() or {}
            unverified = status.get("unverified_callers")
            if type(unverified) is not int or unverified != 0:
                problems.append(f"{name} unverified_callers={unverified!r}")
            report = status.get("copy_waits", {})
            count = report.get("timeouts")
            if type(count) is not int or count < 0:
                problems.append(f"{name} missing final copy counters")
            elif count:
                problems.append(f"{name} revealed {count} late (one-second copy deadline)")
            else:
                log(f"{name} copy_waits: {report}")
        if problems:
            raise ctx.failure("native checks: " + " | ".join(problems))

    def comparison_checks(ctx, known_world, known_locks, own_checks=False):
        """The end comparison. own_checks (the tag `own-checks`): the flow's own expects judge its subject, and the
        rest of a live place (walking animals, what each game created) is logged, not failed."""
        ctx.wait_for("the guest follows the host's weather and calendar", lambda: not ctx.world_sync_problems(), 5,
                     explain=ctx.world_sync_problems)
        if problems := ctx.check_desync(known=getattr(ctx, "SCENE_KNOWN", ())):
            if not own_checks:
                raise ctx.failure("desync afterwards: " + " | ".join(problems))
            log("desync afterwards, outside this flow's own checks: " + " | ".join(problems))
        if dialogue := ctx.check_dialogue_trace():
            raise ctx.failure("the menus differ in a conversation: " + " | ".join(dialogue[:6]))
        if world := ctx.check_world(known_world | getattr(ctx, "SCENE_KNOWN_WORLD", set())):
            described = f"world differs afterwards ({len(world)} references): " + " | ".join(describe_world_differences(world, 20))
            if not own_checks:
                raise ctx.failure(described)
            log(described + " (outside this flow's own checks)")
        ctx.check_copy_waits()
        new_locks = ctx.new_lock_orders(known_locks)
        for game, report, ours in new_locks:
            if KEPT_APART in report and not ours:
                log(f"lock order the frame keeps apart (not a failure; live overlaps still fail) on {game}: {report}")
            elif not ours:
                log(f"warning: engine-only lock-order pattern on {game}: {report}")
        # Live: the two orders overlapped in this run (the deadlock's precondition), ours or the engine's.
        if live_locks := [f"{game}: {report}" for game, report, _ in new_locks if "live lock order inversion" in report]:
            raise ctx.failure("lock order overlapped live: " + " | ".join(live_locks))
        if ours_locks := [f"{game}: {report}" for game, report, ours in new_locks if ours]:
            raise ctx.failure("lock order (our code on the stack): " + " | ".join(ours_locks))

    def keep_failure(ctx, name, error):
        """Persist original evidence before the runner restores the fixture."""
        if not getattr(error, "status", None):
            error.status = {}
            for game in ctx.games:
                with contextlib.suppress(Exception):
                    error.status[game.name] = game.read_status()
        directory = TEST_HOME / "results" / f"{time.strftime('%Y%m%d-%H%M%S')}-{uuid.uuid4().hex[:6]}"
        directory.mkdir(parents=True)
        path = directory / "at-failure.json"
        path.write_text(json.dumps({"name": name, "phase": getattr(error, "phase", None) or ctx.phase,
                                    "checkpoint": getattr(error, "checkpoint", None), "error": str(error),
                                    "controls": controls.evidence(ctx, ctx.control_start),
                                    "status": error.status}, indent=2) + "\n")
        log(f"Failure evidence: {path}")
        return path

    def run_flow(ctx, name, known_world, *, until_fail=False, watch_graphs=True, shared_graph_watch=None):
        """Own one flow's setup, actions, postchecks and restoration; retain every failure by phase."""
        flow = ctx.registry[name]
        ctx.control_start = controls.mark(ctx)
        known_world = set(map(tuple, known_world)) if isinstance(known_world, list) else known_world or set()  # from the MCP: JSON lists
        started = time.monotonic()
        failures = []
        restored = True
        known_locks = {}
        original_step = {}
        replay_since = None
        replay_marks = None
        graph_watch = None
        shared_watch_active = False
        ctx.CURRENT_STEP.update(description=None, time=time.time())
        ctx.FAILING = False
        ctx.SCENE_KNOWN_WORLD = set()  # a scene() in this flow sets its place's own
        ctx.cleanup_errors = []
        previous_capture = ctx.STATUS_AT_FAILURE
        ctx.STATUS_AT_FAILURE = True

        def setup():
            nonlocal known_locks, replay_since, replay_marks, graph_watch, shared_watch_active
            if flow.fixture == "saved-story":
                homes = [ctx.load_home(game.name) for game in ctx.games]
                if not all(home and home.get("cell_name") is None and home.get("world", {}).get("live") for home in homes):
                    raise Inconclusive("this flow requires duo --save with its documented story save")
            known_locks = ctx.lock_order_reports()
            ctx.check_dialogue_trace()  # from here on: this flow's conversations
            replay_marks = ctx.replay_refusals_mark()
            ctx.flow_started = replay_since = time.time()
            if watch_graphs:
                if shared_graph_watch is not None:
                    ctx.graph_watch_resume(shared_graph_watch)
                    shared_watch_active = True
                else:
                    graph_watch = ctx.graph_watch_start()

        def stop_graph_watch():
            nonlocal graph_watch, shared_watch_active
            if shared_watch_active:
                shared_watch_active = False
                if apart := ctx.graph_watch_pause(shared_graph_watch):
                    log(f"copies' graphs, owner against copy: {apart}")
            elif graph_watch is not None:
                if apart := ctx.graph_watch_stop(graph_watch):
                    log(f"copies' graphs, owner against copy: {apart}")
                graph_watch = None

        def comparison():
            stop_graph_watch()  # the watch's engine reads end before the checks that judge the flow
            if one_sided := ctx.head_track_one_sided_line():
                log(f"head targets read on one game only: {one_sided}")
            ctx.comparison_checks(known_world, known_locks, own_checks="own-checks" in flow.tags)

        try:
            for phase, action in (("setup", setup), ("action", lambda: flow.run(ctx)),
                                  ("comparison", comparison)):
                ctx.phase = phase
                ctx.observe("phase", name=name, phase=phase)
                try:
                    action()
                except BaseException as error:
                    failures.append((getattr(error, "phase", None) or phase, error))
                    if not isinstance(error, (TestFailure, KeyboardInterrupt)):
                        log("harness error, not a check:\n" + "".join(traceback.format_exception(error)[-6:]).rstrip())
                    original_step = dict(ctx.CURRENT_STEP)
                    try:
                        ctx.keep_failure(name, error)
                    except Exception as capture_error:
                        log(f"Evidence capture failed: {capture_error}")
                    break
            if replay_since is not None and (refused := ctx.replay_refusals_line(replay_since, marks=replay_marks)):
                log(f"copies refused replayed animations: {refused}")
            stop_graph_watch()
            failures.extend(("cleanup", error) for error in ctx.cleanup_errors
                            if not any(error is existing for _, existing in failures))
            if flow.fixture == "scene":
                # A place has no world baseline to compare: home again if the party gets there (the next flow goes on
                # without a boot), else the runner boots again. Never this flow's failure.
                if not (failures and until_fail):
                    ctx.phase = "cleanup"
                    try:
                        ctx.forget_scene()
                        if leftovers := ctx.settle_baseline(timeout=20.0):
                            log("the scene left the games off the baseline: " + " | ".join(leftovers))
                            restored = False
                    except BaseException as error:
                        log(f"the scene's return home failed: {error}")
                        restored = False
            elif not (failures and until_fail):
                ctx.phase = "cleanup"
                ctx.observe("phase", name=name, phase="cleanup")
                try:
                    if leftovers := ctx.settle_baseline():
                        raise ctx.failure("left behind: " + " | ".join(leftovers))
                    if world := ctx.check_world(known_world):
                        raise ctx.failure("world left different: " + " | ".join(describe_world_differences(world, 20)))
                except BaseException as error:
                    restored = False
                    failures.append(("cleanup", error))
                    try:
                        ctx.keep_failure(name, error)
                    except Exception as capture_error:
                        log(f"Cleanup evidence capture failed: {capture_error}")
        finally:
            ctx.phase = None
            ctx.STATUS_AT_FAILURE = previous_capture
        if failures and not isinstance(failures[0][1], Exception):
            raise failures[0][1]
        used = controls.evidence(ctx, ctx.control_start)
        log(f"=== {name} controls — {controls.describe(used)}")
        return FlowResult(name, time.monotonic() - started, failures, restored, original_step or dict(ctx.CURRENT_STEP), used)

    def booted_from_save(ctx):
        """The duo was booted from a save (boot.json), not the blank cell."""
        try:
            return bool(json.loads((ctx.game("").control / BOOT_FILE).read_text()).get("save"))
        except (OSError, ValueError):
            return False

    def restart_duo(ctx, plugins=None):
        """Boots the duo again as it was booted (boot.json) and returns its baseline world. `plugins`: the bundled mods
        (MOD_PLUGINS) it loads from now on instead."""
        try:
            boot = json.loads((ctx.game("").control / BOOT_FILE).read_text())
        except (OSError, ValueError):
            raise ctx.failure(f"no {BOOT_FILE}: boot the duo with this harness to let it restart")
        if boot.get("load_only"):
            raise Inconclusive("a load-only launch has no baseline to restore")
        boot = {key: boot[key] for key in BOOT_OPTIONS if key in boot}
        if plugins is not None:
            boot["plugins"] = list(plugins)
        log(f"=== booting the duo again ({boot})")
        ctx.stop_duo()
        try:
            ctx.command_duo(argparse.Namespace(**boot, keep_running=True, run_dir=None))
        except SystemExit:
            raise ctx.failure("the duo did not boot again")
        if problems := ctx.settle_baseline():
            raise ctx.failure("the booted duo is not at the baseline: " + " | ".join(problems))
        return ctx.check_world()

    def save_baseline(ctx):
        """The host saves the settled baseline (BASELINE_SAVE): restore_baseline loads it after a flow that left the
        games dirty, in seconds instead of a boot. Written with home.json (duo --keep-running) and at each batch's start."""
        ctx.checkpoint(BASELINE_SAVE)

    def restore_baseline(ctx, known_world=None):
        """Back to the baseline after a dirty flow or a cog swap: load the baseline save (the guest loads with the
        host), else boot again. Returns (known world, how it was restored). With `known_world`, a load that leaves
        the worlds different anywhere new is no recovery."""
        if ctx.save_file("", BASELINE_SAVE).exists():
            try:
                ctx.retry(BASELINE_SAVE)
                if not (problems := ctx.settle_baseline(timeout=20.0)):
                    world = ctx.check_world()
                    if known_world is None or not (new := world_pairs(world) - set(known_world)):
                        return world, "baseline save loaded"
                    problems = [f"world differs at {label} ({field})" for label, field in sorted(new)]
                log("the loaded baseline save is still off the baseline: " + " | ".join(problems))
            except TestFailure as error:
                log(f"loading the baseline save failed: {error}")
        return ctx.restart_duo(), "duo booted again"

    def command_scenario(ctx, args):
        ctx.HOLD = args.hold
        plan = ctx.scenario_plan(args.names, args.tag)
        names = plan.selected
        if not names or getattr(args, "dry_run", False):
            ctx.describe_plan(plan)
        if not names:
            raise ctx.failure("No scenarios selected. Check the requested tags and names. Loaded and scene fixtures need explicit names.")
        if args.repeat < 1 or getattr(args, "until_fail", 0) < 0:
            raise ctx.failure("Expected a positive repeat count and a nonnegative --until-fail.")
        loaded = any(ctx.registry[name].fixture == "loaded" for name in names)
        if loaded and (len(names) != 1 or args.repeat != 1 or getattr(args, "until_fail", 0)):
            raise ctx.failure("Run one loaded-world scenario on a fresh reference.")
        quitter = getattr(args, "quit_to_desktop", None)
        if quitter and (not loaded or names[0] not in ("native-arrival", "native-save")):
            raise ctx.failure("--quit-to-desktop requires native-arrival or native-save")
        pickup = {key: value for key, value in vars(args).items() if key in ("ref", "quantity", "taker")}
        if pickup and names != ["placed-pickup"]:
            raise ctx.failure("--object, --quantity and --taker require scenario placed-pickup")
        if getattr(args, "dry_run", False):
            print("Would run scenario" + (f" --tag {args.tag}" if args.tag else ":"))
            for name in names:
                print(f"  {name}")
            if quitter:
                print(f"  then {quitter} quits to desktop")
            return
        ctx.control_start = controls.mark(ctx)
        previous = ctx.observe
        ctx.observe = getattr(args, "observe", previous)
        try:
            with review(ctx, names) if getattr(args, "review", False) else contextlib.nullcontext():
                ctx.run_selected(args, names, loaded, pickup, quitter)
        finally:
            ctx.observe = previous

    def run_selected(ctx, args, names, loaded, pickup, quitter):
        if loaded:
            # These games have no actor fixture, graph monitor or restorable save.
            try:
                entered = ctx.registry[names[0]].run(ctx, **pickup)
                ctx.check_copy_waits()
                if quitter:
                    from .scenarios import visit_quit
                    visit_quit.run(ctx, quitter, entered)
            finally:
                log(f"=== {names[0]} controls — {controls.describe(controls.evidence(ctx, ctx.control_start))}")
            log(f"{names[0]}: PASS")
            return
        for game in ctx.games:
            if not game.read_status():
                raise ctx.failure(f"{game.name or 'host'} game is not running: start `{sys.argv[0]} duo --keep-running` first")
        if not all(ctx.load_home(game.name) for game in ctx.games):
            log("warning: no baseline recorded by duo; using the players' current placement")
            for game in ctx.games:
                snapshot = ctx.player_snapshot(game.name)
                ctx.reset_player(game.name, {"position": snapshot["placement"]["position"],
                                            "heading": snapshot["placement"]["rotation"][2],
                                            "equipment": sorted(i for i in snapshot.get("equipment", []) if i not in TEST_ITEMS)})
            ctx.save_home()
        ctx.upgrade_home()
        until_fail = getattr(args, "until_fail", 0)
        order = [name for _ in range(until_fail or args.repeat) for name in names]
        seed = args.seed
        if args.shuffle:
            seed = args.seed if args.seed is not None else random.randrange(1 << 30)
            random.Random(seed).shuffle(order)
            log(f"Shuffled order (--seed {seed} repeats it): {' '.join(order)}")
        ctx.observe("order", order=order, seed=seed)
        suite_start = time.monotonic()
        ctx.phase = "setup"
        scene = any(ctx.registry[name].fixture == "scene" for name in order)
        try:
            if scene and ctx.booted_from_save():
                # A save's world is live, never the blank baseline: the scene checks the games where it starts.
                baseline_world = ctx.check_world()
            elif problems := ctx.settle_baseline(timeout=20.0 if scene else 8.0):
                if getattr(args, "no_restart", False):
                    raise ctx.failure("cannot reach the baseline before the first scenario: " + " | ".join(problems))
                log("the games are off the baseline before the first scenario (" + " | ".join(problems) + ")")
                baseline_world = ctx.restart_duo()
            else:
                baseline_world = ctx.check_world()
            ctx.save_baseline()
        except Exception as error:
            ctx.keep_failure("baseline", error)
            raise
        finally:
            ctx.phase = None
        if baseline_world:
            log("warning: the worlds differ at the baseline: " + " | ".join(describe_world_differences(baseline_world, 20)))
        known_world = world_pairs(baseline_world)
        runs = []
        restarts = []
        commit = ctx.git_head()
        watch_graphs = not getattr(args, "no_graph_watch", False)
        shared_watch = ctx.graph_watch_start(paused=True) if watch_graphs else None
        try:
            for index, name in enumerate(order):
                log(f"=== {name}: {ctx.registry[name].doc}")
                ctx.observe("start", name=name, index=index)
                marks, wall_start = ctx.trail_marks(), time.time()
                result = ctx.run_flow(name, known_world, until_fail=bool(until_fail), watch_graphs=watch_graphs,
                                      shared_graph_watch=shared_watch)
                ctx.record_flow_history(result, shuffled=bool(args.shuffle), seed=seed, commit=commit)
                runs.append((name, result.seconds, result.text))
                if result.failures:
                    ctx.CURRENT_STEP.update(result.checkpoint)
                    error = result.failures[0][1]
                    try:
                        log(f"=== {name}: what each game saw\n" + ctx.failure_digest(marks, wall_start, getattr(error, "time", time.time())))
                    except Exception as digest_error:
                        log(f"Failure digest unavailable: {digest_error}")
                    if until_fail:
                        try:
                            report = ctx.capture_failure(name, result.text, error)
                            log(f"=== --until-fail: bug report {report}; batch restoration skipped")
                        except Exception as capture_error:
                            log(f"Bug report capture failed: {capture_error}; original failure: {result.text}")
                ctx.observe("result", name=name, seconds=result.seconds, result=result.text, controls=result.controls)
                log(f"=== {name}: {result.text}")
                if result.failures and (until_fail or args.fail_fast):
                    reason = "--until-fail" if until_fail else "--fail-fast"
                    runs.extend((skipped, 0.0, f"NOT RUN ({reason})") for skipped in order[index + 1:])
                    break
                if not result.restored:
                    reason = f"{name} left the games off the baseline"
                    if getattr(args, "no_restart", False) or index + 1 == len(order):
                        runs.extend((skipped, 0.0, f"NOT RUN ({reason})") for skipped in order[index + 1:])
                        break
                    ctx.control_start = controls.mark(ctx)
                    ctx.observe("restart", name=name)
                    if shared_watch is not None:
                        ctx.graph_watch_stop(shared_watch)
                        shared_watch = None
                    try:
                        world, how = ctx.restore_baseline(known_world)
                        known_world = world_pairs(world)
                    except Exception as error:
                        with contextlib.suppress(Exception):
                            ctx.keep_failure("restart", error)
                        runs.extend((skipped, 0.0, f"NOT RUN ({reason}; restoring the baseline failed: {error})") for skipped in order[index + 1:])
                        break
                    if watch_graphs:
                        shared_watch = ctx.graph_watch_start(paused=True)
                    restarts.append(f"{name} ({how})")
                    runs[-1] = (name, result.seconds, result.text + f" [broke the baseline: {how}]")
        finally:
            if shared_watch is not None:
                ctx.graph_watch_stop(shared_watch)
        print()
        for name, seconds, result in runs:
            print(f"{name:28s} {seconds:5.1f}s  {result}")
        if args.repeat > 1 or args.shuffle:
            print()
            for name in names:
                mine = [result for run, _, result in runs if run == name]
                print(f"{name:28s} {sum(passed(r) for r in mine)}/{len(mine)} passed")
        if restarts:
            print(f"{'baseline broken by':28s} {', '.join(restarts)}")
        print(f"{'total':28s} {time.monotonic() - suite_start:5.1f}s")
        if not all(passed(r) for _, _, r in runs):
            raise SystemExit(1)
