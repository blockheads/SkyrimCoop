"""The shared duo: its lock, its queue, the second pair and the reminders."""
import contextlib
import io
import json
import os
import subprocess
import signal
import time
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

from coop_harness import Session
from coop_harness.common import WINDOWS
from coop_harness.errors import TestFailure
from coop_harness.game import Game


CONTENDER = """
import sys
sys.path.insert(0, sys.argv[1])
from coop_harness.duo_lock import DuoLock
home, worktree, name, stops = sys.argv[2:6]
def stop(command, holder_worktree):
    open(stops, "a").write(holder_worktree + "\\n")
    return True
lock = DuoLock(home, worktree, name, stop=stop)
print("role", lock.acquire(name, timeout=60), flush=True)
sys.stdin.readline()
lock.release("done")
print("released", flush=True)
"""


@unittest.skipIf(WINDOWS, "the duo lock is Linux-only (fcntl)")
class DuoLockTests(unittest.TestCase):
    """The duo's lock (coop_harness/duo_lock.py) with contending processes in a temp home and fake games."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        self.stops = self.home / "stops.txt"
        self.script = self.home / "contender.py"
        self.script.write_text(CONTENDER)

    def lock(self, worktree="/wt/main", name="main", **kwargs):
        from coop_harness.duo_lock import DuoLock
        lock = DuoLock(self.home, worktree, name, out=io.StringIO(), **kwargs)
        self.addCleanup(lock.release)
        return lock

    def test_a_hold_freed_elsewhere_is_claimed_again(self):
        """An MCP session's hold freed by this checkout's `stop` (or a flow's end): its next claim holds again
        instead of trusting its stale role (the harness then refused its commands: 'holds no duo')."""
        session = self.lock()
        self.assertEqual(session.acquire("repro", timeout=1), "holder")
        with self.lock()._state() as state:
            state["holder"] = None  # as release_checkout leaves it
        self.assertFalse(session.still_held())
        self.assertEqual(session.acquire("repro", timeout=1), "holder")
        self.assertTrue(session.still_held())

    def contender(self, name):
        """Another agent's process wanting the duo, from its own worktree."""
        process = subprocess.Popen([sys.executable, str(self.script), str(Path(__file__).resolve().parent.parent),
                                    str(self.home), f"/wt/{name}", name, str(self.stops)],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        self.addCleanup(self.end, process)
        return process

    @staticmethod
    def end(process):
        if process.poll() is None:
            process.kill()
        process.wait()
        for pipe in filter(None, (process.stdin, process.stdout)):
            with contextlib.suppress(OSError):
                pipe.close()

    @staticmethod
    def line(process, timeout=10):
        """The process's next output line, or None if it printed none in time (it is still waiting)."""
        import select
        ready, _, _ = select.select([process.stdout], [], [], timeout)
        return process.stdout.readline().strip() if ready else None

    def until(self, condition, what):
        import time
        deadline = time.monotonic() + 10
        while not condition():
            if time.monotonic() > deadline:
                self.fail(f"never happened: {what}")
            time.sleep(0.02)

    def queue(self):
        return [entry["name"] for entry in self.lock().status()["queue"]]

    def holder(self):
        holder = self.lock().status()["holder"]
        return holder and holder["name"]

    def test_two_processes_contend_and_the_second_gets_it_when_the_first_releases(self):
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        second = self.contender("second")
        self.until(lambda: self.queue() == ["second"], "second queued")
        self.assertIsNone(self.line(second, timeout=0.3))
        first.stdin.write("\n")
        first.stdin.flush()
        self.assertEqual(self.line(first), "released")
        self.assertEqual(self.line(second), "role holder")
        self.assertEqual(self.holder(), "second")
        self.assertFalse(self.stops.exists())  # a release, not a takeover: nothing to stop
        log = (self.home / "DUO.md").read_text()
        self.assertIn("first (/wt/first): first. done", log)
        self.assertIn("## Now\n\nsecond (worktree /wt/second)", log)

    def test_waiters_get_it_in_arrival_order(self):
        holder = self.contender("holder")
        self.assertEqual(self.line(holder), "role holder")
        waiters = []
        for name in ("b", "c", "d"):
            waiters.append(self.contender(name))
            self.until(lambda name=name: self.queue()[-1:] == [name], f"{name} queued")
        self.assertEqual(self.queue(), ["b", "c", "d"])
        previous = holder
        for waiter in waiters:
            previous.stdin.write("\n")
            previous.stdin.flush()
            self.assertEqual(self.line(waiter), "role holder")
            previous = waiter
        self.assertEqual(self.queue(), [])

    def test_a_killed_holder_frees_it_and_the_next_stops_its_games(self):
        victim = self.contender("victim")
        self.assertEqual(self.line(victim), "role holder")
        heir = self.contender("heir")
        self.until(lambda: self.queue() == ["heir"], "heir queued")
        victim.kill()
        self.assertEqual(self.line(heir), "role holder")
        self.assertEqual(self.stops.read_text(), "/wt/victim\n")
        self.assertIn("Stale (process ended); games stopped, taken over by heir", (self.home / "DUO.md").read_text())

    def test_a_dead_pid_in_the_state_is_taken_over_after_its_fake_game_is_stopped(self):
        import json
        import time
        game = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
        self.addCleanup(self.end, game)
        (self.home / "duo.json").write_text(json.dumps({"holder": {
            "id": "old", "name": "gone", "worktree": "/wt/gone", "pid": 999999, "since": time.time() - 9000,
            "what": "scenario x", "token": str(self.home / "duo-tokens/old.lock"), "stop": ["stop-gone"]}, "queue": []}))
        stopped = []

        def stop(command, worktree):
            stopped.append((command, worktree))
            game.kill()
            return game.wait() is not None

        lock = self.lock("/wt/new", "new", stop=stop)
        self.assertEqual(lock.acquire("a repro", wait=False), "holder")
        self.assertIsNotNone(game.poll())
        # The stale holder's checkout is gone: this checkout's stop path runs instead of its own.
        self.assertEqual(stopped, [(lock.stop_command, "/wt/gone")])
        self.assertEqual(self.holder(), "new")

    def test_a_stale_holder_whose_games_will_not_stop_is_not_taken_over(self):
        from coop_harness.duo_lock import DuoBusy
        victim = self.contender("victim")
        self.assertEqual(self.line(victim), "role holder")
        victim.kill()
        victim.wait()
        lock = self.lock("/wt/new", "new", stop=lambda command, worktree: False)
        with self.assertRaisesRegex(DuoBusy, "would not stop"):
            lock.acquire("x", wait=False)
        self.assertEqual(self.queue(), [])

    def test_the_same_checkout_joins_the_hold_and_others_wait(self):
        from coop_harness.duo_lock import DuoBusy
        holder = self.lock("/wt/a", "a")
        self.assertEqual(holder.acquire("duo --keep-running"), "holder")
        joiner = self.lock("/wt/a", "a")
        self.assertEqual(joiner.acquire("scenario x"), "joined")
        with self.assertRaisesRegex(DuoBusy, "held by a .*number 1 in the queue"):
            self.lock("/wt/b", "b").acquire("y", wait=False)
        self.assertEqual(self.queue(), [])  # no place kept without keep_place
        holder.release("done")
        self.assertEqual(self.holder(), None)

    def test_an_mcp_session_holds_it_across_calls_until_duo_stop(self):
        from coop_harness.actions import repro
        session = Session()
        self.addCleanup(session.close)
        session.DUO_LOCK = self.lock("/wt/mcp", "repro-mcp")
        self.assertEqual(session.duo_claim("repro-mcp", "repro session in QASmoke"), "holder")
        self.assertEqual(session.duo_claim("repro-mcp", "again"), "holder")  # a later call: still ours
        other = self.contender("other")
        self.until(lambda: self.queue() == ["other"], "other queued")
        with patch.object(Session, "stop_duo") as stop, patch.object(repro.ReproActions, "our_skyrims", return_value=[]):
            self.assertEqual(session.duo_free("repro-mcp", "done"), "freed")
        stop.assert_called_once()
        self.assertEqual(self.line(other), "role holder")
        with self.assertRaisesRegex(TestFailure, "not ours to stop"), patch.object(Session, "stop_duo") as stop:
            session.duo_free("repro-mcp", "again")
        stop.assert_not_called()

    def test_a_busy_mcp_start_keeps_its_place_for_the_next_call(self):
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        session = Session()
        self.addCleanup(session.close)
        session.DUO_LOCK = self.lock("/wt/mcp", "repro-mcp")
        with self.assertRaisesRegex(TestFailure, "number 1 in the queue"):
            session.duo_claim("repro-mcp", "x", wait_seconds=0, keep_place=True)
        late = self.contender("late")
        self.until(lambda: self.queue() == ["repro-mcp", "late"], "late queued behind the session")
        first.stdin.write("\n")
        first.stdin.flush()
        self.assertEqual(session.duo_claim("repro-mcp", "x", wait_seconds=10, keep_place=True), "holder")
        self.assertIsNone(self.line(late, timeout=0.3))

    def age_place(self, name, seconds):
        """Backdates a queue place's last poll, as if its owner had gone quiet."""
        with self.lock()._state() as state:
            for entry in state["queue"]:
                if entry["name"] == name:
                    entry["polled"] -= seconds

    def test_duo_free_on_a_queue_place_leaves_the_queue_and_stops_nothing(self):
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        session = Session()
        self.addCleanup(session.close)
        session.DUO_LOCK = self.lock("/wt/mcp", "repro-mcp")
        with self.assertRaisesRegex(TestFailure, "number 1 in the queue"):
            session.duo_claim("repro-mcp", "x", wait_seconds=0, keep_place=True)
        self.contender("late")
        self.until(lambda: self.queue() == ["repro-mcp", "late"], "late queued behind the session")
        with patch.object(Session, "stop_duo") as stop:
            self.assertEqual(session.duo_free("repro-mcp", "done"), "left the queue, was number 1")
        stop.assert_not_called()
        self.assertEqual(self.queue(), ["late"])
        self.assertEqual(self.holder(), "first")
        self.assertIsNone(session.DUO_LOCK.role)

    def test_a_queue_head_that_stopped_polling_is_skipped(self):
        from coop_harness.duo_lock import DuoBusy
        with patch.dict(os.environ, {"COOP_DUO_POLL_SECONDS": "0.1"}):
            first = self.contender("first")
            self.assertEqual(self.line(first), "role holder")
            head = self.lock("/wt/head", "head")
            with self.assertRaises(DuoBusy):
                head.acquire("x", wait=False, keep_place=True)  # alive, and never calls again
            behind = self.contender("behind")
        self.until(lambda: self.queue() == ["head", "behind"], "behind queued")
        first.stdin.write("\n")
        first.stdin.flush()
        self.assertEqual(self.line(first), "released")
        self.assertIsNone(self.line(behind, timeout=0.5))  # the head's turn: it may still call
        self.age_place("head", 600)
        self.assertEqual(self.line(behind), "role holder")
        self.assertEqual(self.queue(), [])
        self.assertIn("head (/wt/head): x. Dropped from the queue: no poll for 10m", (self.home / "DUO.md").read_text())
        self.assertIsNone(head.poll_place())
        with self.assertRaisesRegex(DuoBusy, "number 1 in the queue"):  # back, at the end
            head.acquire("x", wait=False, keep_place=True)

    def test_a_waiter_still_polling_keeps_its_place(self):
        from coop_harness import duo_lock
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        with patch.dict(os.environ, {"COOP_DUO_POLL_SECONDS": "0.1"}):
            waiter = self.contender("waiter")
        self.until(lambda: self.queue() == ["waiter"], "waiter queued")
        with patch.object(duo_lock, "QUEUE_STALE_MINUTES", 0.02):  # 1.2 s
            time.sleep(2)
            self.assertEqual(self.queue(), ["waiter"])
        first.stdin.write("\n")
        first.stdin.flush()
        self.assertEqual(self.line(waiter), "role holder")

    def test_a_repeated_mcp_call_renews_its_place(self):
        from coop_harness.duo_lock import DuoBusy, polled
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        lock = self.lock("/wt/mcp", "repro-mcp")
        with self.assertRaises(DuoBusy):
            lock.acquire("x", wait=False, keep_place=True)
        renewals = (lock.poll_place, lambda: self.assertRaises(DuoBusy, lock.acquire, "x", wait=False, keep_place=True))
        for renew in renewals:
            self.age_place("repro-mcp", 60)
            before = polled(self.lock().status()["queue"][0])
            renew()
            self.assertGreater(polled(self.lock().status()["queue"][0]), before + 30)

    def test_a_stuck_place_is_dropped_by_hand_by_name_or_id_never_a_shared_name(self):
        from coop_harness.duo_lock import DuoBusy
        first = self.contender("first")
        self.assertEqual(self.line(first), "role holder")
        one, two = self.lock("/wt/one", "repro-mcp"), self.lock("/wt/two", "repro-mcp")
        for lock in (one, two):
            with self.assertRaises(DuoBusy):
                lock.acquire("x", wait=False, keep_place=True)
        admin = self.lock()
        self.assertEqual(len(admin.drop_queued("repro-mcp")), 2)
        self.assertEqual(self.queue(), ["repro-mcp", "repro-mcp"])
        self.assertEqual(admin.drop_queued("nobody"), [])
        self.assertEqual(admin.drop_queued(one.id)[0]["worktree"], "/wt/one")
        self.assertEqual([entry["worktree"] for entry in admin.status()["queue"]], ["/wt/two"])
        self.assertEqual(len(admin.drop_queued("repro-mcp")), 1)
        self.assertEqual(self.queue(), [])

    def test_a_hold_whose_games_run_goes_to_a_keeper_until_stop(self):
        keeper_script = self.home / "keeper.py"
        keeper_script.write_text(
            "import sys\nsys.path.insert(0, sys.argv[1])\nfrom coop_harness.duo_lock import DuoLock\n"
            "lock = DuoLock(sys.argv[2], '/wt/k', 'k')\n"
            "def ready():\n    print('ready', flush=True)\n"
            "lock.keep(sys.argv[3], lambda: True, check_seconds=0.05, ready=ready)\n")
        lock = self.lock("/wt/k", "k")
        lock.acquire("duo --keep-running")
        self.assertTrue(lock.park([sys.executable, str(keeper_script), str(Path(__file__).resolve().parent.parent),
                                   str(self.home)]))
        self.assertIsNone(lock.role)
        status = self.lock().status()["holder"]
        self.assertTrue(status["keeper"] and status["alive"])
        other = self.contender("other")
        self.until(lambda: self.queue() == ["other"], "other queued")
        self.assertTrue(self.lock("/wt/k", "k").release_checkout("Stopped"))
        self.assertEqual(self.line(other), "role holder")

    def kept_pair(self):
        """A `run` of /wt/k that kept its pair: its hold marked kept and parked with a keeper whose stops are
        recorded."""
        keeper_script = self.home / "kept.py"
        keeper_script.write_text(
            "import sys\nsys.path.insert(0, sys.argv[1])\nfrom coop_harness.duo_lock import DuoLock\nfrom duo import ready\n"
            "lock = DuoLock(sys.argv[2], '/wt/k', 'k')\n"
            "lock.keep(sys.argv[3], lambda: True, check_seconds=0.05, ready=ready)\n")
        stop = f"print('Stopped'); open({str(self.stops)!r}, 'a').write('stopped\\n')"  # prints, as coop_test.py stop does
        lock = self.lock("/wt/k", "k", stop_command=[sys.executable, "-c", stop])
        lock.acquire("run a b", batch=True)
        lock.mark_kept()
        self.assertTrue(lock.park([sys.executable, str(keeper_script), str(Path(__file__).resolve().parent.parent),
                                   str(self.home)]))
        holder = self.lock().status()["holder"]
        self.assertTrue(holder["kept"] and holder["keeper"] and holder["alive"])
        self.addCleanup(self.end_keeper, holder["pid"])
        return holder

    @staticmethod
    def end_keeper(pid):
        import signal
        with contextlib.suppress(ProcessLookupError):
            os.kill(pid, signal.SIGTERM)
        with contextlib.suppress(ChildProcessError):
            os.waitpid(pid, 0)

    def test_a_kept_pair_is_freed_as_soon_as_anyone_queues(self):
        from coop_harness.duo_lock import DuoLock
        holder = self.kept_pair()
        self.assertIn("[kept pair, idle 0m]", DuoLock.describe(holder))
        other = self.contender("other")
        self.assertEqual(self.line(other), "role holder")
        self.assertEqual(self.stops.read_text(), "stopped\n")
        self.assertIn("Kept pair freed for other, who queued; keeper stopped its games",
                      (self.home / "DUO.md").read_text())

    def test_the_next_run_of_its_checkout_takes_a_kept_pair_over(self):
        holder = self.kept_pair()
        run = self.lock("/wt/k", "k")
        self.assertEqual(run.acquire("run c d", batch=True), "joined")
        self.assertTrue(run.take_kept())
        self.assertEqual(run.role, "holder")
        self.until(lambda: not Path(holder["token"]).exists() or not __import__("coop_harness.duo_lock").duo_lock
                   .alive(holder["token"]), "the keeper ended")
        now = self.lock().status()["holder"]
        self.assertEqual((now["id"], now["what"], now.get("kept")), (run.id, "run c d", None))
        self.assertFalse(self.stops.exists())  # the games were left for the run
        mcp = self.lock("/wt/k", "k")
        self.assertEqual(mcp.acquire("repro session", wait=False), "joined")
        self.assertFalse(mcp.take_kept())  # a hold that is not a kept pair's stays its own

    def test_a_kept_pair_being_stopped_cannot_be_taken(self):
        self.kept_pair()
        with self.lock()._state() as state:
            state["holder"]["stopping"] = True
        run = self.lock("/wt/k", "k")
        self.assertEqual(run.acquire("run c", batch=True), "joined")
        self.assertFalse(run.take_kept())
        self.assertEqual(run.role, "joined")

    def test_when_a_keeper_stops_its_games(self):
        from coop_harness.duo_lock import IDLE_MINUTES, KEPT_IDLE_MINUTES, keeper_stop
        now = 10_000.0
        kept = {"kept": True, "since": now - 3600, "last_used": now - 60}
        plain = {"since": now - 3600, "last_used": now - 60}
        waiter = [{"name": "other"}]
        self.assertIsNone(keeper_stop(kept, [], now))
        self.assertEqual(keeper_stop(kept, waiter, now), "Kept pair freed for other, who queued")
        self.assertIsNone(keeper_stop(plain, waiter, now))  # a keeper's own cap does that (over_cap)
        idle = {**kept, "last_used": now - KEPT_IDLE_MINUTES * 60 - 1}
        self.assertEqual(keeper_stop(idle, [], now), f"Idle {KEPT_IDLE_MINUTES:.0f} min")
        self.assertIsNone(keeper_stop({**plain, "last_used": idle["last_used"]}, [], now))
        self.assertTrue(keeper_stop({**plain, "last_used": now - IDLE_MINUTES * 60 - 1}, [], now))

    def capped_pair(self, capped=True, held_minutes=20, waited_minutes=20):
        """An MCP-like hold on /wt/a and /wt/b first in line, with their ages set back; b's stops recorded."""
        from coop_harness.duo_lock import DuoBusy
        stops = []
        holder = self.lock("/wt/a", "a")
        self.assertEqual(holder.acquire("repro session", capped=capped), "holder")
        waiter = self.lock("/wt/b", "b", stop=lambda command, worktree: stops.append(worktree) or True)
        with self.assertRaises(DuoBusy):
            waiter.acquire("repro session", wait=False, keep_place=True)
        with holder._state() as state:
            state["holder"]["since"] -= held_minutes * 60
            state["queue"][0]["since"] -= waited_minutes * 60
        return holder, waiter, stops

    def test_an_interactive_hold_goes_to_the_first_in_line_at_its_cap(self):
        """An agent holding the duo while it reads code: 15 min with someone waiting, and the waiter takes it."""
        holder, waiter, stops = self.capped_pair()
        self.assertEqual(waiter.acquire("repro session", wait=False), "holder")
        self.assertEqual(stops, ["/wt/a"])
        self.assertFalse(holder.still_held())
        self.assertIn("(cap 15 min); games stopped, taken by b", (self.home / "DUO.md").read_text())

    def test_the_cap_counts_from_when_someone_started_waiting(self):
        from coop_harness.duo_lock import DuoBusy
        holder, waiter, stops = self.capped_pair(held_minutes=40, waited_minutes=5)
        with self.assertRaises(DuoBusy) as busy:
            waiter.acquire("repro session", wait=False, keep_place=True)
        self.assertIn("yours in 10 min at most", str(busy.exception))
        self.assertEqual(stops, [])
        self.assertTrue(holder.still_held())

    def test_a_batch_commands_hold_is_never_capped(self):
        from coop_harness.duo_lock import DuoBusy
        holder, waiter, stops = self.capped_pair(capped=False)
        with self.assertRaises(DuoBusy):
            waiter.acquire("repro session", wait=False, keep_place=True)
        self.assertEqual(stops, [])

    def test_a_keepers_hold_is_capped_only_while_no_batch_is_joined(self):
        """duo --keep-running, then a scenario run: the keeper's hold is the batch's while it runs; an MCP join is not."""
        from coop_harness.duo_lock import DuoBusy
        holder, waiter, stops = self.capped_pair(capped=False)
        keeper = subprocess.Popen(["sleep", "60"])  # a capped keeper's process is stopped (SIGTERM) when taken
        self.addCleanup(keeper.wait)
        with holder._state() as state:
            state["holder"].update(keeper=True, pid=keeper.pid)
        mcp = self.lock("/wt/a", "a")
        self.assertEqual(mcp.acquire("repro session", wait=False, capped=True), "joined")
        play = self.lock("/wt/a", "a")  # play --attach: joined, unmarked, runs until Ctrl+C
        self.assertEqual(play.acquire("play --attach", wait=False), "joined")
        batch = self.lock("/wt/a", "a")
        self.assertEqual(batch.acquire("scenario", wait=False, batch=True), "joined")
        with self.assertRaises(DuoBusy):
            waiter.acquire("repro session", wait=False, keep_place=True)
        self.assertEqual(stops, [])
        batch.release()
        self.assertEqual(waiter.acquire("repro session", wait=False), "holder")
        self.assertEqual(stops, ["/wt/a"])
        self.assertEqual(keeper.wait(5), -signal.SIGTERM)

    def test_an_mcp_session_stops_a_pair_its_checkouts_run_kept(self):
        """duo_start in a checkout whose last run kept its pair: the session boots its own; duo_stop frees it."""
        from coop_harness.actions.repro import ReproActions
        for start in (True, False):
            with self.subTest(start=start):
                self.kept_pair()
                ctx = MagicMock()
                ctx.duo_lock.return_value = session = self.lock("/wt/k", "k")
                ctx.our_skyrims.return_value = []
                if start:
                    self.assertEqual(ReproActions.duo_claim(ctx, "k", "repro session", capped=True), "holder")
                    self.assertTrue(self.lock().status()["holder"]["capped"])
                else:
                    self.assertEqual(session.acquire("repro session", wait=False), "joined")
                    self.assertEqual(ReproActions.duo_free(ctx, "k", "done"), "freed (the pair a run kept)")
                    self.assertIsNone(self.lock().status()["holder"])
                ctx.stop_kept_pair.assert_called_once()
                session.release()

    def test_duo_stop_after_the_cap_leaves_the_new_holders_games_alone(self):
        from coop_harness.actions.repro import ReproActions
        holder, waiter, _ = self.capped_pair()
        waiter.acquire("repro session", wait=False)
        ctx = MagicMock()
        ctx.duo_lock.return_value = holder
        self.assertIn("games left alone", ReproActions.duo_free(ctx, "a", "done"))
        ctx.stop_duo.assert_not_called()
        self.assertIsNone(holder.role)
        self.assertTrue(waiter.still_held())

    def test_the_view_keeps_other_sections_and_puts_new_log_lines_first(self):
        (self.home / "DUO.md").write_text("# Duo\n\n## Rules\n\nold\n\n## Setup\n\nkeep me\n\n## Now\n\nfree\n\n"
                                          "## Waiting\n\n\n## Log\n\n- old line\n")
        lock = self.lock("/wt/a", "a")
        lock.acquire("x")
        lock.release("done")
        text = (self.home / "DUO.md").read_text()
        self.assertIn("keep me", text)
        self.assertIn("Claiming and freeing are automatic", text)
        self.assertLess(text.index("a (/wt/a): x. done"), text.index("old line"))


@unittest.skipIf(WINDOWS, "the duo lock is Linux-only (fcntl)")
class DuoPairTests(unittest.TestCase):
    """The machine's two duos (coop_harness/pairs.py): nothing done to one waits for, stops or shows in the other."""
    SCRIPTS = Path(__file__).resolve().parent.parent

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        self.stops = []
        two = patch.dict(os.environ, {"COOP_DUO_PAIRS": "2"})
        two.start()
        self.addCleanup(two.stop)

    def lock(self, pair, name="a", **kwargs):
        from coop_harness.duo_lock import DuoLock
        kwargs.setdefault("stop", lambda command, worktree: self.stops.append((command, worktree)) or True)
        lock = DuoLock(self.home, f"/wt/{name}", name, out=io.StringIO(), pair=pair, **kwargs)
        self.addCleanup(lock.release)
        return lock

    def holders(self):
        return [(state := self.lock(pair).status()["holder"]) and state["name"] for pair in (1, 2)]

    def stale(self, pair):
        """A hold on that pair whose process ended and left its games."""
        lock = self.lock(pair, f"gone{pair}", stop_command=[f"stop-gone{pair}"])
        lock.acquire("scenario x")
        lock.token.close()
        return lock

    def test_both_are_held_at_once_and_each_has_its_own_queue(self):
        from coop_harness.duo_lock import DuoBusy
        self.assertEqual(self.lock(1, "a").acquire("x", wait=False), "holder")
        second = self.lock(2, "b")
        self.assertEqual(second.acquire("y", wait=False), "holder")
        waiter = self.lock(2, "c")
        with self.assertRaisesRegex(DuoBusy, "^duo pair 2: held by b .*number 1 in the queue$"):
            waiter.acquire("z", wait=False, keep_place=True)
        self.assertEqual([len(self.lock(pair).status()["queue"]) for pair in (1, 2)], [0, 1])
        second.release()
        self.assertEqual(waiter.acquire("z", wait=False), "holder")
        self.assertEqual(self.holders(), ["a", "c"])
        self.assertEqual(self.stops, [])

    def test_a_busy_pair_names_the_free_one(self):
        from coop_harness.duo_lock import DuoBusy
        self.lock(1, "a").acquire("x")
        with self.assertRaisesRegex(DuoBusy, "pair 2 is free"):
            self.lock(1, "b").acquire("y", wait=False)

    def test_one_duo_at_a_time_unless_the_machine_allows_two(self):
        from coop_harness.duo_lock import DuoBusy
        with patch.dict(os.environ, {"COOP_DUO_PAIRS": "1"}):
            self.lock(1, "a").acquire("x")
            with self.assertRaisesRegex(DuoBusy, "one duo at a time"):
                self.lock(2, "b").acquire("y")
            with self.assertRaises(DuoBusy) as busy:
                self.lock(1, "b").acquire("y", wait=False)
        self.assertNotIn("pair 2", str(busy.exception), "never offered")
        self.assertEqual(self.holders(), ["a", None])

    def test_a_crashed_holders_games_are_stopped_on_its_own_pair_only(self):
        self.stale(1)
        self.stale(2)
        self.assertEqual(self.lock(2, "heir", stop_command=["stop-heir2"]).acquire("y", wait=False), "holder")
        self.assertEqual([worktree for _, worktree in self.stops], ["/wt/gone2"])
        self.assertEqual(self.holders(), ["gone1", "heir"], "pair 1's stale hold waits for pair 1's next holder")

    def test_the_cap_on_one_pair_leaves_the_other_hold_alone(self):
        from coop_harness.duo_lock import DuoBusy
        holds = [self.lock(pair, f"held{pair}") for pair in (1, 2)]
        for hold in holds:
            hold.acquire("repro session", capped=True)
            with hold._state() as state:
                state["holder"]["since"] -= 3600
        waiter = self.lock(2, "w")
        with self.assertRaises(DuoBusy):
            waiter.acquire("repro session", wait=False, keep_place=True)
        with waiter._state() as state:
            state["queue"][0]["since"] -= 3600
        self.assertEqual(waiter.acquire("repro session", wait=False), "holder")
        self.assertEqual([worktree for _, worktree in self.stops], ["/wt/held2"])
        self.assertEqual([hold.still_held() for hold in holds], [True, False])

    def test_a_slow_takeover_on_one_pair_does_not_hold_up_the_other(self):
        self.stale(1)
        stopping, finish = threading.Event(), threading.Event()
        heir = self.lock(1, "heir", stop=lambda *_: stopping.set() or finish.wait(10))
        taking = threading.Thread(target=heir.acquire, args=("x",))
        taking.start()
        try:
            self.assertTrue(stopping.wait(10))
            started = time.monotonic()
            self.assertEqual(self.lock(2, "b").acquire("y", wait=False), "holder")
            self.assertLess(time.monotonic() - started, 5)
            self.assertIsNone(heir.role)
        finally:
            finish.set()
            taking.join(10)
        self.assertEqual(heir.role, "holder")

    def test_driving_needs_the_hold_of_that_pair(self):
        from coop_harness.duo_lock import holds_duo
        self.lock(2).acquire("x")
        self.assertEqual([holds_duo(self.home, pair=pair) for pair in (1, 2)], [False, True])

    def test_a_kept_hold_stays_on_its_pair(self):
        keeper = self.home / "keeper.py"
        keeper.write_text("import os, sys\nsys.path.insert(0, sys.argv[1])\nfrom coop_harness.duo_lock import DuoLock\n"
                          "lock = DuoLock(sys.argv[2], '/wt/k', 'k', pair=int(os.environ['COOP_DUO_PAIR']))\n"
                          "lock.keep(sys.argv[3], lambda: True, check_seconds=0.05, ready=lambda: print('ready', flush=True))\n")
        self.lock(1, "other").acquire("x")
        lock = self.lock(2, "k")
        lock.acquire("duo --keep-running")
        self.assertTrue(lock.park([sys.executable, str(keeper), str(self.SCRIPTS), str(self.home)]))
        self.assertTrue(self.lock(2).status()["holder"]["keeper"])
        self.assertFalse(self.lock(1, "k").release_checkout("Stopped"), "pair 1 is another checkout's")
        self.assertTrue(self.lock(2, "k").release_checkout("Stopped"))
        self.assertEqual(self.holders(), ["other", None])

    def test_each_pair_has_its_own_games_displays_and_ports(self):
        script = ("import json, sys\nsys.path.insert(0, sys.argv[1])\nfrom coop_harness import Session\n"
                  "from coop_harness import common, profiling, runner\ns = Session()\n"
                  "print(json.dumps({'games': [[str(g.install), str(g.control), str(g.prefix), str(g.my_games), g.display, "
                  "g.tracy_port, str(s.plugin_log(g.name))] for g in s.games], 'home': str(common.TEST_HOME), "
                  "'profiles': str(profiling.PROFILES), 'traces': str(common.TRACES), 'stop': s.duo_lock().stop_command, "
                  "'history': str(s.history_path())}))")

        def read(pair):
            env = {key: value for key, value in os.environ.items() if key not in ("COOP_DISPLAY", "COOP_PACK", "COOP_CLIENT_USER")}
            done = subprocess.run([sys.executable, "-c", script, str(self.SCRIPTS)], capture_output=True, text=True,
                                  env={**env, "COOP_DUO_PAIR": str(pair), "COOP_DUO_HOME": str(self.home)})
            self.assertEqual(done.returncode, 0, done.stderr)
            return json.loads(done.stdout)

        first, second = read(1), read(2)
        self.assertEqual([game[4:6] for game in first["games"]], [[":99", 8086], [":100", 8087]])
        self.assertEqual([game[4:6] for game in second["games"]], [[":199", 8088], [":200", 8089]])
        self.assertTrue(first["home"].endswith("coop-test"), "pair 1 keeps the folder every checkout had")
        for key in ("home", "profiles", "traces"):
            self.assertNotEqual(first[key], second[key])
        paths = [{value for game in each["games"] for value in game if isinstance(value, str)} for each in (first, second)]
        self.assertFalse(paths[0] & paths[1])
        self.assertEqual(first["history"], second["history"])
        for pair, each in ((1, first), (2, second)):
            self.assertIn(f"COOP_DUO_PAIR={pair}", each["stop"], "a waiter stops the pair the hold was on")

    def test_stopping_one_pair_never_signals_the_others_processes(self):
        games = {pair: Game("", install=self.home / str(pair), prefix=self.home / str(pair) / "prefix-host") for pair in (1, 2)}
        session = Session()
        self.addCleanup(session.close)
        session.games = (games[2], games[2])
        environs = {100 + pair: f"WINEPREFIX={game.prefix}/pfx".encode() for pair, game in games.items()}
        signalled = []

        def signal_process(pid, sig):
            signalled.append(pid)
            environs.pop(pid, None)
        with patch.object(Session, "process_environs", lambda ctx: dict(environs)), \
                patch.object(Session, "signal_process", lambda ctx, pid, sig: signal_process(pid, sig)):
            session.stop_duo()
        self.assertEqual(signalled, [102])

    def test_a_guest_in_another_pairs_world_fails(self):
        session = Session()
        self.addCleanup(session.close)
        worlds = {"": 7, "client": 7}
        with patch.object(type(session.host), "read_status", lambda game: {"session": {"world": worlds[game.name]}}):
            session.check_same_world()
            worlds["client"] = 8
            with self.assertRaisesRegex(TestFailure, "not in its own host's world"):
                session.check_same_world()
            worlds.update({"": 0, "client": 0})
            with self.assertRaises(TestFailure):
                session.check_same_world()

    def test_a_checkout_chooses_its_pair(self):
        from coop_harness.pairs import checkout_pair
        with patch.dict(os.environ):
            os.environ.pop("COOP_DUO_PAIR", None)
            self.assertEqual(checkout_pair(self.home), 1)
            (self.home / "build/coop-test").mkdir(parents=True)
            (self.home / "build/coop-test/pair").write_text("2\n")
            self.assertEqual(checkout_pair(self.home), 2)
            os.environ["COOP_DUO_PAIR"] = "1"
            self.assertEqual(checkout_pair(self.home), 1)
            os.environ["COOP_DUO_PAIR"] = "3"
            with self.assertRaisesRegex(SystemExit, "no duo pair '3'"):
                checkout_pair(self.home)

    def test_the_second_pair_refuses_two_accounts(self):
        done = subprocess.run([sys.executable, "-c", "import coop_harness.common"], cwd=self.SCRIPTS, capture_output=True,
                              text=True, env={**os.environ, "COOP_DUO_PAIR": "2", "COOP_CLIENT_USER": "someone"})
        self.assertIn("use pair 1", done.stderr)
        self.assertNotEqual(done.returncode, 0)

    def test_the_reminder_and_the_nudge_know_both_pairs(self):
        from coop_harness.duo_lock import DuoBusy
        sys.path.insert(0, str(self.SCRIPTS))
        import duo_hook
        import duo_nudge
        for pair, name in ((1, "a"), (2, "b")):
            self.lock(pair, name).acquire("repro session", capped=True)
            with self.assertRaises(DuoBusy):
                self.lock(pair, "w").acquire("x", wait=False, keep_place=True)
        self.assertIn("shared duo pair 2", duo_hook.warning("/wt/b", self.home, {"tool_name": "Read"}))
        self.assertIn("shared duo (", duo_hook.warning("/wt/a", self.home, {"tool_name": "Read"}))
        later = time.time() + 5 * 60
        found = [duo_nudge.nudge(self.home, now=later, pair=pair) for pair in (1, 2)]
        self.assertEqual([worker for worker, _ in found], ["a", "b"])
        self.assertIn("duo pair 2", found[1][1])
        self.assertEqual([duo_nudge.nudge(self.home, now=later + 60, pair=pair) for pair in (1, 2)], [None, None])


@unittest.skipIf(WINDOWS, "the duo lock is Linux-only (fcntl)")
class WindowsHold(unittest.TestCase):
    """Windows has no queue: the process that claimed the duo owns it, and another session can't drive or stop it."""

    def setUp(self):
        import psutil
        from coop_harness import duo_lock, game as game_module
        from coop_harness.actions import repro
        self.duo_lock, self.game_module = duo_lock, game_module
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        self.session = Session()  # before WINDOWS: a Game finds Documents through Windows' API
        self.addCleanup(self.session.close)
        for patcher in (patch.dict(os.environ, {"COOP_DUO_HOME": str(self.home)}), patch.object(repro, "WINDOWS", True),
                        patch.object(game_module, "WINDOWS", True), patch.object(game_module, "FRONTS", set())):
            patcher.start()
            self.addCleanup(patcher.stop)
        os.environ.pop(game_module.FREE_ENV, None)
        # Another MCP session: a live process this one does not descend from.
        self.other = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
        self.addCleanup(self.other.wait)
        self.addCleanup(self.other.kill)
        self.other_created = psutil.Process(self.other.pid).create_time()

    def held_by_other(self):
        (self.home / self.duo_lock.WINDOWS_HOLD).write_text(json.dumps(
            {"pid": self.other.pid, "created": self.other_created, "what": "repro session in QASmoke"}))

    def test_another_sessions_duo_cannot_be_attached_driven_or_stopped(self):
        self.held_by_other()
        with self.assertRaisesRegex(TestFailure, f"held by process {self.other.pid}"):
            self.session.duo_claim("repro-mcp", "repro session in Riverwood")
        with self.assertRaisesRegex(TestFailure, "input: not ours"):
            self.game_module.check_duo_held({"cmd": "input"})
        self.game_module.check_duo_held({"cmd": "status"})  # reads stay open, as on Linux
        with patch.object(Session, "stop_duo") as stop, self.assertRaisesRegex(TestFailure, "duo_stop: not ours"):
            self.session.duo_free("repro-mcp", "done")
        stop.assert_not_called()

    def test_its_own_hold_drives_and_stops_and_a_dead_holder_holds_nothing(self):
        self.assertEqual(self.session.duo_claim("repro-mcp", "repro session"), "holder")
        self.assertEqual(self.session.duo_claim("repro-mcp", "again"), "holder")
        self.game_module.check_duo_held({"cmd": "input"})
        with patch.object(Session, "stop_duo") as stop:
            self.assertEqual(self.session.duo_free("repro-mcp", "done"), "freed")
        stop.assert_called_once()
        self.assertFalse((self.home / self.duo_lock.WINDOWS_HOLD).exists())
        self.held_by_other()
        self.other.kill()
        self.other.wait()
        self.assertEqual(self.session.duo_claim("repro-mcp", "after"), "holder")


class DuoHookTests(unittest.TestCase):
    """scripts/duo_hook.py: a session holding the duo while others wait is told to free it when it works offline."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
        import duo_hook
        self.hook = duo_hook

    def lock(self, worktree, name):
        from coop_harness.duo_lock import DuoLock
        lock = DuoLock(self.home, worktree, name, out=io.StringIO())
        self.addCleanup(lock.release)
        return lock

    def held(self, waiting=True):
        from coop_harness.duo_lock import DuoBusy
        self.assertEqual(self.lock("/wt/a", "a").acquire("repro session in Riverwood", capped=True), "holder")
        if waiting:
            with self.assertRaises(DuoBusy):
                self.lock("/wt/b", "b").acquire("x", wait=False, keep_place=True)

    def warn(self, tool, root="/wt/a", **arguments):
        return self.hook.warning(root, self.home, {"tool_name": tool, "tool_input": arguments})

    def test_reading_code_while_holding_with_others_waiting_is_warned(self):
        self.held()
        for tool in ("mcp__ida-multi-mcp__decompile", "Read", "Edit"):
            message = self.warn(tool)
            self.assertIn("You hold the shared duo", message)
            self.assertIn("1 waiting", message)
            self.assertIn("the 15-minute cap", message)
        self.assertIn("Free it", self.warn("Bash", command="scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin"))

    def test_no_warning_while_driving_the_games_alone_or_for_another_checkout(self):
        self.held()
        self.assertIsNone(self.warn("mcp__skyrim-coop__trace_read"))
        self.assertIsNone(self.warn("Bash", command="python3 scripts/coop_test.py stop"))
        self.assertIsNone(self.warn("Read", root="/wt/b"))

    def test_no_warning_with_nobody_waiting(self):
        self.held(waiting=False)
        self.assertIsNone(self.warn("Read"))

    def test_one_reminder_every_two_minutes_per_session(self):
        root = self.home / "checkout"
        (root / "build").mkdir(parents=True)
        self.assertTrue(self.hook.due(root, "s1", now=1000))
        self.assertFalse(self.hook.due(root, "s1", now=1100))
        self.assertTrue(self.hook.due(root, "s2", now=1100))
        self.assertTrue(self.hook.due(root, "s1", now=1121))


@unittest.skipIf(WINDOWS, "the duo lock is Linux-only (fcntl)")
class DuoNudgeTests(unittest.TestCase):
    """scripts/duo_nudge.py: an idle interactive hold with someone waiting gets its worker told to free it."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)
        sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
        import duo_nudge
        self.nudge = duo_nudge.nudge

    def lock(self, worktree, name):
        from coop_harness.duo_lock import DuoLock
        lock = DuoLock(self.home, worktree, name, out=io.StringIO())
        self.addCleanup(lock.release)
        return lock

    def held(self, capped=True, waiting=True):
        from coop_harness.duo_lock import DuoBusy
        self.assertEqual(self.lock("/wt/a", "a").acquire("repro", capped=capped), "holder")
        if waiting:
            with self.assertRaises(DuoBusy):
                self.lock("/wt/b", "b").acquire("x", wait=False, keep_place=True)
        return time.time()

    def test_an_idle_hold_with_a_waiter_is_nudged_once_every_ten_minutes(self):
        start = self.held()
        self.assertIsNone(self.nudge(self.home, now=start + 60))
        worker, message = self.nudge(self.home, now=start + 5 * 60)
        self.assertEqual(worker, "a")
        self.assertIn("1 waiting (b)", message)
        self.assertIn("duo_stop", message)
        self.assertIsNone(self.nudge(self.home, now=start + 9 * 60))
        self.assertIsNotNone(self.nudge(self.home, now=start + 16 * 60))

    def test_no_nudge_with_nobody_waiting(self):
        start = self.held(waiting=False)
        self.assertIsNone(self.nudge(self.home, now=start + 5 * 60))

    def test_a_batch_hold_is_never_nudged(self):
        start = self.held(capped=False)
        self.assertIsNone(self.nudge(self.home, now=start + 30 * 60))

    def test_a_keepers_hold_running_a_batch_is_not_nudged(self):
        """duo --keep-running, then a scenario run: the scenario drives the games, so the hold is not idle."""
        start = self.held(capped=False)
        holder = self.lock("/wt/a", "a")
        with holder._state() as state:
            state["holder"]["keeper"] = True
        play = self.lock("/wt/a", "a")  # an unmarked join (play --attach) still leaves it idle
        self.assertEqual(play.acquire("play --attach", wait=False), "joined")
        self.assertIsNotNone(self.nudge(self.home, now=start + 30 * 60))
        (self.home / "nudged.json").unlink()
        self.assertEqual(holder.acquire("scenario", wait=False, batch=True), "joined")
        self.assertIsNone(self.nudge(self.home, now=start + 30 * 60))
        holder.release()
        self.assertIsNotNone(self.nudge(self.home, now=start + 30 * 60))
