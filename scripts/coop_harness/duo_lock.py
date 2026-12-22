"""A duo pair's lock (docs/design/testing.md, The duo lock): one hold, a FIFO queue, freed when its process ends.

Each pair has its own state, mutex and view (pairs.suffix), so nothing done to one waits for or touches the other.
duo.json (under the duo.lock mutex) is the truth; DUO.md is a view written from it. Each hold, join and queue place
owns a token file it keeps flock'ed while its process lives: a dead process's token is free, so its place is stale.
A live process can still stop calling, so a queue place also lapses when its owner has not polled for a while."""
import contextlib
import json
import os
import re
import select
import signal
import subprocess
import sys
import threading
import time
import uuid
from pathlib import Path

from .errors import TestFailure
from .pairs import LIMIT, PAIR_ENV, PAIRS, allowed, label, suffix

try:
    import fcntl
except ImportError:  # Windows: no shared duo, no lock (ReproActions.duo_lock)
    fcntl = None

IDLE_MINUTES = float(os.environ.get("COOP_DUO_IDLE_MINUTES", 30))
CAP_MINUTES = float(os.environ.get("COOP_DUO_CAP_MINUTES", 15))  # an interactive hold, once someone waits this long
QUEUE_STALE_MINUTES = float(os.environ.get("COOP_DUO_QUEUE_STALE_MINUTES", 5))  # a queue place unpolled this long lapses
POLL_SECONDS = float(os.environ.get("COOP_DUO_POLL_SECONDS", 30))  # a blocked waiter renews its place this often
# A pair `run` keeps for this checkout's next run: stopped after this long unused, or as soon as anyone queues.
KEPT_IDLE_MINUTES = float(os.environ.get("COOP_DUO_KEPT_IDLE_MINUTES", 5))
KEPT_CHECK_SECONDS = 2  # how soon its keeper sees a waiter
TAKEOVER_ENV = "COOP_DUO_TAKEOVER"  # set for the stop a takeover runs: it may stop a stale holder's games

RULES = """1. Claiming and freeing are automatic (`scripts/coop_harness/duo_lock.py`): `coop_test.py duo`, `scenario`,
   `reload`, `repro`, `launch`, `play`, `profile`, `soak`, `quest-walk`, `affected --run` and the MCP's
   `duo_start` wait their turn in a FIFO queue, hold the duo while they run, and free it when they end.
   `scripts/duo.py run -- <command>` holds it around any command. Never edit this file: it is a view of `duo.json`.
2. One checkout holds it at a time; that checkout's other commands join the hold. Games left running
   (`duo --keep-running`) keep it held by a keeper until `coop_test.py stop`, the games end, or
   it idles (no command from the holder for 30 minutes: the keeper stops the games).
   An interactive hold (the MCP's, or a keeper's) is capped while others wait: 15 minutes held with someone
   in the queue, and the first in line stops its games and takes over. The holder queues again to go on.
3. A holder whose process is gone is stale: the next in line stops its games and takes over. Nobody asks the user.
4. `scripts/duo.py status` shows the holder, the queue and their ages. Free the duo when Skyrim is not
   needed (bug-fix flow, CLAUDE.md): `coop_test.py stop`, or the MCP's `duo_stop`. Hold it only while you drive
   the games: reading, thinking, writing a test or building hold nothing, so stop first and queue again later.
   An idle holder is told to free it while others wait (`scripts/duo_nudge.py`): act on it at once.
5. A queue place is kept by waiting: one not polled for 5 minutes lapses and the next in line goes on. The MCP's
   `duo_stop` leaves the queue; `scripts/duo.py leave <name or id>` drops a stuck place by hand.
6. The machine has two pairs, each with its own hold and queue: pair 1 (`duo.json`, this view's `DUO.md`) and pair 2
   (`duo-2.json`, `DUO-2.md`). Pair 2 is off unless the machine allows it (`COOP_DUO_PAIRS=2`); a checkout uses
   pair 1 unless `scripts/duo.py pair 2` or `COOP_DUO_PAIR=2` says so."""

TEMPLATE = "# Duo reservation\n\nThe two test Skyrims, shared by every agent and worktree.\n\n## Rules\n\n\n## Now\n\nfree\n\n" \
           "## Waiting\n\n\n## Log\n\n"


class DuoBusy(Exception):
    """The duo did not come free in time (or could not be taken over); the message says who holds it."""


def section(text, name):
    """The body of a `## name` section and its span in the text."""
    match = re.search(rf"^## {re.escape(name)}\n(.*?)(?=^## |\Z)", text, re.S | re.M)
    return (match.group(1).strip(), match.span(1)) if match else (None, None)


def with_section(text, name, body):
    _, span = section(text, name)
    if span is None:
        return text.rstrip("\n") + f"\n\n## {name}\n\n{body}\n\n"
    return text[:span[0]] + f"\n{body}\n\n" + text[span[1]:]


def with_log(text, line):
    """The file with a line first under Log."""
    if section(text, "Log")[1] is None:
        text = with_section(text, "Log", "")
    _, span = section(text, "Log")
    body = text[span[0]:span[1]].strip("\n")
    return text[:span[0]] + f"\n- {line}\n" + (f"\n{body}\n\n" if body else "\n") + text[span[1]:]


class Token:
    """A file this process keeps flock'ed: free once the process ends, however it ends (O_CLOEXEC: children never
    inherit it)."""

    def __init__(self, folder):
        folder.mkdir(parents=True, exist_ok=True)
        self.path = folder / f"{uuid.uuid4().hex}.lock"
        self.fd = os.open(self.path, os.O_CREAT | os.O_RDWR | os.O_CLOEXEC, 0o664)
        fcntl.flock(self.fd, fcntl.LOCK_EX)

    def close(self):
        if self.fd is not None:
            with contextlib.suppress(FileNotFoundError):
                self.path.unlink()
            os.close(self.fd)
            self.fd = None


def alive(path):
    """Whether a token's process still holds it."""
    if not path:
        return False
    try:
        fd = os.open(path, os.O_RDONLY | os.O_CLOEXEC)
    except FileNotFoundError:
        return False
    try:
        fcntl.flock(fd, fcntl.LOCK_SH | fcntl.LOCK_NB)
        return False
    except BlockingIOError:
        return True
    finally:
        os.close(fd)


def wait_any(paths, timeout):
    """Waits until one of these tokens is freed, or the timeout: True when one was."""
    deadline = time.monotonic() + timeout
    while paths and all(alive(path) for path in paths):
        left = deadline - time.monotonic()
        if left <= 0:
            return False
        time.sleep(min(left, 0.5))
    return True


def stamp(seconds):
    return time.strftime("%Y-%m-%d %H:%M", time.localtime(seconds))


def age(seconds):
    minutes = int((time.time() - seconds) // 60)
    return f"{minutes // 60}h{minutes % 60:02d}m" if minutes >= 60 else f"{minutes}m"


def polled(entry):
    """When a queue place's owner last called (a place from before `polled` counts from its start)."""
    return entry.get("polled", entry["since"])


def ancestors(pid):
    """pid and its parents up to init, from /proc."""
    chain = []
    while pid > 1 and pid not in chain:
        chain.append(pid)
        try:
            pid = int(Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[1])
        except (OSError, ValueError, IndexError):
            break
    return chain


def capped_hold(holder):
    """An interactive hold (the MCP's, a keeper's). A keeper's hold with a batch command joined (duo --keep-running,
    then scenario; marked `batch` by acquire) is that batch's and is not capped while it runs."""
    if holder.get("capped"):
        return True
    return bool(holder.get("keeper")) and not any(
        join.get("batch") and alive(join.get("token")) for join in holder.get("joined", []))


def waited_minutes(since, queue, now=None):
    """Minutes a hold since `since` has been held with someone waiting (from the later of the two), None if nobody waits."""
    if not queue:
        return None
    return ((now or time.time()) - max(since, queue[0]["since"])) / 60


def over_cap(holder, queue, now=None):
    """Whether an interactive hold (capped_hold) has been held CAP_MINUTES with someone waiting: the head of the
    queue may then take it. A batch command's hold (scenario, profile) ends by itself and is never capped; `run`
    ends its shared pair at the same cap by itself (pair_reuse.decide)."""
    if not holder or not queue or not capped_hold(holder):
        return False
    if holder.get("kept"):  # an idle kept pair never makes anyone wait
        return True
    return waited_minutes(holder["since"], queue, now) >= CAP_MINUTES


def cap_left(holder, queue, now=None):
    """Minutes until over_cap, None when the hold is not capped now."""
    if not holder or not queue or not capped_hold(holder):
        return None
    return max(0.0, CAP_MINUTES - waited_minutes(holder["since"], queue, now))


def keeper_stop(holder, waiting, now=None, idle_minutes=IDLE_MINUTES):
    """Why a keeper with no command joined stops its games and frees the duo now, or None. A kept pair (`run`'s, marked
    `kept`) goes as soon as anyone waits and after KEPT_IDLE_MINUTES unused; any other after idle_minutes."""
    idle = (now or time.time()) - holder.get("last_used", holder["since"])
    if holder.get("kept"):
        if waiting:
            return f"Kept pair freed for {waiting[0]['name']}, who queued"
        idle_minutes = KEPT_IDLE_MINUTES
    if idle > idle_minutes * 60:
        return f"Idle {idle / 60:.0f} min"
    return None


def home_of(root, fallback):
    """The main checkout's build/coop-test, where every worktree's duo lock lives (COOP_DUO_HOME overrides)."""
    if home := os.environ.get("COOP_DUO_HOME"):
        return Path(home)
    common = subprocess.run(["git", "-C", str(root), "rev-parse", "--path-format=absolute", "--git-common-dir"],
                            capture_output=True, text=True).stdout.strip()
    return (Path(common).parent / "build/coop-test").resolve() if common else Path(fallback)


# Windows has no shared queue (the lock needs flock): the process that claimed the duo owns it until its duo_stop or
# its end, and no other process may drive or stop those games.
WINDOWS_HOLD = "windows-hold.json"


def windows_holder(home):
    """The live process holding the duo on Windows ({pid, created, what}), or None."""
    import psutil
    try:
        holder = json.loads((Path(home) / WINDOWS_HOLD).read_text())
        if psutil.Process(holder["pid"]).create_time() == holder["created"]:
            return holder
    except (OSError, ValueError, KeyError, TypeError, psutil.Error):
        pass
    return None


def held_here(holder):
    """Whether this process, or one it descends from, is the holder."""
    import psutil
    me = psutil.Process()
    return holder["pid"] in {me.pid, *(parent.pid for parent in me.parents())}


def windows_claim(home, what):
    """Takes the Windows hold, or keeps this process's (or an ancestor's); refused while another process holds it."""
    import psutil
    if holder := windows_holder(home):
        if not held_here(holder):
            raise TestFailure(f"the duo is held by process {holder['pid']} ({holder.get('what')}): one duo at a time "
                              "on Windows, free at its duo_stop or when that process ends")
        return "holder"
    Path(home).mkdir(parents=True, exist_ok=True)
    me = psutil.Process()
    (Path(home) / WINDOWS_HOLD).write_text(json.dumps({"pid": me.pid, "created": me.create_time(), "what": what}))
    return "holder"


def windows_refuse_other(home, doing):
    """Refuses `doing` while a process other than this one (or its ancestors) holds the Windows duo."""
    if (holder := windows_holder(home)) and not held_here(holder):
        raise TestFailure(f"{doing}: not ours, process {holder['pid']} holds the duo ({holder.get('what')})")


def read_state(home, pair=1):
    """A pair's state without its mutex (written whole by os.replace): a slow takeover never delays the reader."""
    try:
        state = json.loads((Path(home) / f"duo{suffix(pair)}.json").read_text())
    except (OSError, ValueError):
        return {}
    return state if isinstance(state, dict) else {}


def live_hold(holder):
    """Whether a process behind this hold still runs: the holder's or a joined command's."""
    return bool(holder) and any(alive(entry.get("token")) for entry in [holder, *holder.get("joined", [])])


def free_pairs(home, but):
    """The other pairs this machine may run that nobody holds or waits for."""
    states = {pair: read_state(home, pair) for pair in PAIRS if pair != but and allowed(pair)}
    return [pair for pair, state in states.items() if not live_hold(state.get("holder"))
            and not any(alive(entry.get("token")) for entry in state.get("queue", []))]


def holds_duo(home, pid=None, pair=1):
    """Whether this process, or one it descends from, holds or joined that pair's live hold."""
    holder = read_state(home, pair).get("holder")
    if not holder:
        return False
    live = {entry["pid"] for entry in [holder, *holder.get("joined", [])] if alive(entry.get("token"))}
    return bool(live & set(ancestors(pid or os.getpid())))


def run_stop(command, worktree):
    """The stop path of a holder's checkout (coop_test.py stop), allowed to stop a stale holder's games."""
    if not command:
        return True
    try:
        result = subprocess.run(command, cwd=worktree if Path(worktree).is_dir() else None, timeout=300,
                                env={**os.environ, TAKEOVER_ENV: "1"}, stdin=subprocess.DEVNULL)
    except (OSError, subprocess.TimeoutExpired):
        return False
    return result.returncode == 0


class DuoLock:
    """One process's side of the lock: its hold, join or queue place (role) and the token behind it."""

    def __init__(self, home, worktree, name, stop_command=None, stop=run_stop, out=sys.stderr, pair=1):
        self.home, self.worktree, self.name = Path(home), str(worktree), name
        self.pair, self.label = pair, label(pair)
        self.state_file, self.mutex_file = self.home / f"duo{suffix(pair)}.json", self.home / f"duo{suffix(pair)}.lock"
        self.tokens, self.view = self.home / "duo-tokens", self.home / f"DUO{suffix(pair)}.md"
        self.stop_command = stop_command or []
        self.stop, self.out = stop, out
        self.token, self.role, self.id = None, None, None
        self.kept = False

    # --- State ---

    @contextlib.contextmanager
    def _state(self, write=True):
        self.home.mkdir(parents=True, exist_ok=True)
        fd = os.open(self.mutex_file, os.O_CREAT | os.O_RDWR | os.O_CLOEXEC, 0o664)
        try:
            fcntl.flock(fd, fcntl.LOCK_EX)
            try:
                state = json.loads(self.state_file.read_text())
            except (FileNotFoundError, ValueError):
                state = {}
            state.setdefault("holder", None)
            state.setdefault("queue", [])
            state.setdefault("log", [])
            self._prune(state)
            yield state
            if write:
                self._write(self.state_file, json.dumps({**state, "log": []}, indent=1))
                self._render(state)
        finally:
            os.close(fd)

    @staticmethod
    def _write(path, text):
        target = path.resolve()
        temp = target.with_name(f".{target.name}.{os.getpid()}")
        temp.write_text(text)
        os.replace(temp, target)

    def _render(self, state):
        """DUO.md from the state: Rules, Now and Waiting rewritten, new Log lines first."""
        try:
            text = self.view.read_text()
        except FileNotFoundError:
            text = TEMPLATE
        text = with_section(text, "Rules", RULES)
        text = with_section(text, "Now", self.describe(state["holder"]) if state["holder"] else "free")
        text = with_section(text, "Waiting", "\n".join(f"{index}. {self.describe(entry)}"
                                                       for index, entry in enumerate(state["queue"], 1)))
        for line in state["log"]:
            text = with_log(text, line)
        state["log"] = []
        self._write(self.view, text)

    @staticmethod
    def describe(entry):
        joined = len(entry.get("joined", []))
        return (f"{entry['name']} (worktree {entry['worktree']}), pid {entry['pid']}, since {stamp(entry['since'])}"
                f" ({age(entry['since'])}), {entry['what']}" + (" [keeper]" if entry.get("keeper") else "")
                + (" [capped]" if entry.get("capped") else "")
                + (f" [kept pair, idle {age(entry.get('last_used', entry['since']))}]" if entry.get("kept") else "")
                + (f" +{joined} joined" if joined else ""))

    @staticmethod
    def hold_tokens(holder):
        return [holder["token"]] + [join["token"] for join in holder.get("joined", [])]

    def hold_alive(self, holder):
        return any(alive(token) for token in self.hold_tokens(holder))

    @staticmethod
    def _prune(state):
        live = [entry for entry in state["queue"] if alive(entry["token"])]
        state["queue"] = [entry for entry in live if time.time() - polled(entry) <= QUEUE_STALE_MINUTES * 60]
        for entry in live:
            if entry not in state["queue"]:
                state["log"].append(f"{time.strftime('%H:%M')} {entry['name']} ({entry['worktree']}): {entry['what']}. "
                                    f"Dropped from the queue: no poll for {age(polled(entry))}")
        if holder := state["holder"]:
            holder["joined"] = [join for join in holder.get("joined", []) if alive(join["token"])]

    def _entry(self, what, capped=False):
        return {"id": self.id, "name": self.name, "worktree": self.worktree, "pid": os.getpid(),
                "since": time.time(), "polled": time.time(), "what": what, "token": str(self.token.path),
                "stop": self.stop_command, **({"capped": True} if capped else {})}

    def _log(self, state, holder, summary):
        state["log"].append(f"{stamp(holder['since'])} to {time.strftime('%H:%M')} {holder['name']} "
                            f"({holder['worktree']}): {holder['what']}. {summary}")

    # --- Queue, hold, join ---

    def status(self):
        """The holder and the queue, each with whether its process lives."""
        with self._state(write=False) as state:
            holder = state["holder"]
            return {"holder": holder and {**holder, "alive": self.hold_alive(holder)},
                    "queue": [{**entry, "alive": alive(entry["token"])} for entry in state["queue"]]}

    def acquire(self, what, wait=True, timeout=None, keep_place=False, capped=False, batch=False):
        """Holds the duo, or joins this checkout's hold: "holder" or "joined". Waits its turn in the queue up to
        timeout seconds (None: no limit); then DuoBusy, keeping its place if keep_place (a later call goes on).
        capped: an interactive hold (the MCP's), which the first in line takes after CAP_MINUTES (over_cap).
        batch: a command that ends by itself (scenario), which keeps a keeper's hold it joins uncapped (capped_hold)."""
        if not allowed(self.pair):
            raise DuoBusy(f"{self.label} is off: this machine runs one duo at a time ({LIMIT}=2 allows two)")
        if self.role in ("holder", "joined"):
            if self.still_held():
                self.touch()
                return self.role
            self._drop()  # freed by another process of this checkout (stop, a flow's end): claim again
        if self.token is None:
            self.token, self.id = Token(self.tokens), uuid.uuid4().hex[:12]
        deadline = None if timeout is None else time.monotonic() + timeout
        shown = None
        while True:
            failure = None
            with self._state() as state:
                holder, queue = state["holder"], state["queue"]
                place = next((index for index, entry in enumerate(queue) if entry["id"] == self.id), None)
                if place is not None:
                    queue[place]["polled"] = time.time()
                held = holder and self.hold_alive(holder)
                if held and holder["worktree"] != self.worktree and place == 0 and over_cap(holder, queue):
                    failure = self._end_capped(state, holder, queue)
                    if not failure:
                        holder, held = None, False
                if held and holder["worktree"] == self.worktree:
                    state["queue"] = [entry for entry in queue if entry["id"] != self.id]
                    holder.setdefault("joined", []).append({"id": self.id, "pid": os.getpid(), "what": what,
                                                            "token": str(self.token.path),
                                                            **({"batch": True} if batch else {})})
                    holder["last_used"] = time.time()
                    self.role = "joined"
                    return self.role
                if not held and (place == 0 or (place is None and not queue)):
                    if holder and holder["worktree"] != self.worktree:
                        self.out.write(f"{self.label}: {holder['name']}'s hold is stale (its process ended): stopping its "
                                       "games and taking over\n")
                        command = holder.get("stop") if Path(holder["worktree"]).is_dir() else self.stop_command
                        if not self.stop(command, holder["worktree"]):
                            failure = f"the stale holder's games would not stop: {self.describe(holder)}"
                        else:
                            self._log(state, holder, f"Stale (process ended); games stopped, taken over by {self.name}")
                    elif holder:
                        self._log(state, holder, "Process ended; this checkout took it back")
                    if not failure:
                        state["queue"] = [entry for entry in queue if entry["id"] != self.id]
                        state["holder"] = {**self._entry(what, capped), "joined": [], "last_used": time.time()}
                        self.role = "holder"
                        return self.role
                if place is None:
                    queue.append(self._entry(what))
                    place = len(queue) - 1
                ahead = self.hold_tokens(holder) if place == 0 and holder else [queue[place - 1]["token"]] \
                    if place else []
                self.role = "queued"
                left = cap_left(holder, queue) if place == 0 else None
                message = (f"{self.label}: held by {self.describe(holder)}" if holder else f"{self.label}: free, others first") + \
                          f"; {self.name} is number {place + 1} in the queue" + \
                          (f" (its hold is capped: yours in {left:.0f} min at most)" if left is not None else "") + \
                          "".join(f"; pair {pair} is free (COOP_DUO_PAIR={pair})" for pair in free_pairs(self.home, self.pair))
                situation = (holder and holder["id"], place)
            if failure:
                self.leave()
                raise DuoBusy(failure)
            remaining = None if deadline is None else deadline - time.monotonic()
            if not wait or (remaining is not None and remaining <= 0):
                if not keep_place:
                    self.leave()
                raise DuoBusy(message)
            if situation != shown:
                self.out.write(message + (f", waiting up to {remaining:.0f} s\n" if remaining is not None else "\n"))
                self.out.flush()
                shown = situation
            wait_any(ahead, POLL_SECONDS if remaining is None else min(remaining, POLL_SECONDS))

    def _end_capped(self, state, holder, queue):
        """The first in line ends a hold over its cap (over_cap): stops its games and frees it. A failure's text or None."""
        minutes = waited_minutes(holder["since"], queue)
        self.out.write(f"{self.label}: {holder['name']} has held it {minutes:.0f} min with {len(queue)} waiting (cap "
                       f"{CAP_MINUTES:.0f} min): stopping its games and taking over\n")
        if not self.stop(holder.get("stop"), holder["worktree"]):
            return f"the capped holder's games would not stop: {self.describe(holder)}"
        self._log(state, holder, f"Held {minutes:.0f} min with {len(queue)} waiting (cap {CAP_MINUTES:.0f} min); "
                                 f"games stopped, taken by {self.name}")
        state["holder"] = None
        if holder.get("keeper") and alive(holder["token"]):
            with contextlib.suppress(ProcessLookupError):
                os.kill(holder["pid"], signal.SIGTERM)
        return None

    def poll_place(self):
        """Renews this process's queue place: its number in the queue, None if it has none (lapsed or never had)."""
        if self.role != "queued":
            return None
        with self._state() as state:
            for number, entry in enumerate(state["queue"], 1):
                if entry["id"] == self.id:
                    entry["polled"] = time.time()
                    return number
        return None

    def find_queued(self, who):
        return [entry for entry in self.status()["queue"] if who in (entry["id"], entry["name"])]

    def drop_queued(self, who):
        """Drops someone's queue place by hand (its id or name). The places matching: only a single match is dropped,
        several sessions can share a name."""
        with self._state() as state:
            matches = [entry for entry in state["queue"] if who in (entry["id"], entry["name"])]
            if len(matches) == 1:
                state["queue"].remove(matches[0])
                state["log"].append(f"{time.strftime('%H:%M')} {matches[0]['name']} ({matches[0]['worktree']}): "
                                    f"{matches[0]['what']}. Dropped from the queue by hand")
            return matches

    def still_held(self):
        """Whether duo.json still names this process's hold or join."""
        with self._state(write=False) as state:
            holder = state["holder"]
            return bool(holder) and (holder.get("id") == self.id or any(join["id"] == self.id for join in holder.get("joined", [])))

    def touch(self):
        with self._state() as state:
            if state["holder"] and state["holder"]["worktree"] == self.worktree:
                state["holder"]["last_used"] = time.time()

    def mark_kept(self):
        """Marks this process's hold as a kept pair before it parks it (keeper_stop, over_cap)."""
        with self._state() as state:
            if (holder := state["holder"]) and holder["id"] == self.id:
                holder["kept"] = True

    def take_kept(self, capped=False):
        """A command of this checkout that joined a kept pair's keeper takes the hold over (capped: an interactive
        one's, as acquire); the keeper ends without stopping the games. False when there is no such hold or its keeper
        is already stopping it."""
        if self.role != "joined":
            return False
        with self._state() as state:
            holder = state["holder"]
            if not holder or not holder.get("kept") or holder.get("stopping") or holder["worktree"] != self.worktree:
                return False
            mine = next((join for join in holder.get("joined", []) if join["id"] == self.id), None)
            if mine is None:
                return False
            self._log(state, holder, f"Kept pair taken over by {self.name}")
            state["holder"] = {**self._entry(mine["what"], capped), "last_used": time.time(),
                               "joined": [join for join in holder["joined"] if join["id"] != self.id]}
        self.role = "holder"
        if holder.get("keeper") and alive(holder["token"]):
            with contextlib.suppress(ProcessLookupError):
                os.kill(holder["pid"], signal.SIGTERM)
        return True

    def leave(self):
        """Gives up this process's queue place or join (not a hold: release)."""
        if self.role in ("queued", "joined"):
            with self._state() as state:
                state["queue"] = [entry for entry in state["queue"] if entry["id"] != self.id]
                if holder := state["holder"]:
                    holder["joined"] = [join for join in holder.get("joined", []) if join["id"] != self.id]
        self._drop()

    def release(self, summary="released"):
        """Frees this process's hold with a log line (or leaves its join or queue place)."""
        if self.role != "holder":
            return self.leave()
        with self._state() as state:
            if (holder := state["holder"]) and holder["id"] == self.id:
                self._log(state, holder, summary)
                state["holder"] = None
        self._drop()

    def release_checkout(self, summary):
        """`stop` from the holding checkout: frees a keeper's hold (ending the keeper) or a stale one. A live
        process's hold (an MCP session) stays its own. True when it freed one."""
        with self._state() as state:
            holder = state["holder"]
            if not holder or holder["worktree"] != self.worktree or \
                    (self.hold_alive(holder) and not holder.get("keeper")):
                return False
            self._log(state, holder, summary)
            state["holder"] = None
        if holder.get("keeper") and alive(holder["token"]):
            with contextlib.suppress(ProcessLookupError):
                os.kill(holder["pid"], signal.SIGTERM)
        return True

    def _drop(self):
        if self.token:
            self.token.close()
        self.token, self.role, self.id = None, None, None

    # --- Keeping a hold after its process ends (games left running) ---

    def park(self, keeper_command, timeout=30):
        """Hands this process's hold to a keeper process (keeper_command + [hold id]) and lets go. False if the
        keeper did not take it (the hold is still this process's)."""
        if self.role != "holder":
            return False
        log = (self.home / f"duo-keeper{suffix(self.pair)}.log").open("a")
        process = subprocess.Popen(keeper_command + [self.id], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                   stderr=log, start_new_session=True,
                                   env={**os.environ, PAIR_ENV: str(self.pair)})
        log.close()
        ready, _, _ = select.select([process.stdout], [], [], timeout)
        if not ready or process.stdout.readline().strip() != b"ready":
            process.kill()
            return False
        process.stdout.close()
        self._drop()
        return True

    def adopt(self, hold_id):
        """The keeper's side of park: takes over the hold with its own token."""
        token = Token(self.tokens)
        with self._state() as state:
            holder = state["holder"]
            if not holder or holder["id"] != hold_id:
                token.close()
                return False
            holder.update(pid=os.getpid(), token=str(token.path), keeper=True, last_used=time.time())
            self.kept = bool(holder.get("kept"))
        self.token, self.id, self.role = token, hold_id, "holder"
        return True

    def _claim_stop(self):
        """The keeper marks its hold as stopping, so a joined command can no longer take it over (take_kept)."""
        with self._state() as state:
            if not (holder := state["holder"]) or holder["id"] != self.id:
                return False
            holder["stopping"] = True
            return True

    def keep(self, hold_id, games_running, check_seconds=30, idle_minutes=IDLE_MINUTES, ready=None):
        """The keeper: holds the duo while its games run, until stopped (SIGTERM), the games end, or idle."""
        if not self.adopt(hold_id):
            return False
        ended = threading.Event()
        if threading.current_thread() is threading.main_thread():
            signal.signal(signal.SIGTERM, lambda *_: ended.set())
        if ready:
            ready()
        quiet = 0
        if self.kept:
            check_seconds = min(check_seconds, KEPT_CHECK_SECONDS)
        while not ended.wait(check_seconds):
            with self._state(write=False) as state:
                holder = state["holder"]
                if not holder or holder["id"] != self.id:
                    break
                joined = any(alive(join["token"]) for join in holder.get("joined", []))
                waiting = [entry for entry in state["queue"] if alive(entry["token"])]
            if joined:
                quiet = 0
            elif games_running():
                quiet = 0
                if (reason := keeper_stop(holder, waiting, idle_minutes=idle_minutes)) and self._claim_stop():
                    stopped = self.stop(holder.get("stop"), holder["worktree"])
                    self.release(f"{reason}; keeper {'stopped its games' if stopped else 'could not stop its games'}")
                    return True
            else:
                quiet += 1
                if quiet >= 2:
                    self.release("Its games ended; keeper freed it")
                    return True
        self.release("Stopped; keeper freed it")
        return True
