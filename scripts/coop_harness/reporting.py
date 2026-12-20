"""Reporting for the co-op harness."""
from dataclasses import dataclass, field
from pathlib import Path
import hashlib
import json
import subprocess
import sys
from .common import (
    BOOT_FILE,
    BOOT_OPTIONS,
    DLL,
    LOADER,
    ROOT,
    SKYRIM_VERSION,
    VANILLA_HARNESS,
    duo_plugins,
)
from .errors import GameCrash, Inconclusive, TestFailure
from .evidence import observing
from .utilities import atomic_write


@dataclass
class FlowResult:
    name: str
    seconds: float
    failures: list
    restored: bool | None
    checkpoint: dict
    controls: dict = field(default_factory=dict)
    action_controls: dict = field(default_factory=dict)
    directory: Path | None = None
    commit: str = ""
    launch_dirty: bool | None = None
    harness_commit: str = ""
    harness_dirty: bool | None = None
    notes: list = field(default_factory=list)
    rounds: list = field(default_factory=list)
    launch_deaths: list = field(default_factory=list)  # launches relaunched after dying in Wine's start-up
    pair: dict = field(default_factory=dict)  # `run`'s shared pair: its use, readings and what came next (suite.py)

    @property
    def shutdown_failed(self):
        return any(phase == "shutdown" for phase, _ in self.failures)

    @property
    def verdict(self):
        if not self.failures:
            return "PASS"
        for phase, error in self.failures:
            if isinstance(error, GameCrash):
                return "FAIL"
            if phase not in ("launch", "baseline", "setup", "startup locks", "log trail", "recording"):
                if isinstance(error, TestFailure) and error.verdict == "FAIL":
                    return "FAIL"
        return "INCONCLUSIVE"

    @property
    def status(self):
        """Keep the gameplay verdict separate from a problem in the harness."""
        if self.verdict != "FAIL" and any(not isinstance(error, TestFailure) for _, error in self.failures):
            return "ERROR"
        return self.verdict

    @property
    def text(self):
        details = " | ".join(f"{phase}: {error}" for phase, error in self.failures)
        return f"{self.verdict} ({details})" if details else self.verdict


def deployed_hashes(install):
    """Hash the DLLs in the shared test install. A build may already have changed."""
    plugins = install / "Data/SKSE/Plugins"
    loader = plugins / LOADER.name
    paths = [loader, plugins / "SkyrimCoop" / DLL.name] if loader.is_file() else [plugins / "SkyrimCoop.dll"]
    paths.append(plugins / VANILLA_HARNESS.name)
    return {path.relative_to(plugins).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
            for path in paths if path.is_file()}


class Reporting:
    def loaded_harness(ctx, fresh=False):
        """The checkout's commit and dirtiness when this process loaded the harness: its code is imported once, so a
        commit made while a batch runs is not what the batch's later runs use. The entry points take it right after
        making the session, and the MCP's reload again (fresh)."""
        if fresh or getattr(ctx, "_loaded_harness", None) is None:
            ctx._loaded_harness = (ctx.git_head(ref="--verify"), ctx.checkout_dirty())
        return ctx._loaded_harness

    def harness_state(ctx):
        """(the loaded commit, dirty): dirty unless the checkout was clean at load and still is at that commit, since a
        later commit or edit (a module imported late included) may be in what runs. None when git cannot tell."""
        commit, dirty = ctx.loaded_harness()
        now, now_dirty = ctx.git_head(ref="--verify"), ctx.checkout_dirty()
        if dirty or now_dirty or (now and now != commit):
            return commit, True
        return commit, False if (dirty is False and now_dirty is False and now == commit) else None

    def checkout_dirty(ctx):
        try:
            result = subprocess.run(["git", "--no-optional-locks", "-C", str(ROOT), "status", "--porcelain"],
                                    capture_output=True, timeout=5)
            return bool(result.stdout) if result.returncode == 0 else None
        except (OSError, subprocess.TimeoutExpired):
            return None

    def record_reload(ctx, hashes, generations):
        """Both loaders acknowledged the swap. A partial swap must never claim a new deployment."""
        path = ctx.host.control / BOOT_FILE
        if not path.is_file():
            return
        if hashes != deployed_hashes(ctx.host.install):
            raise Inconclusive("deployed DLLs changed during reload")
        boot = json.loads(path.read_text())
        old = {key: boot.get(key) for key in ("revision", "dirty", "dll_sha256")}
        if hashes != old["dll_sha256"]:
            boot.update(dll_sha256=hashes, revision=ctx.git_head(ref="--verify"), dirty=ctx.checkout_dirty())
        change = dict(previous=old, generations=generations, revision=boot["revision"], dll_sha256=hashes)
        boot.setdefault("reloads", []).append(change)
        atomic_write(path, json.dumps(boot, indent=2) + "\n")
        ctx.observe("reload", **change)

    def record_restart(ctx, game, folder):
        """A scenario deliberately launched one game again. Only that process may change."""
        path = ctx.host.control / BOOT_FILE
        if not path.is_file():
            return
        boot = json.loads(path.read_text())
        pid = ctx.game_process(game.name)
        if not pid or boot.get("dll_sha256") != deployed_hashes(ctx.host.install):
            raise Inconclusive("could not verify the restarted game against the original launch")
        previous = boot["processes"].get(game.name)
        boot["processes"][game.name] = pid
        restart = dict(game=game.name or "host", previous=previous, pid=pid, folder=str(folder))
        boot.setdefault("restarts", []).append(restart)
        atomic_write(path, json.dumps(boot, indent=2) + "\n")
        ctx.observe("relaunch", **restart)

    def record_boot(ctx, args, folder, launch):
        boot = {key: getattr(args, key, None) for key in BOOT_OPTIONS}
        boot.update(launch, plugins=duo_plugins(args) or [], load_only=getattr(args, "load_only", False),
                    launch_deaths=list(getattr(ctx, "launch_deaths", None) or []),
                    folder=str(folder), revision=ctx.git_head(ref="--verify"), dirty=ctx.checkout_dirty(), runtime=str(SKYRIM_VERSION),
                    processes={game.name: ctx.game_process(game.name) for game in ctx.games})
        text = json.dumps(boot, indent=2) + "\n"
        atomic_write(folder / BOOT_FILE, text)
        atomic_write(ctx.host.control / BOOT_FILE, text)

    def log_trail(ctx, instance, since=0):
        """That game's plugin log lines (info and up) numbered `since` and later, and the next number (harness log_trail)."""
        response = ctx.player_command(instance, {"cmd": "log_trail", "since": since})
        return response["lines"], response["next"]

    def log_mark(ctx, instance):
        """Where that game's log trail is now: expect_logged reads from here."""
        return ctx.log_trail(instance, 1 << 62)[1]

    def expect_logged(ctx, instance, pattern, since, seconds=5.0):
        """That game's plugin log has a line matching `pattern` (a regex) at or after `since` (log_mark), within
        `seconds`; that line."""
        import re
        found = []
        def logged():
            found[:] = [line for line in ctx.log_trail(instance, since)[0] if re.search(pattern, str(line))]
            return bool(found)
        ctx.wait_for(f"[{instance or 'host'}] logs /{pattern}/", logged, seconds)
        return str(found[0])

    def trail_marks(ctx):
        """Where each game's log trail is now, to read from on a failure."""
        marks = {}
        for name in ("", "client"):
            try:
                marks[name] = ctx.log_trail(name, 1 << 62)[1]
            except (TestFailure, OSError, KeyError):
                marks[name] = None
        return marks

    def symbolized(ctx, text):
        """A log line's backtrace frames ("backtrace #NN module+0xOFF") with names (scripts/re/symbolize_crash.py); the
        lock-order checker's own frames left out."""
        if "backtrace #" not in text:
            return text
        if not ctx.SYMBOLIZE:
            sys.path.insert(0, str(ROOT / "scripts/re"))
            import symbolize_crash
            ctx.SYMBOLIZE.update(module=symbolize_crash, engine=symbolize_crash.engine_resolver())
        module = ctx.SYMBOLIZE["module"]
        out = []
        for line in text.split("\n"):
            match = module.FRAME.search(line)
            if not match:
                out.append(line)
                continue
            number, where, offset = match.group(1), match.group(2), int(match.group(3), 16)
            if where.lower() == "skyrimse.exe":
                name = ctx.SYMBOLIZE["engine"](offset)
            elif where.lower().startswith(DLL.stem.lower()):
                name = module.symbolize_ours(DLL, offset)
                if "LockOrder.cpp" in name:
                    continue
            else:
                name = ""
            out.append(f"      #{number} {where}+{offset:#x}  {name}")
        return "\n".join(out)

    def failure_digest(ctx, marks, started, failed_at, keep=60, context=10):
        """What each game saw during a failed scenario, up to the failure: its open menus, its log lines from the failing
        step on (marked '>', the last `keep`), the `context` before them and every warning and error of the scenario.
        Printed under the failure, so it explains itself."""
        step = ctx.CURRENT_STEP
        out = [f"  failing step: {step['description']}" if step["description"] else "  failing step: none waited on"]
        for name in ("", "client"):
            who = name or "host"
            try:
                lines, _ = ctx.log_trail(name, marks.get(name) or 0) if marks.get(name) is not None else ([], 0)
                open_menus = sorted(ctx.menus(name) - {"HUD Menu"})
            except (TestFailure, OSError, KeyError) as error:
                out.append(f"  [{who}] no trail: {error}")
                continue
            # A line logged within a moment of the failure is still its own; later ones are the clean-up's.
            before = [line for line in lines if line["time_ms"] / 1000 <= failed_at + 0.25]
            in_step = [line for line in before if line["time_ms"] / 1000 >= step["time"]][-keep:]
            earlier = [line for line in before if line["time_ms"] / 1000 < step["time"]]
            shown = {line["seq"] for line in earlier[-context:]}
            earlier = [line for line in earlier if line["seq"] in shown or line["level"] != "info"]
            left_out = len(lines) - len(in_step) - len(earlier)
            out.extend(ctx.screen_lines(name))
            out.append(f"  [{who}] menus open: {', '.join(open_menus) or 'none'}; log lines: {len(in_step)} in the failing step, "
                       f"{len(earlier)} before it" + (f" ({left_out} more left out)" if left_out else "") + ":")
            for line in earlier + in_step:
                at = line["time_ms"] / 1000
                mark = ">" if at >= step["time"] else " "
                level = "" if line["level"] == "info" else f"{line['level']}: "
                out.append(f"  {mark} {at - started:6.2f}s {level}{ctx.symbolized(line['text'])}")
        return "\n".join(out)

    def engine_events(ctx, instance, since=0, *, strict=False):
        """Read events and the next cursor. Use strict=True from a saved cursor to prove absence."""
        label = f"[{instance or 'host'}] engine events"
        if type(since) is not int or since < 0:
            raise Inconclusive(f"{label}: invalid starting cursor {since!r}")
        with observing(label):
            response = ctx.player_command(instance, {"cmd": "engine_events", "since": since})
        if not isinstance(response, dict):
            raise Inconclusive(f"{label}: no reply since {since}")
        events, end = response.get("events"), response.get("next")
        if not isinstance(events, list) or type(end) is not int or end < 0:
            raise Inconclusive(f"{label}: unreadable history since {since}, next {end!r}")
        if strict:
            window = f"{label} [{since}, {end})"
            if end < since:
                raise Inconclusive(f"{label}: cursor reset from {since} to {end}")
            if response.get("truncated") is not False or len(events) != end - since:
                raise Inconclusive(f"{window}: got {len(events)} events, truncated={response.get('truncated')!r}")
            for seq, event in enumerate(events, since):
                if (not isinstance(event, dict) or type(event.get("seq")) is not int or event["seq"] != seq
                        or not isinstance(event.get("kind"), str) or not event["kind"]):
                    raise Inconclusive(f"{window}: expected event {seq}, got {event!r}")
        return events, end

    def race_of(ctx, instance, actor):
        status = ctx.game(instance).read_status() or {}
        return (status.get("world") or {}).get(str(actor), {}).get("identity", {}).get("race")
