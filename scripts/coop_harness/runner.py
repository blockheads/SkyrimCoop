"""Runner for the co-op harness."""
from . import controls
from .source_tags import all_tags
import argparse
import contextlib
import json
import random
import re
import subprocess
import sys
import time
import uuid
from .common import (
    BASELINE_SAVE,
    PREFIX_STEM,
    BOOT_FILE,
    BOOT_OPTIONS,
    CLIENT_USER,
    HISTORY_FILE,
    ROOT,
    TEST_HOME,
    TEST_ITEMS,
    UNMOVED_TOLERANCE,
)
from .checks import population
from .errors import Inconclusive, TestFailure
from .loaded import run_loaded
from .observations import check_lock_orders
from .registry import ScenarioPlan
from .reporting import FlowResult as FlowResult
from .attempt import Attempt, launch_record, validate_fixture, validate_games
from .evidence import sample, until
from .comparisons import (
    describe_world_differences,
    world_pairs,
)
from .utilities import atomic_write, log, machine_reading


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
        qualifies = commit and record.get("shuffled") and record.get("gate_eligible")
        entry["streaks"][commit] = 0 if not ok else streak + 1 if qualifies else streak
    for entry in stats.values():
        entry["shuffled_streak"] = entry["streaks"].get(entry.get("commit"), 0)
        entry["avg_seconds"] = round(entry["seconds"] / entry["runs"], 2) if entry["runs"] else 0.0
        entry["gate_ready"] = entry["shuffled_streak"] >= gate_streak
    return stats


class Runner:
    def validate_source_tags(ctx):
        known = set().union(*(flow.tags for flow in ctx.registry.values())) | {'core'}
        for where, tags in all_tags():
            if unknown := tags - known:
                raise ctx.failure(f"source_tags.py {where}: unknown tag(s) {sorted(unknown)}")

    def with_accounts(ctx, names, requested=()):
        """Without a second Steam account (COOP_CLIENT_USER), the scenarios needing one only when named."""
        return names if CLIENT_USER else [n for n in names if "two-accounts" not in ctx.registry.launches[n].tags or n in requested]

    def scenario_plan(ctx, requested, tag):
        unknown = [name for name in requested if name not in ctx.registry.launches]
        if unknown:
            raise ctx.failure(f"unknown scenario(s) {unknown}; known: {', '.join(ctx.registry)}")
        wanted = set(tag.split(",")) if tag else set()
        if wanted:
            known = set().union(*(flow.tags for flow in ctx.registry.values()))
            if wanted - known:
                raise ctx.failure(f"unknown tag(s) {sorted(wanted - known)}; known: {', '.join(sorted(known))}")
        plan = ScenarioPlan()
        for name in dict.fromkeys(requested or ctx.registry):
            plan.consider(ctx.registry.launches[name], wanted, named=bool(requested), two_accounts=bool(CLIENT_USER))
        return plan

    def scenario_names(ctx, requested, tag):
        return ctx.scenario_plan(requested, tag).selected

    def describe_plan(ctx, plan):
        def launches(flows):
            groups = {}
            for flow in flows:
                for launch in ctx.registry.required_launches(flow):
                    groups.setdefault(launch.launch(), []).append(launch)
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
        special = [ctx.registry.launches[n] for n in plan.selected if ctx.registry.launches[n].fixture != "baseline"]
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

    def record_flow_history(ctx, result, *, shuffled=False, seed=None, directory=None):
        directory = directory or result.directory
        flow = ctx.registry.get(result.name)
        partial = flow and flow.rounds and not result.rounds
        complete = flow and (not flow.rounds or [r["name"] for r in result.rounds] ==
                             [part.name for part in ctx.registry.required_launches(flow)])
        entry = {
            "ts": time.strftime("%Y-%m-%dT%H:%M:%S"),
            "name": f"{result.name}/main" if partial else result.name,
            "seconds": round(result.seconds, 2),
            "passed": not result.failures,
            "verdict": result.verdict,
            "status": result.status,
            "fixture": getattr(ctx.registry.get(result.name), "fixture", None),
            "result": result.text,
            "controls": result.controls,
            "action_controls": result.action_controls,
            "notes": result.notes,
            "findings": [dict(phase=phase, error=str(error), kind=type(error).__name__)
                         for phase, error in result.failures],
            "launch_deaths": result.launch_deaths,
            "shuffled": bool(shuffled),
            "seed": seed,
            "commit": result.commit,
            "branch": ctx.git_head(ref="--abbrev-ref"),
            "harness_commit": result.harness_commit,
            "harness_dirty": result.harness_dirty,
            "launch_dirty": result.launch_dirty,
            "gate_eligible": bool(complete and result.commit and result.harness_commit == result.commit
                                  and result.launch_dirty is False and result.harness_dirty is False),
        }
        if result.rounds:
            entry["rounds"] = result.rounds
        if result.restored is not None:
            entry["restored"] = result.restored
        if result.pair:
            entry["pair_use"] = result.pair["use"]
            entry["pair"] = result.pair
        if directory:
            entry["evidence"] = str(directory)
            try:
                atomic_write(directory / "result.json", json.dumps(entry, indent=2) + "\n")
            except OSError as error:
                result.failures.append(("result file", error))
                entry.update(passed=False, verdict=result.verdict, status=result.status, result=result.text)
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

    def check_copy_waits(ctx, samples=None):
        """A forced reveal can briefly show an undressed or unposed actor. Catch it even after a reload. A copy shown
        late waiting for a place after a load or a deliberately stopped host is noted in ctx.copy_notes."""
        if samples is None:
            samples = {game.name: game.read_status() for game in ctx.games}
        failures, gaps = [], []
        ctx.copy_notes = []
        for instance, status in samples.items():
            name = instance or "host"
            if not status:
                failures.append(f"{name} did not answer the final status request")
                continue
            unverified = status.get("unverified_callers")
            if type(unverified) is not int or unverified < 0:
                gaps.append(f"{name} unverified_callers={unverified!r}")
            elif unverified:
                failures.append(f"{name} unverified_callers={unverified}")
            report = status.get("copy_waits")
            log(f"{name} copy_waits: {report}")
            count = report.get("timeouts") if isinstance(report, dict) else None
            if type(count) is not int or count < 0:
                gaps.append(f"{name} missing final copy counters")
            elif count:
                stop = getattr(ctx, "host_stop", None) if ctx.game(instance) is ctx.guest else None
                reveals, waits = _reveals(ctx, instance), _clip_waits(ctx, instance)
                excused, stopped, indoors, in_line, late = population.late_reveals(
                    count, reveals, _loads(ctx, samples), host_stop=stop, waits=waits)
                for line in population.describe_waits(reveals[-count:], waits):
                    log(f"{name} {line}")
                for when, copy, reason in stopped:
                    note = (f"guest showed the stopped host's copy {copy} waiting for {reason} at {when} "
                            f"({when - stop[1]:+d} ms from resume, stop {stop[0]} to {stop[1]})")
                    log(note)
                    ctx.copy_notes.append(note)
                if excused:
                    note = (f"{name} showed {len(excused)} copies after a load before their place came: "
                            + ", ".join(copy for _, copy, _ in excused))
                    log(note)
                    ctx.copy_notes.append(note)
                if indoors:
                    note = (f"{name}'s player had gone inside before {len(indoors)} outdoor NPCs could be shown unposed: "
                            + ", ".join(copy for _, copy, _ in indoors))
                    log(note)
                    ctx.copy_notes.append(note)
                if in_line:
                    note = (f"{name} had {len(in_line)} late copies ready within a second of their own time, after waiting in "
                            "Skyrim's file line: " + ", ".join(f"{copy} {waited} ms" for _, copy, waited in in_line))
                    log(note)
                    ctx.copy_notes.append(note)
                if late:
                    failures.append(f"{name} revealed {len(late)} late (one-second copy deadline): " + ", ".join(late))
        if failures:
            raise ctx.failure("native checks: " + " | ".join(failures + gaps))
        if gaps:
            raise Inconclusive("native checks: " + " | ".join(gaps))

    def comparison_checks(ctx, known_world, own_checks=False, host_moving=False):
        """The end comparison. own_checks (the tag `own-checks`): the flow's own expects judge its subject, and the
        rest of a live place (walking animals, what each game created) is logged, not failed. host_moving (the tag
        `host-moving-bodies`, a scene Skyrim keeps in motion): a body still awake on the host at the deadline is
        listed in ctx.not_compared instead of failing (check_world)."""
        until(ctx, "the guest follows the host's weather and calendar", ctx.world_sync_problems, lambda differences: differences, 5)
        if problems := ctx.check_desync(known=getattr(ctx, "SCENE_KNOWN", ())):
            if not own_checks:
                raise ctx.failure("desync afterwards: " + " | ".join(problems))
            log("desync afterwards, outside this flow's own checks: " + " | ".join(problems))
        if dialogue := ctx.check_dialogue_trace():
            raise ctx.failure("the menus differ in a conversation: " + " | ".join(dialogue[:6]))
        if world := ctx.check_world(known_world | getattr(ctx, "SCENE_KNOWN_WORLD", set()), host_moving=host_moving):
            described = f"world differs afterwards ({len(world)} references): " + " | ".join(describe_world_differences(world, 20))
            if not own_checks:
                raise ctx.failure(described)
            log(described + " (outside this flow's own checks)")

    def keep_failure(ctx, name, error, *, directory=None):
        """Persist original evidence before the runner restores the fixture."""
        if not getattr(error, "status", None):
            error.status = {}
            for game in ctx.games:
                with contextlib.suppress(Exception):
                    error.status[game.name] = game.read_status()
        directory = directory or vars(ctx).get("run_dir")
        if directory is None:
            directory = TEST_HOME / "results" / f"{time.strftime('%Y%m%d-%H%M%S')}-{uuid.uuid4().hex[:6]}"
            directory.mkdir(parents=True)
        path = directory / "at-failure.json"
        path.write_text(json.dumps({"name": name, "phase": getattr(error, "phase", None) or ctx.phase,
                                    "checkpoint": getattr(error, "checkpoint", None) or ctx.CURRENT_STEP["description"],
                                    "error": str(error),
                                    "controls": controls.evidence(ctx, ctx.control_start),
                                    "machine": machine_reading(),
                                    "status": error.status}, indent=2) + "\n")
        log(f"Failure evidence: {path}")
        return path

    def run_flow(ctx, name, known_world, *, until_fail=False, watch_graphs=True, shared_graph_watch=None,
                 recording=False, index=0, first=True):
        """Batch setup and restoration. The actor and world comparisons run before restoring anything."""
        flow = ctx.registry.launches[name]
        known_world = set(map(tuple, known_world)) if isinstance(known_world, list) else known_world or set()
        ctx.SCENE_KNOWN_WORLD = set()
        replay_marks = None
        watch = None

        def setup(run):
            nonlocal replay_marks, watch
            if flow.fixture == "saved-story":
                homes = [ctx.load_home(game.name) for game in ctx.games]
                if not all(home and home.get("cell_name") is None and home.get("world", {}).get("live") for home in homes):
                    raise Inconclusive("this flow requires duo --save with its documented story save")
            run.known_locks = ctx.lock_order_reports()
            ctx.check_dialogue_trace()  # From here on, only this flow's conversations.
            replay_marks = ctx.replay_refusals_mark()
            ctx.flow_started = time.time()
            if watch_graphs:
                if shared_graph_watch is None:
                    watch = ctx.graph_watch_start()
                else:
                    ctx.graph_watch_resume(shared_graph_watch)
                    watch = shared_graph_watch

        def stop_watch():
            if watch is not None:
                stop = ctx.graph_watch_stop if shared_graph_watch is None else ctx.graph_watch_pause
                if apart := stop(watch):
                    log(f"copies' graphs, owner against copy: {apart}")
                    sample(ctx, "animation graph watch", apart)

        def comparison(run):
            if one_sided := ctx.head_track_one_sided_line():
                log(f"head targets read on one game only: {one_sided}")
                sample(ctx, "head targets read on one game only", one_sided)
            ctx.not_compared, ctx.loosened = [], []
            try:
                ctx.comparison_checks(known_world, own_checks="own-checks" in flow.tags,
                                      host_moving="host-moving-bodies" in flow.tags)
            finally:
                if not_compared := list(getattr(ctx, "not_compared", None) or []):
                    note = f"{len(not_compared)} not compared, still moving on the host: " + ", ".join(not_compared)
                    log(note)
                    run.result.notes.append(note)
                if loosened := list(getattr(ctx, "loosened", None) or []):
                    note = (f"{len(loosened)} compared loosely, no game moved them (within {UNMOVED_TOLERANCE:g} units, any turn): "
                            + ", ".join(loosened[:20]) + (f" (+{len(loosened) - 20} more)" if len(loosened) > 20 else ""))
                    log(note)
                    run.result.notes.append(note)

        def restore():
            if leftovers := ctx.settle_baseline():
                raise ctx.failure("left behind: " + " | ".join(leftovers))
            if world := ctx.check_world(known_world):
                raise ctx.failure("world left different: " + " | ".join(describe_world_differences(world, 20)))
            return True

        def leave_scene(run):
            # Open scenes have their own baseline. The next flow may need a new launch.
            try:
                ctx.forget_scene()
                if not (leftovers := ctx.settle_baseline(timeout=20.0)):
                    return True
                note = "the scene left the games off the baseline: " + " | ".join(leftovers)
            except Exception as error:
                note = f"the scene's return home failed: {error}"
            log(note)
            run.result.notes.append(note)
            return False

        def play(run):
            run.step("setup", setup, run)
            try:
                if first and not run.result.failures:
                    run.step("startup locks", check_lock_orders, ctx, run.known_locks.values())
                if not run.result.failures:
                    run.action()
            finally:
                run.step("graphs", stop_watch)
            if replay_marks is not None:
                refused = run.step("replays", ctx.replay_refusals_line, ctx.flow_started, marks=replay_marks)
                if refused:
                    log(f"copies refused replayed animations: {refused}")
                    run.result.notes.append(str(refused))
            if not run.result.failures:
                run.step("comparison", comparison, run)
            run.save("final.json", run.inspect(ctx.games))
            if run.result.failures and until_fail:
                run.result.restored = False
                return
            restored = run.step("cleanup", leave_scene, run) if flow.fixture == "scene" else run.step("cleanup", restore)
            run.result.restored = bool(restored)
            run.step("crashes", run.crashes)

        return Attempt(ctx, name, recording).execute(play, index)

    def booted_from_save(ctx):
        """The connected pair has a saved story as its baseline."""
        return bool(ctx.booted_save())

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
            raise Inconclusive("the booted duo is not at the baseline: " + " | ".join(problems))
        return ctx.check_world()

    def save_baseline(ctx):
        """The host saves the settled baseline (BASELINE_SAVE): restore_baseline loads it after a flow that left the
        games dirty, in seconds instead of a boot. Written with home.json (duo --keep-running) and at each batch's start."""
        ctx.checkpoint(BASELINE_SAVE)

    def restore_baseline(ctx, known_world=None, reboot=True):
        """Back to the baseline after a dirty flow or a cog swap: load the baseline save (the guest loads with the
        host), else boot again. Returns (known world, how it was restored). With `known_world`, a load that leaves
        the worlds different anywhere new is no recovery. Without `reboot` that is (None, why) and the caller stops."""
        if ctx.save_file("", BASELINE_SAVE).exists():
            try:
                ctx.retry(BASELINE_SAVE)
                if not (problems := ctx.settle_baseline(timeout=20.0)):
                    world = ctx.check_world()
                    if known_world is None or not (new := world_pairs(world) - set(known_world)):
                        return world, "baseline save loaded"
                    problems = [f"world differs at {label} ({field})" for label, field in sorted(new)]
                why = "the loaded baseline save is still off the baseline: " + " | ".join(problems)
            except TestFailure as error:
                why = f"loading the baseline save failed: {error}"
            log(why)
        else:
            why = f"no {BASELINE_SAVE} save"
        if not reboot:
            return None, why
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
        loaded = any(ctx.registry.launches[name].fixture == "loaded" for name in names)
        if loaded and (len(names) != 1 or args.repeat != 1 or getattr(args, "until_fail", 0)):
            raise ctx.failure("Run one loaded-world scenario on a fresh reference.")
        quitter = getattr(args, "quit_to_desktop", None)
        if quitter and (not loaded or names[0] not in ("guest-brings-character-into-hosts-world", "party-save")):
            raise ctx.failure("--quit-to-desktop requires guest-brings-character-into-hosts-world or party-save")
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
        if names == ["placed-pickup"]:
            from .actions.pickup import PLACED_TANKARD, validate_stack
            validate_stack(ctx, pickup.get("ref", PLACED_TANKARD), pickup.get("quantity", 1))
        if len({ctx.registry.launches[name].save for name in names}) > 1:
            ctx.describe_plan(plan)
            raise Inconclusive("run scenarios requiring different saves in separate launches")
        ctx.control_start = controls.mark(ctx)
        previous = ctx.observe
        ctx.observe = getattr(args, "observe", previous)
        try:
            recording = getattr(args, "review", False)
            if loaded:
                return run_loaded(ctx, names[0], pickup, quitter, recording)
            ctx.run_selected(args, names)
        finally:
            ctx.observe = previous

    def prepare_baseline(ctx, args, names):
        # A stale launch or wrong save must not trigger a reset, save or reboot.
        boot = launch_record(ctx)
        validate_games(ctx, boot)
        for name in names:
            validate_fixture(ctx.registry.launches[name], boot)
        for game in ctx.games:
            if not game.read_status():
                raise Inconclusive(f"{game.name or 'host'} game is not running: start `{sys.argv[0]} duo --keep-running` first")
        if not all(ctx.load_home(game.name) for game in ctx.games):
            log("warning: no baseline recorded by duo; using the players' current placement")
            for game in ctx.games:
                snapshot = ctx.player_snapshot(game.name)
                ctx.reset_player(game.name, {"position": snapshot["placement"]["position"],
                                            "heading": snapshot["placement"]["rotation"][2],
                                            "equipment": sorted(i for i in snapshot.get("equipment", []) if i not in TEST_ITEMS)})
            ctx.save_home()
        ctx.upgrade_home()
        scene = any(ctx.registry.launches[name].fixture == "scene" for name in names)
        if scene and ctx.booted_from_save():
            # A save's world is live. A scene checks the games where it starts.
            baseline = ctx.check_world()
        elif problems := ctx.settle_baseline(timeout=20.0 if scene else 8.0):
            if getattr(args, "no_restart", False):
                raise Inconclusive("cannot reach the baseline before the first scenario: " + " | ".join(problems))
            log("the games are off the baseline before the first scenario (" + " | ".join(problems) + ")")
            baseline = ctx.restart_duo()
        else:
            baseline = ctx.check_world()
        ctx.save_baseline()
        if baseline:
            log("warning: the worlds differ at the baseline: " + " | ".join(describe_world_differences(baseline, 20)))
        return world_pairs(baseline)

    def run_selected(ctx, args, names):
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
        try:
            known_world = ctx.prepare_baseline(args, names)
        except Exception as error:
            # A blocked batch has one attempted start. Never credit its unplayed neighbours.
            run = Attempt(ctx, order[0], False)
            result = run.execute(lambda attempt, blocked=error: attempt.finding("baseline", blocked))
            ctx.record_flow_history(result, seed=seed)
            ctx.observe("result", name=result.name, seconds=result.seconds, result=result.text, controls=result.controls)
            log(f"=== {result.name}: {result.text}. Remaining scenarios not run: {len(order) - 1}")
            if result.verdict == "INCONCLUSIVE" and not isinstance(error, Inconclusive):
                raise Inconclusive(result.text) from error
            raise
        finally:
            ctx.phase = None
        runs = []
        restarts = []
        watch_graphs = not getattr(args, "no_graph_watch", False)
        shared_watch = ctx.graph_watch_start(paused=True) if watch_graphs else None
        first = True
        try:
            for index, name in enumerate(order):
                result = ctx.run_flow(name, known_world, until_fail=bool(until_fail), watch_graphs=watch_graphs,
                                      shared_graph_watch=shared_watch, index=index, recording=getattr(args, "review", False),
                                      first=first)
                first = False
                ctx.record_flow_history(result, shuffled=bool(args.shuffle and result.commit), seed=seed)
                runs.append((name, result.seconds, result.text))
                if result.failures:
                    ctx.CURRENT_STEP.update(result.checkpoint)
                    error = result.failures[0][1]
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
                if result.restored is None:
                    # The recorder or launch failed before the story could start.
                    runs.extend((skipped, 0.0, "NOT RUN (attempt stopped before restoration)") for skipped in order[index + 1:])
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
                        first = how == "duo booted again"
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
        if deaths := getattr(ctx, "launch_deaths", []):
            print(f"{'launch deaths (relaunched)':28s} {len(deaths)}: "
                  + ", ".join(f"{d['time']} {d['game']} ({d['signature']})" for d in deaths))
        print(f"{'total':28s} {time.monotonic() - suite_start:5.1f}s")
        if not all(passed(r) for _, _, r in runs):
            raise SystemExit(1)


REVEALED = re.compile(r"Showing copy ([0-9A-F]+) after 1 s waiting for (\w+)(?: (\(.*\)))?$")
LOADED = re.compile(r"Named \d+ of the image's \d+ created references")


def _trail(ctx, instance):
    reply = ctx.game(instance).rpc({"cmd": "log_trail", "since": 0}) or {}
    lines = reply.get("lines") if reply.get("ok") else None
    return [line for line in lines if isinstance(line, dict)] if isinstance(lines, list) else []


def _reveals(ctx, instance):
    """That game's late reveals in its plugin log: [(time_ms, copy, reason, details)], oldest first (ActorCopies::Reveal)."""
    return [(line.get("time_ms", 0), match[1], match[2], match[3] or "") for line in _trail(ctx, instance)
            if (match := REVEALED.search(str(line.get("text", ""))))]


def _clip_waits(ctx, instance):
    """Each copy's wait for its clip files, as that game's harness saw Skyrim's file line (ClipLine.h)."""
    reply = ctx.game(instance).rpc({"cmd": "clip_waits"}) or {}
    waits = reply.get("waits") if reply.get("ok") else None
    return waits if isinstance(waits, list) else []


def _loads(ctx, samples):
    """When each game finished a load (Drops' image naming runs once a load), in the log's wall-clock ms."""
    return [line.get("time_ms", 0) for instance in samples for line in _trail(ctx, instance)
            if LOADED.search(str(line.get("text", "")))]
