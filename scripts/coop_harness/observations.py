"""Observations for the co-op harness."""
import copy
import math
import os
import re
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from .checks import Missing
from .evidence import sample
from .common import (
    CRASH_REGISTER,
    DESYNC_INTERVAL,
    DESYNC_WINDOW,
    FORM_TYPE_NAMES,
    KEPT_APART,
    UNMEASURED_HOOKS,
    KNOWN_LOCK_PATTERNS,
    LOCK_PATTERN,
    ROOT,
    SYNCED_QUEST_FLAGS,
)
from .errors import Inconclusive, TestFailure
from .comparisons import (GRAPH_PAIRS_REFRESH, GraphApart, SLIDE_DISTANCE, actor_world, choose_pairs, active_states, compare_actors, add_to_trails, graph_apart_line, head_track_one_sided, dialogue_differences, drawn_walks, refused_replays,
                          sliding_actors, unwatched_games)
from .utilities import log


def lock_audit_disabled(sample):
    return isinstance(sample, dict) and sample.get("enabled") is False and sample.get("disabled_by_request") is True


def lock_audit_problem(sample):
    """An empty list is useful evidence only from a working tracker."""
    if not isinstance(sample, dict):
        return "missing lock_order status"
    if lock_audit_disabled(sample):
        return "lock audit disabled by SKYRIMCOOP_LOCKORDER=0"
    if sample.get("enabled") is not True:
        return "lock tracker unavailable, check hook installation in the plugin log"
    for field in ("report_count", "unmeasured_hooks"):
        if type(sample.get(field)) is not int or sample[field] < 0:
            return f"missing or invalid lock_order.{field}"
    if type(sample.get("stretches_overlapped")) is not bool:
        return "missing or invalid lock_order.stretches_overlapped"
    reports = sample.get("reports")
    if not isinstance(reports, list) or not all(isinstance(line, str) and LOCK_PATTERN.match(line) for line in reports):
        return "missing or invalid lock_order.reports"
    if sample["report_count"] != len(reports):
        return f"incomplete lock audit, received {len(reports)} of {sample['report_count']} reports"
    return None


def fresh_orders(reports, known):
    """A missed hook is a failure throughout. A newly attributable order is also new."""
    return [row for key, row in reports.items()
            if key not in known or key == UNMEASURED_HOOKS or (row[2] and not known[key][2])]


def check_lock_orders(ctx, new_locks):
    """A live overlap is always fatal. An unreviewed order is fatal when our code is involved."""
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

class Observations:
    def check_dialogue_trace(ctx):
        """Both games' conversations since the last take must agree (dialogue_differences): every menu in a
        conversation shows the party's list and one highlight, hidden alike while the NPC answers (shared-dialogue.md)."""
        records = {game: (ctx.player_command(game, {"cmd": "dialogue_trace"}) or {}).get("entries") or []
                   for game in ("", "client")}
        end = int(time.time() * 1e6)
        return [f"{field} at +{at:.1f}s: host {host!r} vs guest {guest!r}"
                for at, field, host, guest in dialogue_differences(records[""], records["client"], end)]

    def replay_refusals_mark(ctx):
        """(inode, size) per game's active plugin log at flow start so replay_refusals_line reads only new bytes."""
        marks = {}
        for game in ("", "client"):
            try:
                st = ctx.plugin_log(game).stat()
                marks[game] = (st.st_ino, st.st_size)
            except OSError:
                continue
        return marks

    def replay_refusals_line(ctx, since, marks=None):
        """Each game's refused replays since `since`, one line (empty when none): animations copies did not play."""
        parts = []
        for game in ("", "client"):
            path = ctx.plugin_log(game)
            lines = None
            if marks is not None and game in marks:
                mark_ino, mark_offset = marks[game]
                try:
                    st = path.stat()
                    if st.st_ino == mark_ino and st.st_size >= mark_offset:
                        with path.open("rb") as fh:
                            fh.seek(mark_offset)
                            lines = fh.read().decode(errors="replace").splitlines()
                except OSError:
                    lines = None
            if lines is None:
                lines = []
                for file in [path, *(path.with_name(f"{path.stem}.{index}{path.suffix}") for index in range(1, 4))]:
                    try:
                        lines.extend(file.read_text(errors="replace").splitlines()[-40000:])
                    except OSError:
                        continue
            for (copy_id, event), count in sorted(refused_replays(lines, since).items()):
                parts.append(f"{game or 'host'} {copy_id:08X} {event} x{count}")
        return "; ".join(parts)

    @staticmethod
    def graph_runs(actor):
        """In 3D and alive: KillImpl stops a graph's updates, and an unloaded actor's graph stands still."""
        return (actor.get("placement") or {}).get("has_3d") and not (actor.get("state") or {}).get("dead")

    def copy_pairs(ctx, games=None):
        """Each living NPC in 3D's owner and copy by form id, from each game's own world: {session id: (owner, copy)}."""
        worlds = [((game.read_status() or {}).get("world") or {}) for game in (games or (ctx.game(""), ctx.game("client")))]
        pairs, copies = {}, {}
        for world in worlds:
            for form, actor in world.items():
                session = (actor.get("mod") or {}).get("session_id", -1)
                if actor.get("role") == "copy" and session >= 0 and not actor.get("player") and ctx.graph_runs(actor):  # -1: a held copy
                    copies[session] = int(form)
        for world in worlds:
            for form, actor in world.items():
                session = (actor.get("mod") or {}).get("session_id", -1)
                if actor.get("role") == "own" and not actor.get("player") and session in copies and ctx.graph_runs(actor):
                    pairs[session] = (int(form), copies[session])
        return pairs

    def graph_watch_start(ctx, every=0.25, lasting=2.0, wanted=(), limit=None, entering=None, strict=False, paused=False):
        """Watches NPCs' graphs, owner against copy, on connections of its own until graph_watch_stop: `wanted` owner form ids,
        else every pair, the first `limit` of them if given. Only a reading of both games counts: `seen`, `changes`, `gaps`
        (the longest time between two) and `entered` (times the owner entered an active state containing `entering`)."""
        games = [copy.copy(ctx.game("")), copy.copy(ctx.game("client"))]
        for game in games:
            game.rpc_connections = {}
        stop, pause_event, wake_event, idle_event, reset_event = (
            threading.Event(), threading.Event(), threading.Event(), threading.Event(), threading.Event()
        )
        if paused:
            pause_event.set()
            idle_event.set()
        apart, started, actors = GraphApart(lasting, strict), time.time(), set()
        seen, state = {}, {"error": None}  # owner -> [first read, last read, reads]; why it stopped
        changes, last_owner, gaps, entered, failed = {}, {}, {}, {}, {}

        def read(game, form):
            return active_states((game.rpc({"cmd": "graph_state", "actor": form}) or {}).get("state", ""))

        def watch():
            pairs, refreshed, pinned = [], 0.0, set()
            with ThreadPoolExecutor(1) as other:
                while not stop.is_set():
                    if pause_event.is_set():
                        idle_event.set()
                        wake_event.wait(0.25)
                        wake_event.clear()
                        continue
                    idle_event.clear()
                    if reset_event.is_set():
                        reset_event.clear()
                        pairs, refreshed, pinned = [], 0.0, set()
                        last_owner.clear()
                    if time.time() - refreshed > GRAPH_PAIRS_REFRESH:
                        found = list(ctx.copy_pairs(games).values())
                        pinned = choose_pairs(found, wanted, limit, pinned)
                        pairs, refreshed = [pair for pair in found if pair[0] in pinned], time.time()
                        actors.update(owner for owner, _ in pairs)
                        watch_state["apart"].keep_only(owner for owner, _ in pairs)
                    for owner, copy_form in pairs:
                        if stop.is_set() or pause_event.is_set():
                            break
                        reading = other.submit(read, games[1], copy_form)
                        now = time.time()
                        owner_states, copy_states = read(games[0], owner), reading.result()
                        watch_state["apart"].observe(owner, owner_states, copy_states, now)
                        if owner_states is None or copy_states is None:
                            failed[owner] = failed.get(owner, 0) + 1
                            continue
                        if owner in last_owner:
                            if owner_states != last_owner[owner]:
                                changes[owner] = changes.get(owner, 0) + 1
                            if entering and any(entering in s for s in owner_states - last_owner[owner]):
                                entered[owner] = entered.get(owner, 0) + 1
                        last_owner[owner] = owner_states
                        first, last, reads = seen.get(owner, (now, now, 0))
                        gaps[owner] = max(gaps.get(owner, 0.0), now - last)
                        seen[owner] = (first, now, reads + 1)
                    idle_event.set()
                    if not pause_event.is_set():
                        wake_event.wait(every)
                        wake_event.clear()

        def guarded():
            try:
                watch()
            except Exception as error:  # a check's own failure says so, it never fails the flow
                log(f"graph watch stopped: {error}")
                state["error"] = str(error)
                watch_state["apart"].keep_only(())  # the gap is no evidence: each run ends at its last reading apart
            finally:
                idle_event.set()
                for game in games:
                    game.close()

        watch_state = {
            "apart": apart, "started": started, "actors": actors, "seen": seen, "state": state,
            "changes": changes, "gaps": gaps, "entered": entered, "failed": failed,
            "stop": stop, "pause": pause_event, "wake": wake_event, "idle": idle_event, "reset": reset_event,
            "lasting": lasting, "strict": strict,
        }
        thread = threading.Thread(target=guarded, daemon=True, name="graph-watch")
        watch_state["thread"] = thread
        thread.start()
        return watch_state

    def graph_watch_resume(ctx, watch):
        """Resets the window and resumes polling on a batch-shared watcher."""
        watch["apart"] = GraphApart(watch["lasting"], watch["strict"])
        watch["started"] = time.time()
        watch["reset"].set()
        watch["pause"].clear()
        watch["wake"].set()

    def graph_watch_pause(ctx, watch):
        """Pauses a batch-shared watcher and returns the runs apart since resume."""
        watch["pause"].set()
        watch["wake"].set()
        watch["idle"].wait(5.0)
        return graph_apart_line(watch["apart"], watch["started"])

    def graph_watch_stop(ctx, watch):
        """The runs apart since graph_watch_start, as one log line ('' if it read nothing)."""
        watch["stop"].set()
        watch["wake"].set()
        watch["thread"].join(10)
        return graph_apart_line(watch["apart"], watch["started"])

    def head_track_one_sided_line(ctx):
        """Who has a head target read on one game only, as one log line: each game's gate is its own (distance, camera)."""
        try:
            worlds = {name: (ctx.game(instance).read_status() or {}).get("world") or {} for name, instance in (("host", ""), ("client", "client"))}
            return "; ".join(head_track_one_sided(worlds))
        except Exception as error:  # a log line's own failure never fails the flow
            return f"not read: {error}"

    def find_desyncs(ctx, trails=None, *, observed=None):
        """Compares both games once. Returns a list of (key, message). `trails` (lasting_desyncs) gathers each owner's
        positions as it goes."""
        try:
            worlds = {game.name or "host": actor_world(game.name or "host", game.read_status(live=True))
                      for game in ctx.games}
        except Missing as error:
            raise Inconclusive(str(error)) from error
        recent = add_to_trails(trails, worlds, time.monotonic()) if trails is not None else None
        if observed is not None:
            observed.update(worlds)
        return compare_actors(worlds, recent)

    def lasting_desyncs(ctx, samples=int(DESYNC_WINDOW / DESYNC_INTERVAL) + 1, interval=DESYNC_INTERVAL, known=()):
        """{key: message}: only differences seen in every sample count (copies legitimately lag for a moment), without
        the `known` keys (a scene's own start: ReproActions.scene)."""
        persistent, trails, observed = None, {}, {}
        for index in range(samples):
            current = {k: v for k, v in ctx.find_desyncs(trails, observed=observed) if k not in known}
            persistent = current if persistent is None else {k: v for k, v in current.items() if k in persistent}
            if not persistent:
                break
            if index + 1 < samples:
                time.sleep(interval)
        if persistent is None:
            raise Inconclusive("no actor comparison requested")
        # A settling difference is not a finding. Keep full actor rows for the ones that lasted.
        links = {game: {form: (row["role"], row["mod"]["session_id"], row["mod"]["life"])
                        for form, row in world.items()} for game, world in observed.items()}
        show = persistent and getattr(ctx, "phase", None) == "comparison"
        sample(ctx, "owners and copies", observed if show else links, persistent.values(), polls=index + 1)
        return persistent

    def check_desync(ctx, samples=int(DESYNC_WINDOW / DESYNC_INTERVAL) + 1, interval=DESYNC_INTERVAL, known=()):
        return list(ctx.lasting_desyncs(samples, interval, known).values())

    def check_gait(ctx, seconds=2.0, walked=None):
        """Actors that moved over the last seconds without walking (sliding, or in slow motion) while drawn, on either
        game: ["[client] copy 0001348C Faendal moved 160 units in 2s, its feet 2 (...)", ...]. A culled actor's skeleton
        keeps its last pose (docs/re/systems/actor-movement.md), so GaitWatch counts drawn frames only. `walked`
        ({game: units}) keeps the farthest drawn walk each game saw: the check's evidence it saw anything."""
        problems = []
        for game in ("", "client"):
            world = (ctx.game(game).read_status() or {}).get("world") or {}
            gait = ctx.player_command(game, {"cmd": "gait", "seconds": seconds})["actors"]
            if walked is not None:
                walked[game or "host"] = max([walked.get(game or "host", 0.0)] + list(drawn_walks(gait).values()))
            for actor, (travelled, feet) in sorted(sliding_actors(gait).items()):
                entry = world.get(str(actor)) or {}
                name = (entry.get("identity") or {}).get("name") or "?"
                mod = entry.get("mod") or {}
                steps = gait[str(actor)]
                problems.append(f"[{game or 'host'}] {entry.get('role') or 'actor'} {actor:08X} {name} moved {travelled:.0f} units "
                                f"in {seconds:.0f}s, its feet {feet:.0f} (drawn steps {steps['frames']}, culled "
                                f"{steps.get('hidden_frames', 0)}, process level {mod.get('process_level')}, "
                                f"package {mod.get('package_type')})")
        return problems

    def gait_after_arrival(ctx, cell, seconds=12.0, walked=None):
        """The party arrives in `cell`, then for `seconds` every 2 s check_gait on both games: the first problem of
        each actor seen (empty if every actor that moved walked). Without `walked`, a game where no actor walked in
        view is a problem too (an all-culled window shows nothing); with it ({game: units}), the caller judges that."""
        ctx.both_go(cell)
        seen, own = {}, walked is None
        walked = {} if own else walked
        started = time.monotonic()
        sampled = started
        def observed():
            nonlocal sampled
            now = time.monotonic()
            if now - sampled >= 2.0:
                for problem in ctx.check_gait(walked=walked):
                    seen.setdefault(problem.split(" moved ")[0], problem)
                sampled = now
            return now - started >= seconds
        ctx.wait_for(f"walking observations complete in {cell}", observed, seconds + 3)
        return list(seen.values()) + (ctx.unwatched(walked) if own else [])

    def unwatched(ctx, walked):
        """A problem for each game whose gait readouts never showed a drawn walk (check_gait's `walked`)."""
        return [f"[{game}] no actor walked {SLIDE_DISTANCE:.0f} units in view: nothing was checked"
                for game in unwatched_games(walked)]

    def known_lock_patterns(ctx):
        try:
            lines = KNOWN_LOCK_PATTERNS.read_text().splitlines()
        except OSError:
            return set()
        patterns = {line.split("#")[0].strip() for line in lines} - {""}
        # "A vs B" and "B vs A" are one pair: the checker names whichever thread it met first.
        return patterns | {" vs ".join(reversed(p.split(" vs "))) for p in patterns if " vs " in p}

    def lock_order_reports(ctx, samples=None):
        """{sites: (game, report, ours)} over both games, without reviewed patterns."""
        known = ctx.known_lock_patterns()
        found = {}
        for name in (("", "client") if samples is None else samples):
            game = ctx.game(name)
            status = game.read_status() if samples is None else samples[name]
            sample = (status or {}).get("lock_order")
            # A worker may have reserved a report just before its text was published.
            if (isinstance(sample, dict) and isinstance(sample.get("reports"), list)
                    and type(sample.get("report_count")) is int and sample["report_count"] > len(sample["reports"])):
                sample = (game.read_status(live=True) or {}).get("lock_order")
            if issue := lock_audit_problem(sample):
                if lock_audit_disabled(sample):
                    log(f"[{name or 'host'}] {issue}")
                    continue
                if isinstance(sample, dict) and sample.get("enabled") is False:
                    raise ctx.failure(f"[{name or 'host'}] {issue}")
                raise Inconclusive(f"[{name or 'host'}] {issue}")
            # Kept apart stands only while the two stretches never ran at once in that game (lock-order.md).
            overlapped = sample["stretches_overlapped"]
            if unmeasured := sample["unmeasured_hooks"]:
                found.setdefault(UNMEASURED_HOOKS, (name or "host", f"{unmeasured} pass-through hooks not measured "
                                                      "(LockOrder::IgnoreFrames: no unwind entry of their own)", True))
            for report in sample["reports"]:
                match = LOCK_PATTERN.match(report)
                sites = match.group(3)
                # A live overlap is never a reviewed pattern: its own key. Kept apart is its own key too, and not ours to fail.
                kept_apart = not overlapped and KEPT_APART in report[:len("[ours] ") + len(KEPT_APART)]
                if match.group(2).startswith("live"):
                    sites = "live: " + sites
                elif sites in known:
                    continue
                elif kept_apart:
                    sites = "kept apart: " + sites
                # A matching engine-only report in the other game cannot clear our attribution.
                ours = bool(match.group(1)) and not kept_apart
                if sites not in found or (ours and not found[sites][2]):
                    found[sites] = (name or "host", report, ours)
        return found

    def new_lock_orders(ctx, known):
        """lock_order_reports' (game, report, ours) since a baseline of them; an unmeasured hook stays a failure throughout."""
        return fresh_orders(ctx.lock_order_reports(), known)

    def save_file(ctx, instance, name):
        _game = ctx.game(instance)
        return _game.my_games / "Saves" / f"{name}.ess"

    def save_game(ctx, instance, name):
        """`save <name>` in that game; returns where its .ess lands (wait for it with saves_written)."""
        _game = ctx.game()
        path = ctx.save_file(instance, name)
        for stale in (path, path.with_suffix(".skse")):
            stale.unlink(missing_ok=True)
        ctx.console_on(instance, f"save {name}")
        return path

    def saves_written(ctx, *paths):
        """A wait_for predicate: every save exists, with its co-save, and is the same size twice 0.5s apart."""
        seen = {}
        def written():
            sizes = tuple(p.stat().st_size if p.exists() and p.with_suffix(".skse").exists() else -1 for p in paths)
            if -1 in sizes or seen.get("sizes") != sizes:
                seen.update(sizes=sizes, since=time.monotonic())
                return False
            return time.monotonic() - seen["since"] >= 0.5
        return written

    def save_both(ctx, name, noise_seconds, save_diff, guest_leaves=False):
        """Both games saved as `name`, and with `noise_seconds` the host's noise (save_diff.noise_from). A guest in a
        session saves nothing (SaveService): with guest_leaves it leaves first and saves its world as it left it."""
        _game = ctx.game()
        if ctx.game_state("client").get("online"):
            if not guest_leaves:
                raise ctx.failure("[client] a guest saves nothing in a session (SaveService): leave first to compare saves")
            ctx.player_command("client", {"cmd": "disconnect"})
            ctx.wait_for("[client] left the session, to save its world", lambda: not ctx.game_state("client").get("online"), 15)
        host, client = ctx.save_game("", name), ctx.save_game("client", name)
        ctx.wait_for("both saves written", ctx.saves_written(host, client), 60)
        noise = None
        if noise_seconds:
            # The same game again: what changes on its own in that time is noise, not drift.
            started = time.monotonic()
            ctx.wait_for(f"{noise_seconds:.0f}s of play", lambda: time.monotonic() - started >= noise_seconds, noise_seconds + 5)
            again = ctx.save_game("", name + "-again")
            ctx.wait_for("the second host save written", ctx.saves_written(again), 60)
            noise = save_diff.noise_from(host, again)
        return host, client, noise

    def quest_snapshot(ctx, instance, quest):
        """One quest as that game holds it now (harness `quest`): flags, stage, done stages, objectives, fills."""
        _game = ctx.game(instance)
        response = _game.rpc({"cmd": "quest", "quest": quest}) or {}
        if not response.get("ok"):
            raise ctx.failure(f"[{instance or 'host'}] quest {quest:08X}: {response.get('error', 'no answer')}")
        return {"flags": response["flags"], "stage": response["current_stage"],
                "done": sorted(stage for stage, done in response["stages"] if done),
                "objectives": {index: state for index, state in response["objectives"] if state},
                "aliases": {a["id"]: (a["ref"], a["name"]) for a in response["aliases"]},
                "bases": {a["id"]: a.get("base", 0) for a in response["aliases"]},
                "locations": {a["id"]: a["location"] for a in response["aliases"] if a.get("location")}}

    def snapshot_differences(ctx, host, client, names):
        """What differs between the host's and the client's snapshot of one quest, readable."""
        def ref(form_id):
            return names.get(form_id, f"{form_id:08X}") if form_id else "unfilled"

        out = []
        if host["flags"] & SYNCED_QUEST_FLAGS != client["flags"] & SYNCED_QUEST_FLAGS:
            out.append(f"flags {host['flags'] & SYNCED_QUEST_FLAGS:#06x} / {client['flags'] & SYNCED_QUEST_FLAGS:#06x}")
        if host["stage"] != client["stage"]:
            out.append(f"stage {host['stage']} / {client['stage']}")
        for label, a, b in (("done only on host", host["done"], client["done"]),
                            ("done only on client", client["done"], host["done"])):
            if missing := sorted(set(a) - set(b)):
                out.append(f"{label}: {missing}")
        for index in sorted(set(host["objectives"]) | set(client["objectives"])):
            a, b = host["objectives"].get(index, 0), client["objectives"].get(index, 0)
            if a != b:
                out.append(f"objective {index}: {a} / {b}")
        for alias in sorted(set(host["aliases"]) | set(client["aliases"])):
            (a, name), (b, _) = host["aliases"].get(alias, (0, "?")), client["aliases"].get(alias, (0, "?"))
            # A reference a game created has an id of its own: not synced yet (docs/progress.md, loose ends).
            if a != b and not (a >= 0xFF000000 or b >= 0xFF000000):
                out.append(f"alias {name}: {ref(a)} / {ref(b)}")
        return out

    def travel_on_host(ctx, command):
        """A console command that moves the host far (coc): the host arrives elsewhere, the client next to it."""
        def where(instance):
            return ctx.local_player(instance).get("position")
        before = where("")
        ctx.console_on("", command)
        ctx.wait_for(f"[host] arrives after '{command}'",
                 lambda: (here := where("")) and math.dist(here, before) > 2000, 90)
        ctx.wait_for("[client] arrives with the host (the party tether)",
                 lambda: (a := where("")) and (b := where("client")) and math.dist(a, b) < 1000, 90)

    def change_log(ctx, instance):
        _game = ctx.game(instance)
        response = _game.rpc({"cmd": "change_log", "stop": True}, timeout=10) or {}
        if not response.get("ok"):
            raise ctx.failure(f"[{instance or 'host'}] change_log: {response.get('error', 'no answer (a test build?)')}")
        return response

    def print_change_rates(ctx, game, log_):
        """One game's change records per form type and flag, per second of the window."""
        sys.path.insert(0, str(ROOT / "scripts/re"))
        import save_diff
        seconds = max(log_["seconds"], 0.001)
        by_type = {}
        for bucket in log_["buckets"]:
            by_type.setdefault(FORM_TYPE_NAMES.get(bucket["type"], str(bucket["type"])), []).append(bucket)
        total = sum(b["calls"] for b in log_["buckets"])
        label = "change calls" if log_.get("includes_removals", True) else "AddChange calls (including forced)"
        print(f"\n{game}: {total} {label} in {seconds:.1f}s ({total / seconds:.1f}/s)"
              + ("  [tables full: counts are partial]" if log_.get("full") else ""))
        for name, buckets in sorted(by_type.items(), key=lambda kv: -sum(b["calls"] for b in kv[1])):
            calls = sum(b["calls"] for b in buckets)
            distinct = log_["forms"].get(str(buckets[0]["type"]), 0)
            print(f"  {name}  {calls} calls ({calls / seconds:.2f}/s), {distinct} distinct forms recorded")
            for b in sorted(buckets, key=lambda b: -b["calls"])[:10]:
                flags = "+".join(save_diff.flag_names(name, b["flags"])) or "0"
                samples = " ".join(f"{s:08X}" for s in b["samples"])
                print(f"      {b['calls']:7d} {b['calls'] / seconds:8.2f}/s  recorded {b['recorded']:7d}  "
                      f"{'forced ' if b['forced'] else ''}{flags}  e.g. {samples}")

    def run_step(ctx, step, *, _game=None):
        """A repro step: a console command, or @show / @hide a menu."""
        _game = ctx.game(_game)
        if step.startswith(("@show ", "@hide ")):
            ctx.menu(_game.name, step[6:], show=step.startswith("@show "))
            log(f"Menu: {step}")
        else:
            ctx.run_console(step, _game=_game)

    def reproduce_once(ctx, args, cell, commands, *, _game=None):
        """Fresh game in `cell`, runs the commands, waits for a crash; its report, or None."""
        _game = ctx.game(_game)
        ctx.stop_game(_game=_game)
        if args.heap_history:
            os.environ["SKYRIMCOOP_HEAP_HISTORY"] = str(args.heap_history)
        if args.watch:
            os.environ["SKYRIMCOOP_HEAP_WATCH"] = args.watch
        if args.quarantine:
            os.environ["SKYRIMCOOP_HEAP_QUARANTINE"] = str(args.quarantine)
        if args.guard:
            os.environ["SKYRIMCOOP_HEAP_GUARD"] = args.guard
        if args.probe:
            os.environ["SKYRIMCOOP_PROBE"] = args.probe
        args.cell, args.save = cell, None
        run_dir = ctx.new_run_dir("repro")
        before = set(ctx.crash_logs(""))
        started = time.monotonic()
        try:
            ctx.launch(args, run_dir, _game=_game)
            try:
                for command in commands:
                    ctx.run_step(command, _game=_game)
                    time.sleep(3)
            except TestFailure:
                if not set(ctx.crash_logs("")) - before:  # a crash mid-command is the expected outcome
                    raise
            deadline = time.monotonic() + args.wait
            while time.monotonic() < deadline and not set(ctx.crash_logs("")) - before:
                time.sleep(0.5)
            new = sorted(set(ctx.crash_logs("")) - before)
            ctx.KNOWN_CRASHES[""].update(new)
            # The crash handler's part of the plugin log is complete once the game is gone.
            if new:
                ctx.wait_for("Waiting for the crashed game to exit", lambda: not ctx.prefix_processes(_game=_game), 30, _game=_game)
        finally:
            ctx.stop_game(_game=_game)
            ctx.collect_logs(run_dir, _game=_game)
            os.environ.pop("SKYRIMCOOP_HEAP_HISTORY", None)
            os.environ.pop("SKYRIMCOOP_HEAP_WATCH", None)
            os.environ.pop("SKYRIMCOOP_HEAP_QUARANTINE", None)
            os.environ.pop("SKYRIMCOOP_HEAP_GUARD", None)
            os.environ.pop("SKYRIMCOOP_PROBE", None)
        ctx.KNOWN_CRASHES[""].update(ctx.crash_logs(""))
        if not new:
            return None
        log(f"Crashed {time.monotonic() - started:.0f}s after launch (logs in {run_dir})")
        return new[-1]

    def crash_registers(ctx, crash_log):
        """The crash's registers that hold heap-like addresses (not the game's image, not small numbers)."""
        registers = {}
        for line in crash_log.read_text(errors="replace").splitlines():
            match = CRASH_REGISTER.match(line)
            value = int(match.group(2), 16) if match else 0
            if match and match.group(1) not in ("RSP", "R11") and 0x100000 < value < 0x7FF000000000 \
                    and not 0x140000000 <= value < 0x150000000:
                registers[match.group(1)] = value
        return registers


REVEALED = re.compile(r"Showing copy ([0-9A-F]+) after 1 s waiting for (\w+)(?: (\(.*\)))?$")
LOADED = re.compile(r"Named \d+ of the image's \d+ created references")


def _trail(game):
    reply = game.rpc({"cmd": "log_trail", "since": 0}) or {}
    lines = reply.get("lines") if reply.get("ok") else None
    return [line for line in lines if isinstance(line, dict)] if isinstance(lines, list) else []


def late_copies(game):
    """That game's late reveals in its plugin log: [(time_ms, copy, reason, details)], oldest first (ActorCopies::Reveal)."""
    return [(line.get("time_ms", 0), match[1], match[2], match[3] or "") for line in _trail(game)
            if (match := REVEALED.search(str(line.get("text", ""))))]


def clip_waits(game):
    """Each copy's wait for its clip files, as that game's harness saw Skyrim's file line (ClipLine.h)."""
    reply = game.rpc({"cmd": "clip_waits"}) or {}
    waits = reply.get("waits") if reply.get("ok") else None
    return waits if isinstance(waits, list) else []


def finished_loads(game):
    """When that game finished a load (Drops' image naming runs once a load), in the log's wall-clock ms."""
    return [line.get("time_ms", 0) for line in _trail(game)
            if LOADED.search(str(line.get("text", "")))]
