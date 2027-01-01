"""Runtime for the co-op harness."""
from pathlib import Path
import contextlib
import hashlib
import json
import math
import os
import re
import shutil
import signal
import subprocess
import sys
import time
import uuid
from local_paths import setting
from skyrim_runtime import game_executable
from .errors import GameCrash, LaunchDeath
from .reporting import deployed_hashes
from .common import (
    LAYOUT,
    PACK,
    WINDOW_SIZE,
    WINE_ERRORS,
    parse_cgroup_size,
    VERSIONLIB_NAME,
    SKSE_DLL_NAME,
    SKYRIM_VERSION,
    ADDRESS_LIBRARY,
    BUNDLED_START,
    MOD_PLUGINS,
    duo_plugins,
    CLIENT_ADDRESS,
    CLIENT_NETNS,
    CLIENT_USER,
    CONSOLE_ERRORS,
    CONSOLE_ON_REFERENCE,
    CRASH_LOGGER_FILES,
    CRASH_LOGGER_INI,
    CRASH_LOGGER_SHA256,
    CRASH_LOGGER_VERSION,
    DIRECTX_REDIST_SHA256,
    DIRECTX_REDIST_URL,
    DLL,
    DUMMY_XORG_CONFIG,
    DUO_USER,
    GAME,
    GAME_MEMORY_LIMIT_MB,
    HOST_SIDE_ADDRESS,
    LOADER,
    PLUGINS,
    PROTON,
    ROOT,
    RUNTIME,
    STEAM,
    STEAM_GAME,
    SKSE_DIR,
    TEST_HOME,
    UI_SOURCE,
    VANILLA_HARNESS,
    WINDOWS,
    XAUDIO_CACHE,
    XAUDIO_SHA256,
)


# Variables a game never needs and whose values are secrets (an API key in the shell that started the run).
SECRET_NAME = re.compile(r"KEY|TOKEN|SECRET|PASSW|CREDENTIAL|COOKIE|^(ANTHROPIC|CLAUDE|CODEX|OPENAI|GEMINI|GH|GITHUB|AWS)_",
                         re.IGNORECASE)


def late_save_sources():
    """The fetched late saves (scripts/fetch_late_saves.py): this checkout's, then the main checkout's."""
    common = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--path-format=absolute", "--git-common-dir"],
                            capture_output=True, text=True).stdout.strip()
    folders = [TEST_HOME / "late-saves/extracted"] + ([Path(common).parent / "build/coop-test/late-saves/extracted"] if common else [])
    return [path for folder in folders if folder.exists() for path in sorted(folder.rglob("*.ess"))]


# The plugin's file name before the rename: left in Plugins it would load beside ours.
OLD_DLL_NAME = "SkyrimTogetherClient.dll"
CGROUP_ROOT = Path("/sys/fs/cgroup/skyrimcoop-pack")

from .duo_lock import home_of
from .pace import PACE, played
from .pair_reuse import footprint, game_readings
from .game import main_menu_ready, player_loaded, playing_as
from .utilities import (
    atomic_write,
    log,
    set_ini,
)
if not WINDOWS:
    import pwd


PRIORITY = -10  # nice
# The fast cores of a processor that has slow ones too (Intel, 12th generation on): "0-15". The main thread sets the
# frame rate, and the kernel left it on a slow core half the time (Gate to Sovngarde in Whiterun: 45 fps, 52 on these).
FAST_CORES = Path("/sys/devices/cpu_core/cpus")


class Runtime:
    def sudo(ctx, *command):
        return subprocess.run(["sudo", "-n", *command], capture_output=True, text=True)

    def raise_wine_server(ctx, *, _game=None):
        """Gives the game's Wine server the game's priority: it sets its own back to normal as it starts."""
        servers = [str(pid) for pid in ctx.prefix_processes(_game=_game)
                   if (comm := Path(f"/proc/{pid}/comm")).exists() and comm.read_text().strip() == "wineserver"]
        if not servers or ctx.sudo("renice", "-n", str(PRIORITY), "-p", *servers).returncode != 0:
            log("warning: the Wine server runs at normal priority")

    @contextlib.contextmanager
    def shared_setup(ctx, name):
        """What both pairs use (the namespace, its delays, the duo user's Steam) is changed by one of them at a time."""
        import fcntl
        home = home_of(ROOT, TEST_HOME)
        home.mkdir(parents=True, exist_ok=True)
        with (home / f"{name}.lock").open("a") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            yield

    def ensure_client_netns(ctx):
        """The namespace, its link to this one (10.77.0.1 here, 10.77.0.2 there), NAT out and DNS; kept until reboot."""
        with ctx.shared_setup("netns"):
            ctx._set_up_client_netns()

    def _set_up_client_netns(ctx):
        if CLIENT_NETNS not in ctx.sudo("ip", "netns", "list").stdout.split():
            log(f"Creating the client's network namespace {CLIENT_NETNS} (once per boot)")
            for command in (["ip", "netns", "add", CLIENT_NETNS],
                            ["ip", "link", "add", "coop2-host", "type", "veth", "peer", "name", "coop2-ns"],
                            ["ip", "link", "set", "coop2-ns", "netns", CLIENT_NETNS],
                            ["ip", "addr", "add", f"{HOST_SIDE_ADDRESS}/24", "dev", "coop2-host"],
                            ["ip", "link", "set", "coop2-host", "up"],
                            ["ip", "netns", "exec", CLIENT_NETNS, "ip", "addr", "add", f"{CLIENT_ADDRESS}/24", "dev", "coop2-ns"],
                            ["ip", "netns", "exec", CLIENT_NETNS, "ip", "link", "set", "coop2-ns", "up"],
                            ["ip", "netns", "exec", CLIENT_NETNS, "ip", "link", "set", "lo", "up"],
                            ["ip", "netns", "exec", CLIENT_NETNS, "ip", "route", "add", "default", "via", HOST_SIDE_ADDRESS]):
                if (result := ctx.sudo(*command)).returncode != 0:
                    raise ctx.failure(f"netns setup failed: {' '.join(command)}: {result.stderr.strip()}")
        # A delay a run of this pair left on the line (line_delay) never reaches the next boot.
        ctx.clear_line_delay()
        ctx.sudo("sysctl", "-q", "-w", "net.ipv4.ip_forward=1")
        # Forwarding is dropped by default here (Docker's policy): let the namespace's traffic through, then NAT it.
        for table, chain, rule in (("filter", "FORWARD", ["-i", "coop2-host", "-j", "ACCEPT"]),
                                   ("filter", "FORWARD", ["-o", "coop2-host", "-j", "ACCEPT"]),
                                   ("nat", "POSTROUTING", ["-s", "10.77.0.0/24", "!", "-o", "coop2-host", "-j", "MASQUERADE"])):
            if ctx.sudo("iptables", "-t", table, "-C", chain, *rule).returncode != 0:
                ctx.sudo("iptables", "-t", table, "-I", chain, "1", *rule)
        resolv = Path(f"/etc/netns/{CLIENT_NETNS}/resolv.conf")
        if not resolv.exists():
            ctx.sudo("mkdir", "-p", str(resolv.parent))
            subprocess.run(["sudo", "-n", "tee", str(resolv)], input="nameserver 1.1.1.1\nnameserver 8.8.8.8\n",
                           text=True, capture_output=True)

    def in_client_netns(ctx, pid):
        """That process runs in the client's namespace."""
        mine = ctx.sudo("readlink", f"/proc/{pid}/ns/net").stdout.strip()
        theirs = ctx.sudo("ip", "netns", "exec", CLIENT_NETNS, "readlink", "/proc/self/ns/net").stdout.strip()
        return bool(mine) and mine == theirs

    def instance_runtime(ctx, *, _game=None):
        """The Steam runtime this instance's game runs in: the client user's own copy (its container hard-links the
        runtime's files, which it may only do for files it owns), refreshed when Steam updates the runtime."""
        _game = ctx.game(_game)
        if not ctx.instance_user(_game=_game):
            return RUNTIME
        copy = TEST_HOME / f"runtime-{ctx.instance_user(_game=_game)}"
        if not (copy / "VERSIONS.txt").exists() or (copy / "VERSIONS.txt").read_bytes() != (RUNTIME / "VERSIONS.txt").read_bytes():
            log(f"Copying the Steam runtime for {ctx.instance_user(_game=_game)} (once per runtime update, ~800 MB)")
            ctx.sudo("rm", "-rf", str(copy))
            ctx.sudo("install", "-d", "-o", ctx.instance_user(_game=_game), "-g", ctx.instance_user(_game=_game), str(copy))
            result = ctx.sudo("-u", ctx.instance_user(_game=_game), "rsync", "-a", "--exclude", "/var/", f"{RUNTIME}/", f"{copy}/")
            if result.returncode != 0:
                raise ctx.failure(f"copying the Steam runtime failed: {result.stderr.strip()}")
        return copy

    def instance_user(ctx, *, _game=None):
        """The OS user this instance's game runs as, when not this one: DUO_USER for both games (its Steam, not the
        player's); with CLIENT_USER (invite tests) that one for the client and this user for the host."""
        _game = ctx.game(_game)
        if CLIENT_USER:
            return CLIENT_USER if _game.name == "client" else None
        return DUO_USER or None

    def instance_users(ctx):
        return {user for game in ctx.games if (user := ctx.instance_user(_game=game))}

    def as_instance_user(ctx, command, env, *, _game=None):
        """The command run as the instance's user (sudo, the environment passed explicitly, files group-writable), so
        its game talks to that user's Steam; unchanged for this user."""
        _game = ctx.game(_game)
        user = ctx.instance_user(_game=_game)
        if not user:
            return command
        personal = {"HOME", "USER", "LOGNAME", "XDG_RUNTIME_DIR", "DBUS_SESSION_BUS_ADDRESS", "XAUTHORITY", "MAIL"}
        # HOST_HOME and its kin name this user's home, where Steam's container would find this user's Steam.
        # sudo logs its command line (journal, auth.log) and every local user can read it: no secret may ride in it.
        assignments = [f"{key}={value}" for key, value in env.items()
                       if key not in personal and not key.startswith("HOST_") and not SECRET_NAME.search(key)]
        # Its own session bus (user_bus): without one, a game's D-Bus client starts one that outlives the game.
        assignments.append(f"DBUS_SESSION_BUS_ADDRESS=unix:path={ctx.user_bus(user)}")
        ctx.ensure_client_netns()
        return ["sudo", "-n", "ip", "netns", "exec", CLIENT_NETNS, "sudo", "-u", user, "-H", "--", "env", *assignments,
                "bash", "-c", 'umask 002; exec "$@"', "_", *command]

    def null_alsa_config(ctx):
        """An ALSA configuration whose only device discards what it plays: in /tmp, which the game's container sees."""
        path = Path("/tmp/skyrimcoop-alsa-null.conf")
        text = "pcm.!default { type null }\nctl.!default { type null }\n"
        if not path.exists() or path.read_text() != text:
            path.write_text(text)
            path.chmod(0o644)
        return path

    def user_bus(ctx, user):
        """A session bus for that user, started once and left running (the client user has no desktop session)."""
        path = Path(f"/tmp/skyrimcoop-{user}-bus")
        if not path.is_socket():
            subprocess.run(["sudo", "-n", "-u", user, "-H", "dbus-daemon", "--session", f"--address=unix:path={path}",
                            "--fork", "--nopidfile"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return path

    def game_env(ctx, *, _game=None):
        _game = ctx.game(_game)
        env = dict(os.environ)
        steam = Path(f"/home/{ctx.instance_user(_game=_game)}/.steam/steam") if ctx.instance_user(_game=_game) else STEAM
        env.update(SteamAppId="489830", SteamGameId="489830", STEAM_COMPAT_DATA_PATH=str(_game.prefix),
                   STEAM_COMPAT_CLIENT_INSTALL_PATH=str(steam),
                   # Proton's gamepad helper for launcher windows: a core's worth of work while the game starts.
                   PROTON_USE_XALIA="0",
                   # Wine's err: lines and who ends a process (process channel) reach proton.log: a start-up death
                   # (`failed (731)`) shows its cause or its killer; fixme: stays off. Proton's default, -all, hides all.
                   WINEDEBUG=env.get("WINEDEBUG", WINE_ERRORS),
                   SKYRIMCOOP_LOG_LEVEL=env.get("SKYRIMCOOP_LOG_LEVEL", "debug"),
                   # A use after free stops at its first read (HeapHistory.h); about 500 MB a game. 0 turns it off.
                   SKYRIMCOOP_HEAP_QUARANTINE=env.get("SKYRIMCOOP_HEAP_QUARANTINE", "0" if PACK else "256"),
                   # A pack's loads are slow under the lock-order checker (1:45 more per coc) and the quarantine
                   # (~0:30): off there unless asked for (testing.md, The pack duo).
                   SKYRIMCOOP_LOCKORDER=env.get("SKYRIMCOOP_LOCKORDER", "0" if PACK else "1"),
                   # Its late hook hung MinHook's thread freeze once among a pack's threads.
                   SKYRIMCOOP_GRAPH_CHECK=env.get("SKYRIMCOOP_GRAPH_CHECK", "0" if PACK else "1"),
                   # `stop` kills the games: no crash report and zip from that at the next boot.
                   SKYRIMCOOP_NO_CRASH_REPORTS="1",
                   # The UI straight from the repo (Wine's Z: is /): edits show up in game within a second.
                   SKYRIMCOOP_UI_DIR=env.get("SKYRIMCOOP_UI_DIR", "Z:" + str(ctx.ui_assets(_game=_game)).replace("/", "\\")))
        if _game.name:
            env["SKYRIMCOOP_INSTANCE"] = _game.name
        env["TRACY_PORT"] = str(_game.tracy_port)
        overrides = [o for o in env.get("WINEDLLOVERRIDES", "").split(";") if o]
        if PACK:
            for entry in PACK.get("winedlloverrides", []):
                if entry and entry not in overrides:
                    overrides.append(entry)
            if (GAME / "d3dcompiler_47.dll").exists() and not any(o.split("=", 1)[0] == "d3dcompiler_47" for o in overrides):
                overrides.append("d3dcompiler_47=n,b")
        if not ctx.builtin_xaudio() and not any(o.split("=", 1)[0] == "xaudio2_7" for o in overrides):
            overrides.append("xaudio2_7=n")  # Microsoft's, installed by install_native_xaudio
        if ctx.instance_user(_game=_game):  # in its namespace: reachable on its link
            env["SKYRIMCOOP_COMMAND_ADDRESS"] = CLIENT_ADDRESS
            # No sound server as that user: Wine's ALSA driver plays to ALSA's null device (never this user's
            # sound card). A device is needed: without one no voice line starts (dive-*, copy-ends-voice-line).
            if "winepulse.drv=d" not in overrides:
                overrides.append("winepulse.drv=d")
            env["ALSA_CONFIG_PATH"] = str(ctx.null_alsa_config())
            if _game.name and not ctx.instance_user(_game=ctx.host):  # the host across the link, else loopback
                env["SKYRIMCOOP_JOIN_HOST"] = HOST_SIDE_ADDRESS
        if overrides:
            env["WINEDLLOVERRIDES"] = ";".join(overrides)
        if not ctx.shown(_game=_game):
            env["DISPLAY"] = _game.display
        return env

    def uses_prefix(ctx, environ, keys=("STEAM_COMPAT_DATA_PATH", "WINEPREFIX"), *, _game=None):
        """That process environment names our test prefix, in any path spelling (another worktree's build/
        link, or Steam's rewrite of STEAM_COMPAT_DATA_PATH while WINEPREFIX keeps ours)."""
        _game = ctx.game(_game)
        prefix = _game.prefix.resolve()
        for line in environ.split(b"\0"):
            key, _, value = line.partition(b"=")
            if key.decode(errors="replace") in keys and value:
                path = Path(value.decode(errors="replace").rstrip("/"))
                path = path.parent if path.name == "pfx" else path
                try:
                    if path.resolve() == prefix:
                        return True
                except OSError:
                    pass
        return False

    def process_environs(ctx):
        """{pid: environment} of every process; the client user's through one sudo (its /proc environ is not ours)."""
        environs, theirs = {}, []
        uids = {pwd.getpwnam(user).pw_uid for user in ctx.instance_users()}
        for entry in Path("/proc").iterdir():
            if entry.name.isdigit() and int(entry.name) != os.getpid():
                try:
                    environs[int(entry.name)] = (entry / "environ").read_bytes()
                except PermissionError:
                    with contextlib.suppress(OSError):
                        if entry.stat().st_uid in uids:
                            theirs.append(entry.name)
                except OSError:
                    pass
        if theirs:
            script = ("import json,sys\nout={}\nfor p in sys.argv[1:]:\n try: out[p]=open(f'/proc/{p}/environ','rb')"
                      ".read().hex()\n except OSError: pass\nprint(json.dumps(out))")
            result = subprocess.run(["sudo", "-n", "python3", "-c", script, *theirs], capture_output=True, text=True)
            with contextlib.suppress(ValueError):
                environs.update({int(pid): bytes.fromhex(data) for pid, data in json.loads(result.stdout).items()})
        return environs

    def signal_process(ctx, pid, sig):
        """os.kill, through sudo for the client user's processes."""
        try:
            os.kill(pid, sig)
        except PermissionError:
            subprocess.run(["sudo", "-n", "kill", f"-{sig.name.removeprefix('SIG')}", str(pid)], capture_output=True)

    def prefix_processes(ctx, *, _game=None):
        """PIDs started for our test prefix (matched by environment, so nothing else is touched)."""
        _game = ctx.game(_game)
        return [pid for pid, environ in ctx.process_environs().items() if ctx.uses_prefix(environ, _game=_game)]

    def game_process(ctx, instance):
        """The instance's SkyrimSE.exe (by its wine prefix; not the launcher stubs that share the name)."""
        _game = ctx.game(instance)
        for pid, environ in ctx.process_environs().items():
            entry = Path("/proc") / str(pid)
            try:
                if "SkyrimSE.exe" in (entry / "cmdline").read_bytes().decode(errors="replace") and \
                        ctx.uses_prefix(environ, ("WINEPREFIX",), _game=_game) and \
                        int((entry / "statm").read_text().split()[1]) * 4096 > 100 << 20:
                    return pid
            except (OSError, ValueError, IndexError):
                pass
        raise ctx.failure(f"[{instance or 'host'}] no running SkyrimSE.exe")

    def game_exited(ctx, instance, pid):
        """The captured Skyrim process is gone; Wine helpers may still be alive."""
        return not (Path("/proc") / str(pid)).exists()

    @contextlib.contextmanager
    def game_stalled(ctx, instance):
        """The game's process stops (as a hitch or a slow load would hold it) and runs again afterwards: what
        reaches it meanwhile waits on its socket."""
        pid = ctx.game_process(instance)
        ctx.signal_process(pid, signal.SIGSTOP)
        log(f"[{instance or 'host'}] game stalled")
        try:
            yield
        finally:
            ctx.signal_process(pid, signal.SIGCONT)
            log(f"[{instance or 'host'}] game runs again")

    def _pack_memcap_enabled(ctx):
        return bool(not WINDOWS and PACK and os.environ.get("COOP_PACK_MEMCAP", "1") not in ("", "0"))

    def _pack_mem_limit(ctx, phase, default):
        value = (PACK.get("memory_high") or {}).get(phase) if PACK else None
        return str(value or default)

    def _pack_cgroup_path(ctx, *, _game=None):
        _game = ctx.game(_game)
        return CGROUP_ROOT / f"{PACK['slug']}-{_game.name or 'host'}"

    def _sudo_write(ctx, path, text):
        return subprocess.run(["sudo", "-n", "tee", str(path)], input=text, text=True, capture_output=True)

    def _ensure_pack_cgroup(ctx, limit, *, _game=None):
        if not Path("/sys/fs/cgroup/cgroup.controllers").exists():
            return None
        cg_path = ctx._pack_cgroup_path(_game=_game)
        if ctx.sudo("mkdir", "-p", str(CGROUP_ROOT)).returncode != 0:
            log(f"warning: could not create cgroup {CGROUP_ROOT}; running pack without memory.high cap")
            return None
        subtree = CGROUP_ROOT / "cgroup.subtree_control"
        try:
            if "memory" not in subtree.read_text():
                if ctx._sudo_write(subtree, "+memory\n").returncode != 0:
                    log(f"warning: could not enable +memory on {subtree}; running pack without memory.high cap")
                    return None
        except OSError:
            return None
        if ctx.sudo("mkdir", "-p", str(cg_path)).returncode != 0:
            return None
        if not ctx._set_pack_cgroup_high(limit, _game=_game):
            ctx._remove_pack_cgroup(_game=_game)
            return None
        return cg_path

    def apply_pack_world_memcap(ctx, *, _game=None):
        if ctx._pack_memcap_enabled():
            return ctx._set_pack_cgroup_high(ctx._pack_mem_limit("world", "2560M"), _game=_game)
        return False

    def _set_pack_cgroup_high(ctx, limit, *, _game=None):
        cg_path = ctx._pack_cgroup_path(_game=_game)
        if not cg_path.exists():
            return False
        res = ctx._sudo_write(cg_path / "memory.high", f"{parse_cgroup_size(limit)}\n")
        if res.returncode != 0:
            log(f"warning: could not set memory.high={limit} on {cg_path}: {res.stderr.strip()}")
            return False
        return True

    def _remove_pack_cgroup(ctx, *, _game=None):
        cg_path = ctx._pack_cgroup_path(_game=_game)
        if cg_path.exists():
            ctx.sudo("rmdir", str(cg_path))

    def stop_game(ctx, *, _game=None):
        _game = ctx.game(_game)
        pids = ctx.prefix_processes(_game=_game)
        for sig in (signal.SIGTERM, signal.SIGKILL):
            for pid in pids:
                try:
                    ctx.signal_process(pid, sig)
                except ProcessLookupError:
                    pass
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline and (pids := ctx.prefix_processes(_game=_game)):
                time.sleep(0.2)
            if not pids:
                if ctx._pack_memcap_enabled():
                    ctx._remove_pack_cgroup(_game=_game)
                return True
        stopped = not ctx.prefix_processes(_game=_game)
        if stopped and ctx._pack_memcap_enabled():
            ctx._remove_pack_cgroup(_game=_game)
        return stopped

    def check_prerequisites(ctx):
        ctx.ensure_duo_game()
        required = [GAME / "SkyrimSE.exe", GAME / "skse64_loader.exe", PROTON / "proton", RUNTIME / "run", DLL]
        missing = [str(path) for path in required if not path.exists()]
        if missing:
            ver_prefix = f"COOP_SKYRIM_VERSION={SKYRIM_VERSION.removesuffix('.0')} " if SKYRIM_VERSION != "1.7.104.0" else ""
            hint = (f"\nBuild the DLL: {ver_prefix}scripts/xmake-msvc.sh f -m dev && "
                    f"{ver_prefix}scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin && "
                    f"{ver_prefix}scripts/xmake-msvc.sh build -j8 SkyrimCoopLoader")
            raise ctx.failure("Missing:\n  " + "\n  ".join(missing) + hint)
        # Skyrim's DRM needs the Steam of each game's user: this user's must be running; DUO_USER's starts on launch.
        if any(not ctx.instance_user(_game=game) for game in ctx.games) and \
                subprocess.run(["pgrep", "-u", str(os.getuid()), "-x", "steam"], capture_output=True).returncode != 0:
            raise ctx.failure("Steam must be running (Skyrim's DRM needs it).")
        if (PLUGINS / "skyrim_coop_hooks.dll").exists():
            raise ctx.failure(f"Remove the old relay plugin first: {PLUGINS / 'skyrim_coop_hooks.dll'}")

    def ensure_duo_game(ctx):
        """The duo's own game folder (GAME): the Steam install's files linked, real Data/SKSE/Plugins for our deploys,
        so the player's Skyrim is never changed. Both this user and DUO_USER write in it (ACLs). When PACK is managed
        (pack.json), the prepared pack directory is kept intact instead of relinking from source."""
        if PACK and PACK.get("managed"):
            plugins = GAME / "Data/SKSE/Plugins"
            plugins.mkdir(parents=True, exist_ok=True)
            for name in ("Debug.log", "Logs"):
                log_path = GAME / name
                if log_path.is_symlink():
                    log_path.unlink()
            if expected_sha := PACK.get("plugins_sha256"):
                plugins_txt = PACK["local"] / "Plugins.txt" if PACK.get("local") else None
                if not plugins_txt or not plugins_txt.is_file():
                    raise ctx.failure(f"pack {PACK['name']} requires Plugins.txt matching plugins_sha256, but it is missing "
                                      f"({plugins_txt or 'local not set'}); rerun prepare-pack.sh")
                current_sha = hashlib.sha256(plugins_txt.read_bytes()).hexdigest()
                if current_sha.lower() != expected_sha.lower():
                    raise ctx.failure(f"{plugins_txt} changed since {GAME} was prepared (got {current_sha[:12]}, "
                                      f"expected {expected_sha[:12]}); rerun prepare-pack.sh")
            me = pwd.getpwuid(os.getuid()).pw_name
            for user in ctx.instance_users():
                res = ctx.sudo("setfacl", "-R", "-m", f"u:{user}:rwX,d:u:{user}:rwX,u:{me}:rwX,d:u:{me}:rwX", str(GAME / "Data/SKSE"))
                if res is not None and res.returncode != 0:
                    raise ctx.failure(f"setfacl failed on {GAME / 'Data/SKSE'}: {res.stderr.strip()}")
            return
        if GAME == STEAM_GAME:
            return
        plugins = GAME / "Data/SKSE/Plugins"
        plugins.mkdir(parents=True, exist_ok=True)
        # Ours, SKSE's plugin folder and the bundled start are the duo's own; everything else is the Steam install's.
        own = {"Data", "SkyrimSELauncher.exe", "SkyrimSE.exe", "Debug.log", "Logs"}
        # Mutable logs must never point into the player's Steam install (Bethesda opens Debug.log on startup).
        for name in ("Debug.log", "Logs"):
            log_path = GAME / name
            if log_path.is_symlink():
                log_path.unlink()
        own.update(source.name for source in STEAM_GAME.glob("skse64_*") if source.suffix in (".exe", ".dll"))
        own_data = {"SKSE", "Scripts", BUNDLED_START} | ({"ShaderCache"} if PACK else set())
        if PACK:
            ctx.link_pack_tree(own, own_data)
        else:
            for folder, skip in ((STEAM_GAME, own), (STEAM_GAME / "Data", own_data)):
                target = GAME if folder == STEAM_GAME else GAME / "Data"
                # Links left from another install (moved or switched) go: only this install's files are linked.
                for link in target.iterdir():
                    if link.is_symlink() and link.readlink() != folder / link.name:
                        link.unlink()
                for source in folder.iterdir():
                    link = target / source.name
                    if source.name not in skip and not link.is_symlink() and not link.exists():
                        link.symlink_to(source)
        ctx.copy_if_changed(game_executable(STEAM_GAME, SKYRIM_VERSION), GAME / "SkyrimSE.exe", compare_contents=True)
        for name in ("skse64_loader.exe", SKSE_DLL_NAME):
            ctx.copy_if_changed(SKSE_DIR / name, GAME / name, compare_contents=True)
        ctx.copy_if_changed(ADDRESS_LIBRARY / VERSIONLIB_NAME, plugins / VERSIONLIB_NAME, compare_contents=True)
        ctx.stage_skse_scripts()
        me = pwd.getpwuid(os.getuid()).pw_name
        for user in ctx.instance_users():
            ctx.sudo("setfacl", "-R", "-m", f"u:{user}:rwX,d:u:{user}:rwX,u:{me}:rwX,d:u:{me}:rwX", str(GAME / "Data/SKSE"))

    def link_pack_tree(ctx, own, own_data):
        """A pack duo's game folder as a real tree of hardlinks to the pack's files, on the pack's filesystem: plugins
        that walk Data (CRDW) fastfail on symlinks. The files stay the player's and read-only to the duo's user;
        files the pack no longer has are removed."""
        GAME.chmod(0o2777)  # the duo's user writes its logs here
        # Read access for the duo's user: SkyrimModSync rewrites files with mode 600, whose mask hides an older ACL.
        for user in ctx.instance_users():  # the mask is recomputed: other named entries keep their rights
            ctx.sudo("setfacl", "-R", "-m", f"u:{user}:rX", str(STEAM_GAME))
        if os.stat(GAME).st_dev != os.stat(STEAM_GAME).st_dev:
            raise ctx.failure(f"the pack duo's folder {GAME} must be on the pack's filesystem ({STEAM_GAME})")
        expected = set()
        for source in STEAM_GAME.rglob("*"):
            relative = source.relative_to(STEAM_GAME)
            top = relative.parts[0]
            if (top in own and top != "Data") or (top == "Data" and len(relative.parts) > 1 and relative.parts[1] in own_data):
                continue
            target = GAME / relative
            if source.is_dir():
                target.mkdir(exist_ok=True)
                continue
            expected.add(relative)
            if not target.exists() or target.stat().st_ino != source.stat().st_ino:
                target.unlink(missing_ok=True)
                os.link(source, target)
        expected |= ctx.mirror_pack_files()
        # What the last staging put here and the pack no longer has (a removed mod's files): gone.
        manifest = GAME / ".pack-staged.txt"
        previous = set(manifest.read_text().splitlines()) if manifest.exists() else set()
        for relative in previous - {str(path) for path in expected}:
            (GAME / relative).unlink(missing_ok=True)
        manifest.write_text("\n".join(sorted(str(path) for path in expected)) + "\n")

    def mirror_pack_files(ctx):
        """A pack duo's own copy of the pack's Data/SKSE and Data/ShaderCache: the games write there (settings,
        caches, logs), and the harness's ACLs must not reach the player's files. Our own plugin and CrashLogger are
        left out: the harness deploys its own. Copied again when the pack's file changed; returns what it staged."""
        source_root = STEAM_GAME / "Data"
        staged = set()
        for folder in ("SKSE", "ShaderCache"):
            for source in sorted((source_root / folder).rglob("*")):
                relative = source.relative_to(source_root)
                parts = relative.parts
                if len(parts) > 2 and parts[1] == "Plugins" and parts[2].lower().startswith(("skyrimcoop", "crashlogger")):
                    continue
                target = GAME / "Data" / relative
                if source.is_dir():
                    target.mkdir(parents=True, exist_ok=True)
                    continue
                staged.add(Path("Data") / relative)
                stat = source.stat()
                if not target.exists() or target.stat().st_size != stat.st_size or target.stat().st_mtime != stat.st_mtime:
                    temporary = target.with_name(target.name + ".tmp")  # a running game keeps the file it mapped
                    shutil.copyfile(source, temporary)
                    os.utime(temporary, (stat.st_atime, stat.st_mtime))
                    os.replace(temporary, target)
        return staged

    def stage_skse_scripts(ctx):
        scripts = GAME / "Data/Scripts"
        if scripts.is_symlink():
            scripts.unlink()
        scripts.mkdir(parents=True, exist_ok=True)
        for source in (STEAM_GAME / "Data/Scripts").glob("*"):
            target = scripts / source.name
            if source.is_file() and not target.exists():
                ctx.copy_if_changed(source, target)
        for source in (SKSE_DIR / "Data/Scripts").glob("*.pex"):
            ctx.copy_if_changed(source, scripts / source.name, compare_contents=True)

    def own_prefix(ctx, *, _game=None):
        """Wine runs a prefix only for its owner: the game's user owns it, and this user keeps access (ACLs)."""
        _game = ctx.game(_game)
        user = ctx.instance_user(_game=_game) or pwd.getpwuid(os.getuid()).pw_name
        if not _game.prefix.exists() or _game.prefix.owner() == user:
            return
        me = pwd.getpwuid(os.getuid()).pw_name
        log(f"[{_game.name or 'host'}] giving its prefix to {user}")
        ctx.sudo("chown", "-R", f"{user}:", str(_game.prefix))
        ctx.sudo("setfacl", "-R", "-m", f"u:{me}:rwX,d:u:{me}:rwX", str(_game.prefix))

    def copy_if_changed(ctx, source, target, *, compare_contents=False):
        """Replaces target atomically (a running game keeps the file it mapped); True if it changed."""
        target.parent.mkdir(parents=True, exist_ok=True)
        stat = source.stat()
        if target.exists() and target.stat().st_size == stat.st_size and target.stat().st_mtime >= stat.st_mtime:
            if not compare_contents or hashlib.sha256(source.read_bytes()).digest() == hashlib.sha256(target.read_bytes()).digest():
                return False
        temporary = target.with_name(target.name + ".tmp")
        shutil.copy2(source, temporary)
        os.replace(temporary, target)
        log(f"Deployed {source.relative_to(ROOT) if source.is_relative_to(ROOT) else source} ({stat.st_size // 1024} KB)")
        return True

    def deploy_ui(ctx):
        """The in-game UI's documents, styles and fonts: Plugins/SkyrimCoop/ui (UiService)."""
        for source in sorted(UI_SOURCE.rglob("*")):
            if source.is_file():
                ctx.copy_if_changed(source, PLUGINS / "SkyrimCoop/ui" / source.relative_to(UI_SOURCE))

    def require_test_harness(ctx):
        """These scripts drive the plugin through its test harness (Code/harness/TestHarness), which only
        builds configured with --test_harness=y have; a player build would never answer."""
        if b"SkyrimCoopHotReload" not in DLL.read_bytes():
            raise ctx.failure(f"{DLL} has no test harness. Configure with scripts/xmake-msvc.sh f -m dev "
                              "(it turns on --test_harness=y) and build again.")

    def deploy_dll(ctx):
        """With the loader built: Plugins/SkyrimCoopLoader.dll loads Plugins/SkyrimCoop/<client>.
        Otherwise the client is the SKSE plugin. Never both: the client would load twice."""
        ctx.require_test_harness()
        ctx.deploy_ui()
        direct = PLUGINS / "SkyrimCoop.dll"
        (PLUGINS / OLD_DLL_NAME).unlink(missing_ok=True)
        if LOADER.exists():
            direct.unlink(missing_ok=True)
            ctx.copy_if_changed(LOADER, PLUGINS / LOADER.name, compare_contents=True)
            ctx.copy_if_changed(DLL, PLUGINS / "SkyrimCoop" / DLL.name, compare_contents=True)
        else:
            (PLUGINS / LOADER.name).unlink(missing_ok=True)
            ctx.copy_if_changed(DLL, direct, compare_contents=True)

    def deploy_crash_logger(ctx):
        cache = ROOT / f"build/third_party/crashlogger-{CRASH_LOGGER_VERSION}"
        if not all((cache / name).exists() for name in CRASH_LOGGER_FILES):
            archive = cache.with_suffix(".7z")
            cache.mkdir(parents=True, exist_ok=True)
            url = (f"https://github.com/alandtse/CrashLoggerSSE/releases/download/v{CRASH_LOGGER_VERSION}/"
                   f"CrashLogger_{CRASH_LOGGER_VERSION}.7z")
            log(f"Downloading CrashLoggerSSE {CRASH_LOGGER_VERSION}")
            subprocess.run(["curl", "-sSfL", "-o", str(archive), url], check=True)
            import hashlib
            digest = hashlib.sha256(archive.read_bytes()).hexdigest()
            if digest != CRASH_LOGGER_SHA256:
                archive.unlink()
                raise ctx.failure(f"CrashLoggerSSE archive checksum mismatch: {digest}")
            subprocess.run(["7z", "e", "-y", f"-o{cache}", str(archive), "SKSE/Plugins/*"], check=True,
                           stdout=subprocess.DEVNULL)
        for name in CRASH_LOGGER_FILES:
            ctx.copy_if_changed(cache / name, PLUGINS / name)
        # The plugin fills in every other key (and its comment) on start.
        (PLUGINS / "CrashLogger.ini").write_text(CRASH_LOGGER_INI)

    @staticmethod
    def builtin_xaudio():
        """COOP_BUILTIN_XAUDIO=1: the games run Wine's builtin xaudio2_7, as players do (testing.md, Native XAudio)."""
        return setting("COOP_BUILTIN_XAUDIO", "") == "1"

    def native_xaudio(ctx):
        """Microsoft's x64 xaudio2_7.dll from the DirectX June 2010 redistributable, fetched once from Microsoft into
        the shared cache and checked by SHA-256 (redistributable and DLL). Fails rather than fall back to the builtin."""
        cache = XAUDIO_CACHE
        dll = cache / "xaudio2_7.dll"
        if dll.exists() and hashlib.sha256(dll.read_bytes()).hexdigest() == XAUDIO_SHA256:
            return dll
        redist = cache / "directx_Jun2010_redist.exe"
        cache.mkdir(parents=True, exist_ok=True)
        if not redist.exists() or hashlib.sha256(redist.read_bytes()).hexdigest() != DIRECTX_REDIST_SHA256:
            log("Downloading Microsoft's DirectX June 2010 redistributable (XAudio2_7, ~100 MB)")
            partial = redist.with_suffix(".part")
            fetched = subprocess.run(["curl", "-sSfL", "-A", "curl", "-o", str(partial), DIRECTX_REDIST_URL],
                                     capture_output=True, text=True)
            if fetched.returncode != 0:
                partial.unlink(missing_ok=True)
                raise ctx.failure(f"Microsoft's XAudio2_7 is missing and could not be downloaded "
                                  f"({fetched.stderr.strip() or fetched.returncode}): {DIRECTX_REDIST_URL}. "
                                  f"COOP_BUILTIN_XAUDIO=1 runs Wine's builtin instead.")
            digest = hashlib.sha256(partial.read_bytes()).hexdigest()
            if digest != DIRECTX_REDIST_SHA256:
                partial.unlink()
                raise ctx.failure(f"DirectX redistributable checksum mismatch: {digest}")
            os.replace(partial, redist)
        if not shutil.which("cabextract"):
            raise ctx.failure("cabextract is needed to unpack Microsoft's XAudio2_7 (apt install cabextract)")
        work = cache / "extract"
        shutil.rmtree(work, ignore_errors=True)
        work.mkdir()
        subprocess.run(["cabextract", "-q", "-d", str(work), "-F", "Jun2010_XAudio_x64.cab", str(redist)], check=True,
                       capture_output=True)
        subprocess.run(["cabextract", "-q", "-L", "-d", str(work), "-F", "xaudio2_7.dll",
                        str(work / "Jun2010_XAudio_x64.cab")], check=True, capture_output=True)
        digest = hashlib.sha256((work / "xaudio2_7.dll").read_bytes()).hexdigest()
        if digest != XAUDIO_SHA256:
            raise ctx.failure(f"xaudio2_7.dll from the redistributable has checksum {digest}, expected {XAUDIO_SHA256}")
        os.replace(work / "xaudio2_7.dll", dll)
        shutil.rmtree(work, ignore_errors=True)
        return dll

    def install_native_xaudio(ctx, *, _game=None):
        """The prefix's system32 holds Microsoft's xaudio2_7.dll, registered as winetricks' xact_x64 does (regsvr32);
        game_env sets xaudio2_7=n. A prefix that already has it (by hash) is left alone; one that does not (a new
        prefix, or Proton put its builtin back) gets it now. True if it changed."""
        _game = ctx.game(_game)
        if ctx.builtin_xaudio():
            return False
        target = _game.prefix / "pfx/drive_c/windows/system32/xaudio2_7.dll"
        if target.exists() and hashlib.sha256(target.read_bytes()).hexdigest() == XAUDIO_SHA256:
            return False
        source = ctx.native_xaudio()
        temporary = target.with_name(target.name + ".tmp")
        shutil.copyfile(source, temporary)
        os.replace(temporary, target)
        log(f"[{_game.name or 'host'}] installed Microsoft's xaudio2_7.dll in its prefix; registering it")
        env = ctx.game_env(_game=_game)
        registered = subprocess.run(
            ctx.as_instance_user([str(ctx.instance_runtime(_game=_game) / "run"), "--", str(PROTON / "proton"), "run",
                                  "regsvr32", "/s", "xaudio2_7.dll"], env, _game=_game),
            env=env, cwd=_game.install, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=300)
        if registered.returncode != 0:
            raise ctx.failure(f"regsvr32 xaudio2_7.dll failed in the {_game.name or 'host'}'s prefix "
                              f"(exit {registered.returncode})")
        return True

    def crash_logs(ctx, name):
        """CrashLoggerSSE's logs for a game instance, oldest first."""
        directory = ctx.game(name).my_games / "SKSE"
        return sorted(path for path in directory.glob("crash-*.log") if path.suffixes == [".log"])

    def plugin_log(ctx, name):
        return ctx.game(name).install / f"Data/SKSE/Plugins/logs/tp_client{'-' + name if name else ''}.log"

    def settle_crash_log(ctx, crash_log, timeout=30, *, _game=None):
        """Waits for CrashLoggerSSE to finish writing (the file stops growing for 2s, or the game is
        gone): reporting or stopping the game earlier cuts the log short."""
        _game = ctx.game(_game)
        deadline = time.monotonic() + timeout
        size, stable_since = -1, time.monotonic()
        while time.monotonic() < deadline:
            current = crash_log.stat().st_size if crash_log.exists() else 0
            if current != size:
                size, stable_since = current, time.monotonic()
            elif time.monotonic() - stable_since >= 2 or not ctx.prefix_processes(_game=_game):
                return
            time.sleep(0.25)

    def kept_logs(ctx, crash_log):
        """Both games' plugin logs kept beside a crash log (crash-<time>.host.log, .client.log): the next boot rewrites
        them, and the other game's log shows what it sent before the crash."""
        return {name: crash_log.with_suffix(f".{name or 'host'}.log") for name in ("", "client")}

    def crash_report(ctx, name, crash_log, ours=True):
        """The crash's report; with `ours`, our plugin's log adds the breadcrumbs and heap history."""
        _game = ctx.game(name)
        ctx.settle_crash_log(crash_log, _game=_game)
        kept = ctx.kept_logs(crash_log)
        for game, path in kept.items():
            if not path.exists() and ctx.plugin_log(game).exists():
                shutil.copyfile(ctx.plugin_log(game), path)
        sys.path.insert(0, str(ROOT / "scripts/re"))
        import crash_report as report
        return report.report(crash_log, kept[name] if ours and kept[name].exists() else ctx.plugin_log(name) if ours else None)

    def check_for_crash(ctx):
        if time.monotonic() < ctx._next_crash_check:
            return
        ctx._next_crash_check = time.monotonic() + 1.0
        for name in ("", "client"):
            new = [path for path in ctx.crash_logs(name) if path not in ctx.KNOWN_CRASHES[name]]
            if new:
                ctx.KNOWN_CRASHES[name].update(new)
                # Before its heartbeat, a crash its proton.log explains (no window: explorer died) is a launch death.
                if (pending := ctx.pending_launches.get(name)) and \
                        (signature := ctx.proton_death(pending["launcher"])):
                    raise LaunchDeath(name, signature, new)
                raise GameCrash(f"{name or 'host'} crashed:\n" + ctx.crash_report(name, new[-1]))

    def remove_plugin(ctx):
        (PLUGINS / OLD_DLL_NAME).unlink(missing_ok=True)
        (PLUGINS / "SkyrimCoop.dll").unlink(missing_ok=True)
        (PLUGINS / LOADER.name).unlink(missing_ok=True)
        (PLUGINS / VANILLA_HARNESS.name).unlink(missing_ok=True)

    def ensure_virtual_display(ctx, *, _game=None):
        """Starts an off-screen X server for the game unless one is already running. The GPU still
        renders (Vulkan presents to it); only the window is invisible. Prefers Xorg's dummy driver,
        which reports a real 60 Hz mode: on Xvfb (0 Hz) DXVK divides by zero in Skyrim's renderer init."""
        _game = ctx.game(_game)
        if not shutil.which("xdpyinfo"):
            raise ctx.failure("Off-screen displays require xdpyinfo (x11-utils on Debian and Ubuntu)")
        socket = Path("/tmp/.X11-unix") / f"X{_game.display.lstrip(':')}"

        def ready():
            # A crashed Xorg can leave its socket behind. Let Xorg handle stale files itself.
            if not socket.exists():
                return False
            try:
                return subprocess.run(["xdpyinfo", "-display", _game.display], timeout=2,
                                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
            except subprocess.TimeoutExpired:
                return False

        if ready():
            ctx.allow_instance_user(_game=_game)
            return
        log_file = TEST_HOME / f"xorg-display{_game.display.replace(':', '-')}.log"
        log_file.parent.mkdir(parents=True, exist_ok=True)
        if (Path("/etc/X11") / DUMMY_XORG_CONFIG).exists() and Path("/usr/lib/xorg/Xorg").exists():
            # The real binary: the Xorg wrapper only lets console users start a server.
            command = ["/usr/lib/xorg/Xorg", _game.display, "-config", DUMMY_XORG_CONFIG, "-noreset",
                       "-nolisten", "tcp", "-logfile", str(log_file)]
        else:
            log("Using Xvfb (0 Hz, Skyrim will crash); run `coop_test.py setup-display` once for the dummy Xorg")
            command = ["Xvfb", _game.display, "-screen", "0", "1920x1080x24", "-nolisten", "tcp"]
        server = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        deadline = time.monotonic() + 10
        while not ready():
            if server.poll() is not None or time.monotonic() > deadline:
                raise ctx.failure(f"Off-screen X server did not start on {_game.display} (see {log_file})")
            time.sleep(0.1)
        ctx.allow_instance_user(_game=_game)

    def shown(ctx, *, _game=None):
        """That game runs on the desktop (`--visible` for all, or `play`'s one game), not its off-screen display."""
        _game = ctx.game(_game)
        return ctx.VISIBLE is True or (isinstance(ctx.VISIBLE, (set, frozenset)) and _game.name in ctx.VISIBLE)

    def window(ctx, *, _game=None):
        """That game's window in pixels. A player on the desktop gets the whole layout."""
        return LAYOUT if not WINDOWS and ctx.shown(_game=_game) else WINDOW_SIZE

    def ui_assets(ctx, *, _game=None):
        """The UI's folder for this game: the repo's, unless its user cannot read that (a worktree in a private home): then
        the copy deploy_ui made. Without it the party and join panels never load."""
        user = ctx.instance_user(_game=ctx.game(_game))
        if not user or not subprocess.run(["sudo", "-n", "-u", user, "test", "-r", str(UI_SOURCE / "party.rml")],
                                          capture_output=True).returncode:
            return UI_SOURCE
        return PLUGINS.resolve() / "SkyrimCoop/ui"

    def allow_instance_user(ctx, *, _game=None):
        """Lets the instance's user draw on its display (xhost)."""
        _game = ctx.game(_game)
        if user := ctx.instance_user(_game=_game):
            subprocess.run(["xhost", f"+SI:localuser:{user}"], env={**os.environ, "DISPLAY": ctx.game_env(_game=_game)["DISPLAY"]},
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def ensure_user_steam(ctx, *, _game=None):
        """The instance user's Steam client is running (its game's Steam API needs it), started silently on the game's
        display if not. Logged in once by hand: `sudo -u coop2 -H env DISPLAY=:1 steam`."""
        _game = ctx.game(_game)
        user = ctx.instance_user(_game=_game)
        if not user:
            return
        ctx.ensure_client_netns()
        with ctx.shared_setup("steam"):  # every game of that user, of either pair, uses this one client
            ctx._start_user_steam(user, _game)

    def _start_user_steam(ctx, user, _game):
        def steam_pids():
            return [int(p) for p in subprocess.run(["pgrep", "-u", user, "-x", "steam"], capture_output=True,
                                                   text=True).stdout.split()]
        if (pids := steam_pids()) and all(ctx.in_client_netns(pid) for pid in pids):
            return
        if pids:  # outside the namespace it gets no game: restart it inside (its login is kept)
            log(f"[{_game.name}] restarting {user}'s Steam inside {CLIENT_NETNS}")
            ctx.sudo("pkill", "-u", user, "-x", "steam")
            ctx.wait_for(f"[{_game.name}] {user}'s old Steam exited", lambda: not steam_pids(), 60, _game=_game)
        ctx.allow_instance_user(_game=_game)
        subprocess.Popen(["sudo", "-n", "ip", "netns", "exec", CLIENT_NETNS, "sudo", "-u", user, "-H", "env",
                          f"DISPLAY={ctx.game_env(_game=_game)['DISPLAY']}", f"DBUS_SESSION_BUS_ADDRESS=unix:path={ctx.user_bus(user)}",
                          "/usr/games/steam", "-silent"],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        ctx.wait_for(f"[{_game.name}] {user}'s Steam is running in {CLIENT_NETNS}",
                 lambda: subprocess.run(["pgrep", "-u", user, "-f", "steamwebhelper"], capture_output=True).returncode == 0,
                 180, _game=_game)

    def setup_display(ctx):
        """One-time: the dummy video driver and its config (needs sudo)."""
        if not Path("/usr/lib/xorg/modules/drivers/dummy_drv.so").exists():
            subprocess.run(["sudo", "apt-get", "install", "-y", "xserver-xorg-video-dummy"], check=True)
        subprocess.run(["sudo", "cp", str(ROOT / "scripts/coop" / DUMMY_XORG_CONFIG), "/etc/X11/"], check=True)
        log(f"Installed /etc/X11/{DUMMY_XORG_CONFIG}")

    def enable_bundled_start(ctx, plugins=None, *, _game=None):
        """The bundled start active last; `plugins` (mods in the game's Data, MOD_PLUGINS) active before it and the other
        MOD_PLUGINS left out (a duo booted without them loads none); None keeps the load order's mods."""
        _game = ctx.game(_game)
        source = ROOT / "assets" / BUNDLED_START
        target = _game.install / "Data" / BUNDLED_START
        if not target.exists() or target.read_bytes() != source.read_bytes():
            shutil.copyfile(source, target)
        order = ctx.load_order_file(_game=_game)
        lines = order.read_text().splitlines() if order.exists() else []
        # The player's own Plugins.txt on Windows: the mods are only added, never taken out.
        mods = MOD_PLUGINS if plugins is not None and not WINDOWS else ()
        plugins = plugins or ()
        managed = {name.lower() for name in (BUNDLED_START, "Quick Start - SE.esp", *mods)}
        lines = [line for line in lines if line.lstrip("*").lower() not in managed]
        order.parent.mkdir(parents=True, exist_ok=True)
        order.write_text("\n".join(lines + [f"*{name}" for name in plugins] + [f"*{BUNDLED_START}"]) + "\n")

    def prepare_prefix(ctx, bundled_start=True, plugins=None, *, _game=None):
        _game = ctx.game(_game)
        _game.prefix.mkdir(parents=True, exist_ok=True)  # first: a fresh worktree's prefix is the game's user's too
        ctx.own_prefix(_game=_game)
        if not (_game.prefix / "pfx/drive_c/users/steamuser").exists():
            log("Creating the test Proton prefix (first run only, ~30s)...")
            subprocess.run(ctx.as_instance_user([str(ctx.instance_runtime(_game=_game) / "run"), "--", str(PROTON / "proton"), "run", "wineboot", "-u"],
                                            ctx.game_env(_game=_game), _game=_game), env=ctx.game_env(_game=_game), cwd=_game.install, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                           timeout=300)
        ctx.install_native_xaudio(_game=_game)
        _game.my_games.mkdir(parents=True, exist_ok=True)
        acl_targets = [_game.my_games]
        if PACK:
            # Older CommonLibSSE-NG plugins resolve log_directory() to Skyrim.INI/SKSE and throw if absent.
            legacy_skse_logs = _game.my_games.parent / "Skyrim.INI/SKSE"
            legacy_skse_logs.mkdir(parents=True, exist_ok=True)
            acl_targets.append(legacy_skse_logs.parent)
        if user := ctx.instance_user(_game=_game):  # made by this user: the game's user writes its SKSE logs and saves here
            for target in acl_targets:
                res = ctx.sudo("setfacl", "-R", "-m", f"u:{user}:rwX,d:u:{user}:rwX", str(target))
                if res is not None and res.returncode != 0:
                    raise ctx.failure(f"setfacl failed on {target}: {res.stderr.strip()}")
        skyrim_ini, prefs_ini = _game.my_games / "Skyrim.ini", _game.my_games / "SkyrimPrefs.ini"
        if PACK:  # refresh pack INIs and load order each boot so source/manifest changes don't leave stale settings
            docs = PACK.get("documents")
            for name, default_name in (("Skyrim.ini", "Skyrim_Default.ini"), ("SkyrimPrefs.ini", "Low.ini")):
                if docs and (docs / name).exists():
                    shutil.copyfile(docs / name, _game.my_games / name)  # copy() keeps mode 600: unreadable to coop2
                else:
                    shutil.copyfile(_game.install / default_name, _game.my_games / name)
            if PACK.get("local"):
                order = ctx.load_order_file(_game=_game)
                order.parent.mkdir(parents=True, exist_ok=True)
                for name in ("Plugins.txt", "loadorder.txt"):
                    if (PACK["local"] / name).exists():
                        shutil.copyfile(PACK["local"] / name, order.parent / name)
            pack_ini = PACK.get("skyrim_ini") or {
                "General": {"uiReferencesArrayDefaultSize": "16"},
                "Archive": {"bLoadEsmInMemory": "0", "bLoadArchiveInMemory": "0"},
            }
            set_ini(skyrim_ini, pack_ini)
            custom_path = _game.my_games / "SkyrimCustom.ini"
            custom_ini = PACK.get("skyrim_custom_ini")
            if docs and (docs / "SkyrimCustom.ini").exists():
                shutil.copyfile(docs / "SkyrimCustom.ini", custom_path)
                if custom_ini:
                    set_ini(custom_path, custom_ini)
            elif custom_ini:
                custom_path.unlink(missing_ok=True)
                set_ini(custom_path, custom_ini)
            else:
                custom_path.unlink(missing_ok=True)
        else:
            if not skyrim_ini.exists():
                shutil.copy(_game.install / "Skyrim_Default.ini", skyrim_ini)
            if not prefs_ini.exists():
                shutil.copy(_game.install / "Low.ini", prefs_ini)
        set_ini(skyrim_ini, {"General": {
            "sIntroSequence": "",                     # no Bethesda logo videos
            "sStartingConsoleCommand": "",  # 1.6.1170 only runs this at shutdown; the plugin runs boot.txt instead
            "bAlwaysActive": "1",                      # keep simulating without focus
        }, "Camera": {"fAutoVanityModeDelay": "1000000"},  # no idle camera orbiting the player
            # Tutorial popups (the map's, "Magicka Low") swallow all input until closed. A Skyrim.ini
            # setting (gIni_bShowTutorials_Interface): SkyrimPrefs.ini ignores it.
            "Interface": {"bShowTutorials": "0"}})
        width, height = ctx.window(_game=_game)
        set_ini(prefs_ini, {# The main menu's Anniversary Edition box (52156) while unseen: `coc` takes it, empty and
                                # unanswerable, into the world (docs/re/systems/message-boxes.md).
                                "General": {"bFreebiesSeen": "1"},
                                "Display": {"bFull Screen": "0", "bBorderless": "0",
                                        "iSize W": str(width), "iSize H": str(height),
                                        "iLocation X": "0", "iLocation Y": "0"},
                                # Silent test games. (Muting via PulseAudio would be remembered per app
                                # name and silence normal Skyrim too.)
                                "AudioMenu": {"fAudioMasterVolume": "0.0000"},
                                # Subtitles on, as players have them (Low.ini turns them off).
                                "Interface": {"bDialogueSubtitles": "1", "bGeneralSubtitles": "1"}})
        if bundled_start:
            ctx.enable_bundled_start(plugins, _game=_game)

    def wait_for(ctx, description, predicate, timeout, launcher=None, *, explain=None, _game=None):
        """Polls predicate until truthy, for `timeout` seconds of play (pace.py). explain(): what was seen, added to a timeout's message only (a crash stays
        as it is)."""
        _game = ctx.game(_game)
        log(description + "...")
        ctx.CURRENT_STEP.update(description=description, time=time.time())
        ctx.observe("checkpoint", phase=ctx.phase, description=description)
        deadline = played() + timeout
        while played() < deadline:
            result = predicate()
            if result:
                return result
            if launcher is not None and launcher.poll() is not None and not ctx.prefix_processes(_game=_game):
                raise ctx.failure(f"Skyrim exited while waiting: {description}")
            ctx.check_for_crash()
            PACE.watch(ctx.games)
            time.sleep(0.05)
        raise ctx.failure(f"Timed out after {timeout:.0f}s: {description}" + (f" ({explain()})" if explain else ""))

    def bring_late_save(ctx, save, *, _game=None):
        """A fresh prefix has no saves: a Late<Name> save comes from the main checkout's fetched collection
        (scripts/fetch_late_saves.py), as that script names it."""
        _game = ctx.game(_game)
        target = _game.my_games / "Saves" / f"{save}.ess"
        if target.exists() or not save.startswith("Late"):
            return
        source = next((path for path in late_save_sources() if f"Late{re.sub('[^A-Za-z0-9]', '', path.stem)}" == save), None)
        if source is None:
            raise ctx.failure(f"no save {save} in {target.parent} nor in the fetched late saves: run scripts/fetch_late_saves.py")
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
        log(f"Copied the late save {save} into {target.parent}")

    def launch(ctx, args, run_dir, *, _game=None):
        ctx.start_launch(args, run_dir, _game=_game)
        launched = ctx.await_or_relaunch(_game=_game)
        if "run_dir" in vars(ctx):
            ctx.record_restart(ctx.game(_game), run_dir)
        return launched

    def start_launch(ctx, args, run_dir, *, _game=None):
        """Prepares and starts one game without waiting for it (the duo boots both at once); await_launch waits."""
        _game = ctx.game(_game)
        if ctx.prefix_processes(_game=_game):
            raise ctx.failure("The test Skyrim is already running. Use `coop_test.py stop` first.")
        if not ctx.shown(_game=_game):
            ctx.ensure_virtual_display(_game=_game)
        else:  # the desktop's display: its user (coop2) may draw there too
            ctx.allow_instance_user(_game=_game)
        vanilla = getattr(args, "vanilla", False)
        if vanilla:  # A/B baseline: same prefix and settings, SKSE without our plugin
            ctx.remove_plugin()
            if VANILLA_HARNESS.exists():  # runs the harness's commands, nothing of ours
                ctx.copy_if_changed(VANILLA_HARNESS, PLUGINS / VANILLA_HARNESS.name, compare_contents=True)
        else:
            (PLUGINS / VANILLA_HARNESS.name).unlink(missing_ok=True)
            ctx.deploy_dll()
        ctx.deploy_crash_logger()
        main_menu = getattr(args, "main_menu", False)
        command = None if main_menu else f"load {args.save}" if args.save else f"coc {args.cell}"
        ctx.prepare_prefix(plugins=duo_plugins(args), _game=_game)
        if args.save and not main_menu:
            ctx.bring_late_save(args.save, _game=_game)
        _game.control.mkdir(parents=True, exist_ok=True)
        for stale in ("status.json", "session.txt", "console.txt", "rpc.json", "request.txt", "boot.txt"):
            (_game.control / stale).unlink(missing_ok=True)
        if command:
            atomic_write(_game.control / "boot.txt", command + "\n")  # run by the plugin at the main menu
            _game.controls.file("boot.txt")
        log(f"Launching Skyrim ({'to the main menu' if main_menu else f'start command: {command!r}'})")
        launcher = ctx.start_game(run_dir, _game=_game)
        ctx.pending_launches[_game.name] = dict(args=args, launcher=launcher, run_dir=run_dir, relaunched=False)
        return launcher

    def await_launch(ctx, args, launcher, *, _game=None):
        """Waits for a started game: our plugin's heartbeat, then the main menu or the boot command's world."""
        _game = ctx.game(_game)
        main_menu = getattr(args, "main_menu", False)
        command = None if main_menu else f"load {args.save}" if args.save else f"coc {args.cell}"
        vanilla = getattr(args, "vanilla", False)
        if vanilla and not VANILLA_HARNESS.exists():
            log(f"Vanilla run (no plugin): at the main menu, open the console (~) and type `{command}`")
            return launcher
        def heartbeat():
            if status := _game.read_status():
                return status
            if signature := ctx.launch_death(launcher, _game=_game):
                raise LaunchDeath(_game.name, signature)
            return None

        status = ctx.wait_for("Waiting for the plugin heartbeat (SKSE loaded our DLL)", heartbeat,
                          args.boot_timeout, launcher, _game=_game)
        ctx.pending_launches.pop(_game.name, None)  # our DLL runs: no longer a launch death
        log(f"Plugin alive in Skyrim (Windows PID {status['pid']})")
        if not WINDOWS:
            ctx.raise_wine_server(_game=_game)

        def arrived():
            sample = _game.read_status() or {}
            if vanilla:
                # VanillaHarness writes only a menu flag and world readiness.
                section, flag = ("game", "main_menu") if main_menu else ("session", "world_ready")
                return sample.get("vanilla") is True and sample.get(section, {}).get(flag) is True
            return main_menu_ready(sample) if main_menu else player_loaded(sample)

        target = "the main menu" if main_menu else f"the player to be in the world ({command})"
        ctx.wait_for(f"Waiting for {target}", arrived, args.world_timeout, launcher, _game=_game)
        if main_menu:
            return launcher
        log("Player is in the world")
        # The Survival Mode prompt opens on the first exterior and pauses the game until answered.
        ctx.run_console("set Survival_PlayerHasBeenPrompted to 1", _game=_game)
        ctx.apply_pack_world_memcap(_game=_game)
        return launcher

    # The named signs that a launch died in Wine's start-up, before our DLL (docs/re/crashes/2026-12-17-renderer-no-window.md).
    LOADER_DEATH = re.compile(r"^Launching .* failed \(731\)", re.M)
    PROTON_DEATHS = ("get_desktop_window failed to start explorer", "nodrv_CreateWindow")

    def launch_death(ctx, launcher, *, _game=None):
        """The signature proving this launch died in Wine's start-up before our DLL loaded, else None. Only logs
        written since the launch count; a timeout alone never does."""
        _game = ctx.game(_game)
        since, proton = getattr(launcher, "started_at", None), getattr(launcher, "proton_log", None)
        if not isinstance(since, float) or not isinstance(proton, Path):
            return None

        def fresh(path):
            try:
                return path.stat().st_mtime >= since
            except OSError:
                return False
        loader = _game.my_games / "SKSE/skse64_loader.log"
        if fresh(loader) and ctx.LOADER_DEATH.search(loader.read_text(errors="replace")):
            return "skse64_loader.log: Launching SkyrimSE.exe failed (731)"
        if signature := ctx.proton_death(launcher):
            return signature
        logs = _game.my_games / "SKSE/skse64.log", ctx.plugin_log(_game.name)
        if launcher.poll() is not None and not any(fresh(path) for path in logs):
            return "the launcher exited with no new SKSE or plugin log"
        return None

    def proton_death(ctx, launcher):
        """This launch's proton.log names Wine's start-up failure (PROTON_DEATHS), else None."""
        proton = getattr(launcher, "proton_log", None)
        if not isinstance(proton, Path) or not proton.exists():
            return None
        text = proton.read_text(errors="replace")
        marker = next((marker for marker in ctx.PROTON_DEATHS if marker in text), None)
        return marker and f"proton.log: {marker}"

    def await_or_relaunch(ctx, *, _game=None):
        """await_launch; a launch that provably died in Wine's start-up (this game's, or the other game's still
        waiting for its heartbeat) is kept, recorded in launch_deaths and started once more. A second death, or any
        crash after a heartbeat, fails as always (testing.md, Launch deaths)."""
        _game = ctx.game(_game)
        pending = ctx.pending_launches[_game.name]
        while True:
            # Either game's wait may have relaunched this one; after its heartbeat it has no record.
            pending = ctx.pending_launches.get(_game.name, pending)
            try:
                return ctx.await_launch(pending["args"], pending["launcher"], _game=_game)
            except LaunchDeath as death:
                ctx.relaunch_dead(death)

    def relaunch_dead(ctx, death):
        """Keeps and records a launch death and starts that game once more; a second death in it is raised."""
        dead = ctx.game(death.game)
        pending = ctx.pending_launches.get(death.game)
        if not pending or pending["relaunched"]:
            raise death
        name = death.game or "host"
        kept = pending["run_dir"] / f"launch-death-{name}-{time.strftime('%H%M%S', time.localtime(death.time))}"
        kept.mkdir(parents=True, exist_ok=True)
        if not ctx.stop_game(_game=dead):
            raise ctx.failure(f"{death}; its processes would not stop for the relaunch") from death
        ctx.collect_logs(kept, _game=dead)
        if isinstance(proton := getattr(pending["launcher"], "proton_log", None), Path) and proton.exists():
            shutil.copy(proton, kept / proton.name)
        crashes = set(death.crashes) | {crash for crash in ctx.crash_logs(death.game)
                                         if crash not in ctx.KNOWN_CRASHES[death.game]}
        for crash in crashes:  # its consequence (no window), kept with it, not reported again
            shutil.copy(crash, kept / crash.name)
            ctx.KNOWN_CRASHES[death.game].add(crash)
        record = dict(time=time.strftime("%H:%M:%S", time.localtime(death.time)), game=name,
                      signature=death.signature, logs=str(kept), crashes=sorted(crash.name for crash in crashes))
        ctx.launch_deaths.append(record)
        ctx.observe("launch_death", **record)
        log(f"[{name}] LAUNCH DEATH, relaunching once: {death.signature} (logs kept in {kept})")
        ctx.start_launch(pending["args"], pending["run_dir"], _game=dead)
        ctx.pending_launches[death.game]["relaunched"] = True

    def start_game(ctx, run_dir, *, _game=None):
        """Starts SKSE's loader in the game's prefix; returns the launcher process (it lives as long as the game)."""
        _game = ctx.game(_game)
        output = open(run_dir / f"proton{'-' + _game.name if _game.name else ''}.log", "w")
        ctx.ensure_user_steam(_game=_game)
        command = ctx.as_instance_user([str(ctx.instance_runtime(_game=_game) / "run"), "--", str(PROTON / "proton"), "waitforexitandrun",
                                        str(_game.install / "skse64_loader.exe")], ctx.game_env(_game=_game), _game=_game)
        if ctx._pack_memcap_enabled() and (cg_path := ctx._ensure_pack_cgroup(ctx._pack_mem_limit("boot", "6G"), _game=_game)):
            command = [
                "bash", "-c",
                'if ! echo $$ | sudo -n tee "$1/cgroup.procs" >/dev/null; then '
                'echo "warning: could not attach pid $$ to $1/cgroup.procs; running without memory.high cap" >&2; fi; '
                'exec "${@:2}"',
                "_", str(cg_path), *command,
            ]
        # Ahead of the machine's other work, which can take a game from 55 frames a second to 15.
        command = ["bash", "-c", 'sudo -n renice -n "$1" -p $$ >/dev/null || echo "warning: the game runs at normal priority" >&2; '
                   'exec "${@:2}"', "_", str(PRIORITY), *command]
        if FAST_CORES.exists():
            command = ["taskset", "-c", FAST_CORES.read_text().strip(), *command]
        started = time.time()
        launcher = subprocess.Popen(
            command,
            env=ctx.game_env(_game=_game), cwd=_game.install, stdout=output, stderr=subprocess.STDOUT, start_new_session=True)
        launcher.started_at, launcher.proton_log = started, Path(output.name)  # for launch_death
        return launcher

    def process_memory(ctx, pid):
        """A process's resident, swapped and virtual bytes."""
        fields = dict(line.split(":", 1) for line in Path(f"/proc/{pid}/status").read_text().splitlines() if ":" in line)
        return {key: int(fields.get(field, "0 kB").split()[0]) * 1024
                for key, field in (("rss_bytes", "VmRSS"), ("swap_bytes", "VmSwap"), ("virtual_bytes", "VmSize"))}

    def collect_logs(ctx, run_dir, *, _game=None):
        _game = ctx.game(_game)
        sources = {
            "status.json": _game.control / "status.json",
            "tp_client.log": ctx.plugin_log(_game.name),
            "skse64.log": _game.my_games / "SKSE/skse64.log",
            "skse64_loader.log": _game.my_games / "SKSE/skse64_loader.log",
        }
        for name, path in sources.items():
            if path.exists():
                shutil.copy(path, run_dir / (f"{_game.name}-{name}" if _game.name else name))

    def new_run_dir(ctx, kind):
        # Fast repeats and failed launch checks can finish in the same second.
        stem = time.strftime("%Y%m%d-%H%M%S") + "-" + kind
        run_dir = TEST_HOME / "runs" / stem
        index = 1
        while True:
            try:
                run_dir.mkdir(parents=True)
                return run_dir
            except FileExistsError:
                index += 1
                run_dir = run_dir.with_name(f"{stem}-{index}")

    def run_console(ctx, command, timeout=10, *, _game=None):
        """Runs a console command in the test game and returns what it printed. A line the console could not run fails
        the scenario with the console's own error."""
        _game = ctx.game(_game)
        served = (_game.control / "rpc.json").exists()
        output = (ctx.console_served if served else ctx.console_from_file)(command, timeout, _game)
        log(f"Console: {command}" + (f"  -> {' | '.join(output)}" if output else ""))
        if errors := [line for line in output if CONSOLE_ERRORS.search(line)]:
            raise ctx.failure(f"console could not run `{command}`: {' | '.join(errors)}")
        return output

    def console_served(ctx, command, timeout, game):
        request = {"cmd": "console", "line": command}
        if on_reference := CONSOLE_ON_REFERENCE.match(command):
            request.update(line=on_reference.group(2), target=int(on_reference.group(1), 16))
        reply = game.rpc(request, timeout=timeout) or {}
        if not reply.get("ok"):
            raise ctx.failure(f"console could not run `{command}`: {reply.get('error', 'no answer')}")
        return reply["output"]

    def console_from_file(ctx, command, timeout, game):
        """The vanilla stand-in's answer (VanillaHarness.cpp). It serves no commands."""
        request_id = uuid.uuid4().hex[:12]
        atomic_write(game.control / "console.txt", f"{request_id} {command}\n")
        game.controls.file("console.txt")
        ctx.wait_for(f"the console to run {command}",
                     lambda: (game.read_status() or {}).get("console_id") == request_id, timeout, _game=game)
        return [line for line in (game.control / "console_out.txt").read_text(errors="replace").splitlines()[1:] if line.strip()]

    def face_actor(ctx, actor_id, *, _game=None):
        """Turns the player toward an actor so it is on screen (for screenshots / `watch`)."""
        _game = ctx.game(_game)
        status = _game.read_status() or {}
        player = (status.get("player") or {}).get("position")
        actor = (status.get("actors", {}).get(str(actor_id), {}).get("actual")
                 or ((status.get("world") or {}).get(str(actor_id)) or {}).get("placement", {}).get("position"))
        if not player:
            return
        if not actor:
            # Aiming at nothing casts wherever the player happens to face: say so instead.
            raise ctx.failure(f"cannot face {actor_id:X}: not in this game's status (gone, or respawned under a new id?)")
        # Skyrim heading: degrees clockwise from north (+Y).
        heading = math.degrees(math.atan2(actor[0] - player[0], actor[1] - player[1])) % 360
        ctx.run_console(f"player.setangle z {heading:.0f}", _game=_game)
        # Level, not looking down after walking: aimed spells fly where the player looks.
        ctx.run_console("player.setangle x 0", _game=_game)

    def check_same_world(ctx):
        """The guest is in this pair's host's world. Every world has a random id, so another pair's shows here."""
        worlds = {game.name or "host": ((game.read_status() or {}).get("session") or {}).get("world") for game in ctx.games}
        if not worlds["host"] or worlds["host"] != worlds["client"]:
            raise ctx.failure(f"the guest is not in its own host's world: {worlds}")

    def start_session(ctx, command, timeout=195, *, _game=None, until="ready"):
        """Both session spellings transfer a world. Allow the harness its full 190s deadline."""
        _game = ctx.game(_game)
        request = uuid.uuid4().hex
        joining = command.startswith(("join ", "create "))
        atomic_write(_game.control / "session.txt", f"{request} {command}".strip() + "\n")
        _game.controls.file("session.txt")

        def ready():
            status = _game.read_status()
            if not status:
                if not ctx.prefix_processes(_game=_game):
                    raise ctx.failure(f"[{_game.name or 'host'}] Skyrim exited during session setup")
                return None
            session = status.get("session", {})
            if session.get("request") != f"{request} {command}".strip():
                return None
            if session.get("state") == "failed":
                raise ctx.failure(f"Session failed: {session.get('error')}")
            if until == "ready" and not playing_as(status, guest=joining):
                return None
            return session if session.get("state") == until else None
        action = "joining" if joining else "hosting"
        return ctx.wait_for(f"{_game.name or 'host'}: {action}", ready, timeout, _game=_game)

    def other_players(ctx, *, _game=None):
        """Return the positions of other players rendered in this game, keyed by form ID."""
        _game = ctx.game(_game)
        status = _game.read_status() or {}
        return {int(actor): sample["actual"] for actor, sample in status.get("actors", {}).items()
                if sample.get("other_player") is True and sample.get("has_3d") is True
                and isinstance(sample.get("actual"), list) and len(sample["actual"]) == 3}

    def both_see_each_other(ctx):
        """{"host"/"client": remote players} once each game shows the other's player, else None."""
        seen = {}
        for name in ("", "client"):
            _game = ctx.game(name)
            players = ctx.other_players(_game=_game)
            if not players:
                return None
            seen[name or "host"] = players
        return seen

    def report_game_memory(ctx):
        """Prints each of this pair's games' memory (resident + swapped) and warns when a restart is due."""
        sizes = sorted(footprint(game) >> 20 for game in game_readings(ctx).values() if "pid" in game)
        if not sizes:
            return
        print("Game memory: " + ", ".join(f"{mb}MB" for mb in sizes))
        if sizes[-1] > GAME_MEMORY_LIMIT_MB:
            print(f"WARNING: a game is over {GAME_MEMORY_LIMIT_MB}MB from hot reloads; restart them "
                  f"(`stop`, then `duo --keep-running`)")

    def reload_games(ctx, seconds=60):
        """Hot reloads the client in both games (the deployed build, rebuilt or not) and reconnects them."""
        if not LOADER.exists():
            raise ctx.failure(f"Build the loader first: scripts/xmake-msvc.sh build SkyrimCoopLoader ({LOADER})")
        ctx.deploy_dll()
        hashes = deployed_hashes(ctx.host.install)
        started = time.monotonic()
        names = ("", "client")
        for name in names:
            # The new client would act on the old session request (and join a stale port).
            _game = ctx.game(name)
            (_game.control / "session.txt").unlink(missing_ok=True)
        before, generations = {}, {}
        for name in names:
            _game = ctx.game(name)
            response = _game.rpc({"cmd": "reload"})
            if not response or not response.get("ok"):
                raise ctx.failure(f"{name or 'host'}: the reload request failed ({response}); was the game "
                                  f"launched with the loader? Relaunch with `duo --keep-running`.")
            before[name] = response["reload"]["generation"]
        for name in names:
            _game = ctx.game(name)

            def reloaded():
                reload = (_game.read_status() or {}).get("reload") or {}
                if reload.get("generation", -1) > before[name]:
                    if reload.get("error"):
                        raise ctx.failure(f"{name or 'host'}: reloaded but {reload['error']}")
                    return reload
                if reload.get("error"):
                    raise ctx.failure(f"{name or 'host'}: reload refused: {reload['error']}")
                return None
            reload = ctx.wait_for(f"{name or 'host'}: reloading", reloaded, 30, _game=_game)
            generations[name] = reload["generation"]
        ctx.record_reload(hashes, generations)
        log(f"Both games run the new build ({time.monotonic() - started:.1f}s)")

        _game = ctx.game('')
        port = ctx.start_session("", _game=_game)["port"]
        _game = ctx.game('client')
        ctx.start_session(f"join {port}", _game=_game)
        seen = ctx.wait_for("Each game shows the other player", ctx.both_see_each_other, seconds, _game=_game)
        ctx.check_same_world()
        for name in names:
            _game = ctx.game(name)
            ctx.apply_session_inis(name)
            ctx.face_actor(next(iter(seen[name or "host"])), _game=_game)
