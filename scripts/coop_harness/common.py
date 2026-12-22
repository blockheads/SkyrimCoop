"""Paths, form ids, tolerances and other immutable harness configuration."""
import hashlib
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import time
from skyrim_runtime import runtime_version, library_name, skse_dll, pe_version
import local_paths
from local_paths import setting
from . import pairs

CLI_HELP = """Co-op game tests and diagnostics.

Use scenario --dry-run to discover flows without games.
Use duo --keep-running, then scenario <names>, to run targeted Skyrim flows.
See docs/design/testing.md for fixtures, ownership, selection and reporting.
"""

ROOT = Path(__file__).resolve().parents[2]
# Which of the machine's two duos this process drives; everything that pair's games write is under TEST_HOME.
PAIR = 1 if sys.platform == "win32" else pairs.checkout_pair(ROOT)
TEST_HOME = pairs.pair_home(ROOT, PAIR)

# Player roles in scenarios map to the instance names used by traces and game commands.
INSTANCE = {"host": "", "guest": "client"}

_SHA256_RE = re.compile(r"^[0-9a-fA-F]{64}$")
_CGROUP_SIZE_RE = re.compile(r"^(\d+(?:\.\d+)?)\s*([KMG]?)$", re.IGNORECASE)


def parse_cgroup_size(value):
    """Parses 'max', non-negative byte ints, or finite positive K/M/G sizes for cgroup memory.high."""
    if isinstance(value, bool):
        raise ValueError(f"invalid cgroup size: {value!r}")
    if isinstance(value, int):
        if value < 0:
            raise ValueError(f"invalid cgroup size: {value!r}")
        return value
    if not isinstance(value, str):
        raise ValueError(f"invalid cgroup size: {value!r}")
    text = value.strip()
    if not text:
        raise ValueError("empty cgroup size")
    if text.lower() == "max":
        return "max"
    match = _CGROUP_SIZE_RE.fullmatch(text)
    if not match:
        raise ValueError(f"invalid cgroup size: {value!r}")
    number = float(match.group(1))
    if not math.isfinite(number) or number <= 0:
        raise ValueError(f"invalid cgroup size: {value!r}")
    mult = {"K": 1 << 10, "M": 1 << 20, "G": 1 << 30}.get(match.group(2).upper(), 1)
    size = int(number * mult)
    if size <= 0:
        raise ValueError(f"invalid cgroup size: {value!r}")
    return size


def _pack_slug(name, pack_dir):
    base = re.sub(r"[^A-Za-z0-9._-]+", "-", name).strip("-") or "pack"
    digest = hashlib.sha256(str(Path(pack_dir).resolve()).encode("utf-8")).hexdigest()[:8]
    return f"{base}-{digest}"


def _pack_hardlink_root(pack_game):
    """Returns a writable directory on pack_game's filesystem for hardlinked non-managed packs."""
    path = Path(pack_game).resolve()
    root = path
    try:
        dev = os.stat(root).st_dev
    except OSError:
        dev = None
    for _ in range(4):
        parent = root.parent
        if parent == root or parent == Path("/"):
            break
        if dev is not None:
            try:
                if os.stat(parent).st_dev != dev:
                    break
            except OSError:
                break
        root = parent
    if root == path:
        return TEST_HOME / "game-pack"
    return root / "skyrim-coop-duo/game-pack"


def _validate_ini_map(meta, key, meta_file):
    raw_map = meta.get(key)
    if raw_map is None:
        return {}
    if not isinstance(raw_map, dict):
        raise ValueError(f"COOP_PACK: {meta_file} field {key!r} must be an object")
    out = {}
    for section, entries in raw_map.items():
        if not isinstance(section, str) or not section.strip():
            raise ValueError(f"COOP_PACK: {meta_file} field {key!r} has invalid section {section!r}")
        if not isinstance(entries, dict):
            raise ValueError(f"COOP_PACK: {meta_file} {key}.{section} must be an object")
        sec_out = {}
        for opt, val in entries.items():
            if not isinstance(opt, str) or not opt.strip() or not isinstance(val, str):
                raise ValueError(f"COOP_PACK: {meta_file} {key}.{section} entries must map non-empty strings to strings")
            sec_out[opt] = val
        out[section] = sec_out
    return out


def _validate_string_list(meta, key, meta_file):
    raw_list = meta.get(key)
    if raw_list is None:
        return []
    if not isinstance(raw_list, list) or not all(isinstance(item, str) and item.strip() for item in raw_list):
        raise ValueError(f"COOP_PACK: {meta_file} field {key!r} must be a list of non-empty strings")
    return list(raw_list)


def _load_pack_dir(pack_dir, *, name=None, documents=None, local=None, pin_env=None):
    """Loads and validates optional pack.json metadata from a prepared pack directory."""
    pack_dir = Path(pack_dir).resolve()
    meta_file = pack_dir / "pack.json"
    meta = {}
    if meta_file.is_file():
        try:
            meta = json.loads(meta_file.read_text())
        except (OSError, ValueError) as error:
            raise ValueError(f"COOP_PACK: failed to read {meta_file} ({error})") from None
        if not isinstance(meta, dict):
            raise ValueError(f"COOP_PACK: {meta_file} must be a JSON object")

    raw_name = meta.get("name")
    if raw_name is not None and (not isinstance(raw_name, str) or not raw_name.strip()):
        raise ValueError(f"COOP_PACK: {meta_file} field 'name' must be a non-empty string")
    pack_name = (raw_name.strip() if raw_name else None) or name or pack_dir.name

    managed = meta.get("managed", False)
    if managed is None:
        managed = False
    elif not isinstance(managed, bool):
        raise ValueError(f"COOP_PACK: {meta_file} field 'managed' must be a boolean")

    def resolve_meta_path(key, default):
        val = meta.get(key)
        if val is not None:
            if not isinstance(val, str) or not val.strip():
                raise ValueError(f"COOP_PACK: {meta_file} field {key!r} must be a non-empty string")
            p = Path(val)
            return (p if p.is_absolute() else pack_dir / p).resolve()
        return Path(default).resolve() if default is not None else None

    docs = resolve_meta_path("documents", documents)
    loc = resolve_meta_path("local", local)
    source = resolve_meta_path("source", pack_dir)

    plugins_sha = meta.get("plugins_sha256")
    if plugins_sha is not None:
        if not isinstance(plugins_sha, str) or not _SHA256_RE.fullmatch(plugins_sha):
            raise ValueError(f"COOP_PACK: {meta_file} field 'plugins_sha256' must be 64 hex characters")
        plugins_sha = plugins_sha.lower()

    skyrim_ini = _validate_ini_map(meta, "skyrim_ini", meta_file)
    skyrim_custom_ini = _validate_ini_map(meta, "skyrim_custom_ini", meta_file)
    overrides = _validate_string_list(meta, "winedlloverrides", meta_file)
    startup_notices = _validate_string_list(meta, "startup_notices", meta_file)

    raw_mem = meta.get("memory_high")
    mem_high = {}
    if raw_mem is not None:
        if not isinstance(raw_mem, dict):
            raise ValueError(f"COOP_PACK: {meta_file} field 'memory_high' must be an object")
        if unknown := set(raw_mem) - {"boot", "world"}:
            raise ValueError(f"COOP_PACK: {meta_file} memory_high has unknown keys: {', '.join(sorted(unknown))}")
        for phase, limit in raw_mem.items():
            try:
                parse_cgroup_size(limit)
            except ValueError as error:
                raise ValueError(f"COOP_PACK: {meta_file} memory_high.{phase}: {error}") from None
            mem_high[phase] = str(limit).strip()

    return {
        "name": pack_name,
        "slug": _pack_slug(pack_name, pack_dir),
        "game": pack_dir,
        "source": source,
        "documents": docs,
        "local": loc,
        "managed": managed,
        "plugins_sha256": plugins_sha,
        "skyrim_ini": skyrim_ini,
        "skyrim_custom_ini": skyrim_custom_ini,
        "winedlloverrides": overrides,
        "startup_notices": startup_notices,
        "memory_high": mem_high,
        "pin_env": dict(pin_env) if pin_env is not None else {"COOP_PACK": str(pack_dir)},
    }


def resolve_pack(raw):
    """Resolves COOP_PACK=1|<name>|<path> into a validated pack dict (None if unset/'0'); raises ValueError on error."""
    raw = (raw or "").strip()
    if raw in ("", "0"):
        return None
    if raw == "1":
        configured = setting("COOP_PACK_DIR", "")
        if configured and (Path(configured) / "pack.json").is_file():
            return _load_pack_dir(Path(configured))
        try:
            status = json.loads(subprocess.run(["sms", "status", "--json"], capture_output=True, text=True, timeout=60,
                                               check=True).stdout)
        except (OSError, subprocess.SubprocessError, ValueError) as error:
            raise ValueError(f"COOP_PACK: `sms status --json` failed ({error})") from None
        if not status.get("enabled"):
            raise ValueError("COOP_PACK: no pack is enabled in the game (sms enable, or set COOP_PACK_DIR)")
        settings = status["settings"]
        return _load_pack_dir(Path(settings["game"]), name=status["enabled"],
                              documents=Path(settings["documents"]), local=Path(settings["local"]),
                              pin_env={"COOP_PACK": "1", "COOP_PACK_DIR": ""})
    candidate = Path(raw)
    if candidate.is_dir():
        if not (candidate / "pack.json").is_file() and not (candidate / "SkyrimSE.exe").is_file():
            raise ValueError(f"COOP_PACK: directory {candidate} has neither pack.json nor SkyrimSE.exe")
        return _load_pack_dir(candidate)
    if base := setting("COOP_PACK_DIR", ""):
        sibling = Path(base).parent / raw
        if (sibling / "pack.json").is_file():
            return _load_pack_dir(sibling)
    if packs_root := setting("COOP_PACKS_DIR", ""):
        named = Path(packs_root) / raw
        if (named / "pack.json").is_file():
            return _load_pack_dir(named)
    raise ValueError(f"COOP_PACK: pack {raw!r} not found (pass a directory or set COOP_PACK_DIR)")


def _enabled_pack():
    """COOP_PACK=1|<name>|<path>: the duo on a prepared pack directory (pack.json) or the pack enabled in
    SkyrimModSync (`sms status --json`). None when unset or '0'."""
    try:
        return resolve_pack(os.environ.get("COOP_PACK", ""))
    except ValueError as error:
        raise SystemExit(str(error)) from None


PACK = _enabled_pack()
# A pack duo runs the pack's runtime unless COOP_SKYRIM_VERSION says otherwise.
SKYRIM_VERSION = runtime_version(pe_version(PACK["game"] / "SkyrimSE.exe") if PACK and not os.environ.get("COOP_SKYRIM_VERSION") else None)
VERSIONLIB_NAME = library_name(SKYRIM_VERSION)
SKSE_DLL_NAME = skse_dll(SKYRIM_VERSION)
# Windows runs the games natively (windows.py): no Proton, display, second OS user or network namespace.
WINDOWS = sys.platform == "win32"
# This machine's Steam paths: environment, ~/.config/skyrimcoop/paths.env, else Steam's default (local_paths.py).
STEAM_LIBRARY = local_paths.STEAM_LIBRARY
STEAM_GAME = PACK["source"] if PACK else local_paths.STEAM_GAME
# SKSE's loader and DLL, and the Address Library, when the game folder has neither.
RUNTIME_VENDOR = ROOT / "build/runtime-vendor" / SKYRIM_VERSION.removesuffix(".0")
# A pack brings its own SKSE (its plugins may need a newer one than ours).
SKSE_DIR = Path(setting("SKYRIM_SKSE_DIR", RUNTIME_VENDOR if not PACK and (RUNTIME_VENDOR / SKSE_DLL_NAME).exists()
                        else (PACK["game"] if PACK and PACK.get("managed") else STEAM_GAME)))
ADDRESS_LIBRARY = Path(setting("SKYRIM_ADDRESS_LIBRARY_DIR", SKSE_DIR / "Data/SKSE/Plugins"))
PROTON = Path(setting("SKYRIM_PROTON_DIR", STEAM_LIBRARY / "Proton 10.0"))
# The games' Wine logging: errors (a start-up death says why), no fixme: lines, and the process channel, which names
# who ends a process and with what code (NtTerminateProcess), except in SkyrimSE.exe: its Steam API reads two
# variables about 20 times a second there. ~600 lines a game, all at start-up (docs/re/crashes/2026-12-17-renderer-no-window.md).
WINE_ERRORS = "err+all,fixme-all,+process,SkyrimSE.exe:-process"
RUNTIME = Path(setting("SKYRIM_RUNTIME_DIR", STEAM_LIBRARY / "SteamLinuxRuntime_sniper"))
STEAM = Path(os.environ.get("STEAM_COMPAT_CLIENT_INSTALL_PATH", Path.home() / ".steam/steam"))
CLIENT_USER = setting("COOP_CLIENT_USER", "")
# The OS user both duo games run as, with its own Steam, so the duo never uses the player's Steam; empty (the
# default): this user's. With COOP_CLIENT_USER (invite tests) the host stays on this user's Steam.
DUO_USER = setting("COOP_DUO_USER", "")
# A pack is played in its own folder, and an invite's line crosses the one link between the namespaces: pair 1 only.
if PAIR != 1 and (PACK or CLIENT_USER):
    raise SystemExit(f"duo pair {PAIR} runs neither a pack (COOP_PACK) nor two accounts (COOP_CLIENT_USER): use pair 1")
# The duo's game folder: STEAM_GAME's files linked, its own SKSE plugins (runtime.ensure_duo_game).
# A managed pack dir (pack.json) is used directly; otherwise hardlinked on the pack's filesystem.
GAME = Path(os.environ.get("SKYRIM_GAME_DIR",
                           PACK["game"] if (PACK and PACK.get("managed"))
                           else (_pack_hardlink_root(PACK["game"]) if PACK else TEST_HOME / "game")))
# Each game's Proton prefix: TEST_HOME/<PREFIX_STEM>-<name>; prepared packs get their own prefix per pack slug.
PREFIX_STEM = f"pack-prefix-{PACK['slug']}" if (PACK and PACK.get("managed")) else ("pack-prefix" if PACK else "prefix")
# How long a game may take to load our plugin, then to reach the world: a pack loads ~200 SKSE plugins.
BOOT_TIMEOUT, WORLD_TIMEOUT = (900, 600) if PACK else (240, 180)
# Seconds until the host drops a guest whose game was killed (no goodbye): a silent link is known lost 30 to 60 s
# after its last answer (Net::kSilenceMs, Code/network/Silence.h), and the roster updates a moment later.
KILLED_GAME_DROP = 70
BUILD_HOME = ROOT / ("build/skyrim-1.6.1170" if SKYRIM_VERSION == "1.6.1170.0" else "build")
DLL = Path(os.environ.get("COOP_DLL", BUILD_HOME / "windows/x64/dev/SkyrimCoop.dll"))
LOADER = DLL.with_name("SkyrimCoopLoader.dll")
VANILLA_HARNESS = DLL.with_name("SkyrimCoopVanillaHarness.dll")
# The stand-in game (coop_peer), from the native tests' build: scripts/xmake-linux.sh, or on Windows the clang-cl one.
PEER = ROOT / ("build/windows/x64/debug/coop_peer.exe" if WINDOWS else "build/linux/x86_64/debug/coop_peer")
if not WINDOWS and (ROOT / "build/sanitize/linux/x86_64/debug/coop_peer").is_file():
    PEER = ROOT / "build/sanitize/linux/x86_64/debug/coop_peer"
PEER_BUILD = ("COOP_MSVC_TESTS=1 scripts/xmake-msvc.sh" if WINDOWS else "COOP_SANITIZE=1 scripts/xmake-linux.sh") + " build -j8 coop_peer"
# Windows: the window each duo game gets (SkyrimPrefs.ini, written before each launch), side by side.
WINDOW_SIZE = (960, 540)
PLUGINS = GAME / "Data/SKSE/Plugins"
START = time.monotonic()
CLIENT_NETNS, HOST_SIDE_ADDRESS, CLIENT_ADDRESS = "coop2", "10.77.0.1", "10.77.0.2"
UI_SOURCE = ROOT / "Code/plugin/Ui/assets"
CRASH_LOGGER_VERSION = "1.25.0"
CRASH_LOGGER_SHA256 = "ce8592d60a2394bc05874d4cc759d3513686c3e26f841fe831a98c9d66fa979c"
CRASH_LOGGER_FILES = ("CrashLogger.dll", "CrashLogger.pdb", "msdia140.dll")
# Microsoft's XAudio2_7 in each test prefix instead of Wine's builtin, whose callback list races Skyrim's audio start-up
# (docs/re/crashes/2026-12-17-xaudio2-callback-race.md). COOP_BUILTIN_XAUDIO=1 keeps the builtin, as players run it.
DIRECTX_REDIST_URL = ("https://download.microsoft.com/download/8/4/A/84A35BF1-DAFE-4AE8-82AF-AD2AE20B6B14/"
                      "directx_Jun2010_redist.exe")
# Microsoft's file as it serves it since re-signing it on 2021-02-18 (SHA-256 Authenticode, Code Signing PCA 2011).
# winetricks 20250102 (helper_directx_Jun2010) pins 8746ee1a84a083a90e37899d71d50d5c7c015e69688a466aa80447f011780c0d:
# a mirror's copy signed before that, so it cannot match; the DLL inside carries its own 2010 signature.
DIRECTX_REDIST_SHA256 = "053f76dcbb28802e23341b6a787e3b0791c0fa5c8d4d011b1044172dbf89c73b"
# xaudio2_7.dll 9.29 (DXSDK_JUN10.100602-0421), x64, from the redist's Jun2010_XAudio_x64.cab.
XAUDIO_CACHE = ROOT / "build/third_party/directx-jun2010"  # the shared cache, never committed
XAUDIO_SHA256 = "f8636ccc37bbfc84107992b60e4226eb7237417112267ed64b08f72983ac4314"
CRASH_LOGGER_INI = """[Debug]
Auto Open Crash Log = false
Auto Upload Crash Log = false
Crash Log Write Minidump = false
Max Crash Logs = 50
"""
DUMMY_XORG_CONFIG = "xorg-coop-dummy.conf"
BUNDLED_START = "SkyrimCoopStart.esp"
# Mods the player package bundles (scripts/package_check.py), in the Steam install's Data; a duo loads them only when
# booted with --plugins (in this order: a master first).
MOD_PLUGINS = ("unofficial skyrim special edition patch.esp", "alternate start - live another life.esp")


def duo_plugins(args):
    """The --plugins a duo boots with (a comma list, or the boot.json list), in MOD_PLUGINS order; None for a launch
    that names none (a game restarted alone keeps its load order's mods)."""
    wanted = getattr(args, "plugins", None)
    if wanted is None or PACK:  # a pack duo keeps the pack's load order
        return None
    if isinstance(wanted, str):
        wanted = [name.strip() for name in wanted.split(",") if name.strip()]
    wanted = {name.lower() for name in wanted}
    if unknown := wanted - set(MOD_PLUGINS):
        raise SystemExit(f"--plugins: not a bundled mod: {', '.join(sorted(unknown))} (MOD_PLUGINS: {', '.join(MOD_PLUGINS)})")
    if MOD_PLUGINS[1] in wanted:  # Alternate Start's TES4 header lists USSEP as a master
        wanted.add(MOD_PLUGINS[0])
    return [name for name in MOD_PLUGINS if name in wanted]
CONSOLE_ERRORS = re.compile(r"not found|Syntax error|Missing parameter|Compiled script not saved|not run|cannot be moved", re.IGNORECASE)
CONSOLE_ON_REFERENCE = re.compile(r"^([0-9A-Fa-f]{1,8})\.(\S.*)$")
GAME_MEMORY_LIMIT_MB = 10000 if PACK else 6000
IRON_SWORD = 0x00012EB7
HUNTING_BOW, IRON_ARROW = 0x00013985, 0x0001397D
FIRE_DAMAGE_ENCHANTMENT = 0x49BB7
FLAMES = 0x00012FCD
HEALING = 0x00012FCC
FIREBOLT = 0x00012FD0
FIREBALL = 0x0001C789
RIGHT_HAND = 1
LYDIA = "000A2C8E"
WOLF = "00023ABE"
MELEE_GAP = 90
SPELL_GAP = 250
WEAPON_SHEATHED, WEAPON_DRAWN = 0, 3
CASTER_CHARGED = 3
ON_GROUND = 0
CONCENTRATION_SPELLS = {FLAMES}
STAGE_DEPTH = 450
TRACES = TEST_HOME / "traces"
TRACE_NOISE = re.compile(r"^(Foot|Sound|tail|HeadTracking|PitchOverride|IdleOffset|EnableBumper|DisableBumper|CastOK)")
LOG_LINE = re.compile(r"^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d{3})\] \[(\w+)\] (.*)$")
REFUSED_REPLAY = re.compile(r"Copy ([0-9A-F]+) refused replayed action ([0-9A-F]+) '([^']*)'")
# A copy's menu may trail its host's this long (the line's arrival, the list sent after it).
DIALOGUE_GRACE = 1.0
# Not the line said: a guest's copy voices it through the relay, its own manager says none (always 0 there). Not the
# cursor: a mouse hover moves only its own menu (since 2026-11-17, GameTests dialogue_races.cpp), so it is not shared.
DIALOGUE_FIELDS = ("shown", "options")


def log_time(stamp):
    """A plugin log line's time (LOG_LINE's first group) as wall-clock seconds."""
    return time.mktime(time.strptime(stamp[:19], "%Y-%m-%d %H:%M:%S")) + int(stamp[20:]) / 1000
TEST_PLUGIN = "SkyrimCoopTest.esp"
LUTE_QUEST, CR03_QUEST = 0xD93FA, 0x25230
SYNCED_QUEST_FLAGS = 0xC3
BANNERED_MARE = "WhiterunBanneredMare"
STORY_NODE_PASSED, STORY_QUEST_STARTED = 3, 8
SALT_PILE, RAW_BEEF, COOKED_BEEF = 0x34CDF, 0x65C99, 0x721E8
CRAFTING_LISTS = "_root.Menu.InventoryLists"
CRAFTING_LIST = "_root.Menu.ItemList"
CREATE_YES = 0
CRITTER_SPAWNER = 0x6B45C
VALDR, VALDR_QUEST = 0x411BA, 0x376EE
STAGE_ON_DEATH = "defaultSetStageOnDeath"
QUICKSAVE_KEY = 0x3F
SAVE_REFUSAL = "Only the host saves: your game can't save while you're in a co-op session."
QUICKLOAD_KEY = 0x43
LOAD_REFUSAL = "Only the host loads saves: your game can't load while you're in a co-op session."
JOURNAL_ROOT = "_root.QuestJournalFader.Menu_mc"
JOURNAL_QUESTS = JOURNAL_ROOT + ".QuestsFader.Page_mc."
JOURNAL_SYSTEM = JOURNAL_ROOT + ".SystemFader.Page_mc."
GOLD_ITEM, ARMSMAN, FIREBOLT_SPELL = "0:F", "0:BABE4", "0:12FD0"
MAIN_LIST = "_root.MenuHolder.Menu_mc.MainList"
MAIN_MENU_STATE = "_root.MenuHolder.Menu_mc.strCurrentState"
RACE_MENU, RACE_BASE = "RaceSex Menu", "_root.RaceSexMenuBaseInstance"
RACE_PANELS = f"{RACE_BASE}.RaceSexPanelsInstance"
BODY_CATEGORY, HEAD_CATEGORY, FACE_CATEGORY, EYES_CATEGORY, HAIR_CATEGORY = 1, 2, 3, 4, 7
WAR_PAINT_TINT = 7
NPC_FACE = 0x800
RACE_MENU_DONE_KEY = 0x13
KHAJIIT_RACE = 0x13745
NEW_CHARACTER_NAME = "Rinara"
BODY_TAB, BACK_TAB = (782, 36), (257, 36)  # the race menu's next- and previous-category arrows
FINISH_NAMING_OK = (587, 389)
NAME_ACCEPT = (580, 316)
NPC_SKILLS = 0x200
NPC_FACTIONS = 0x40  # TESActorBase change flag kFactions
NPC_RACE = 0x2000000
NORD_VAMPIRE_RACE = 0x88794
EMBERSHARD_MINE, EMBERSHARD_REFS = 0xB6BE6, range(0x10A7C2, 0x10A7CD)
CR03_PELT_ALIAS, CR03_SPAWN_ALIAS = 4, 5
DO_NOTHING_PACKAGE = 27
TAB_KEY = 0x0F
ACTIVATE_KEY = 0x12
UP_KEY, DOWN_KEY = 0x11, 0x1F
HULDA = "00013BA3"
BRENUIN = "00013BA7"
GOLD = 0xF
GIVE_COIN_TOPIC = 0x6001F
GIVE_COIN_INFO = 0x60022
RENT_ROOM_TOPIC = 0x9CC92
PLAYER_BASE = 0x7
RENT_ROOM_NO_GOLD_INFO = 0x9CC95
CHARACTER_LAYER = 30
CAMERA_STATES = ["first person", "auto vanity", "VATS", "free", "iron sights", "furniture", "transition", "tween",
                 "animated", "third person", "mount", "bleedout", "dragon"]
FOLLOWER_QUEST = 0x750BA
LUCAN = 0x13487
GOLDEN_CLAW = 0x39647
CLAW_TOPIC = 0x5D46F
NO_CLAW_LINE = 0x8AFA2
GOLDEN_CLAW_QUEST = 0x39645
STEED_ABILITY, CARRY_WEIGHT = 0xE5F5E, 32
CLAW_FOUND_LINES = {0x5D471, 0x8AFA3, 0x8AFA4, 0x8AFA5, 0x8AFA6}
LUCAN_TROUBLE_TOPIC = 0x39621
BEGGARS_QUEST = "FavorJobsBeggars"
GIFT_OF_CHARITY = 0xEEF58
SPEECH_SKILL = 17
UNGRIEN = "0001337E"
UNGRIEN_TOPIC = 0x369D2
UNGRIEN_PERSUADE_TOPIC = 0x369D1
PERSUADE_ACHIEVEMENT_STATS = ("Bribes", "Intimidations")
HULDA_COLLEGE_TOPIC = 0x1F80E
HULDA_COLLEGE_LINES = (0x8EC38, 0x8EC39)
ONMUND = "0001C194"
ONMUND_FEW_NORDS = 0x8B58D
ONMUND_NOT_A_NORD = 0x66963
ONMUND_GREETINGS = (0x66973, 0x66974)
NORD_RACE = 0x13746
AMREN = "00013BAA"
TRAINING_TOPIC = 0xE3A35
ONE_HANDED_SKILL = 6
TRAINING_MENU = "Training Menu"
CLEAR_WEATHER, OTHER_WEATHER = 0x81A, 0x10E1F1
OUTDOOR_CELL, HOME_CELL = "Riverwood", "QASmoke"
INN = "RiverwoodSleepingGiantInn"
DIVE_SECONDS = 6
SURFACE_PACKAGE = 29
INN_DOOR_INSIDE, INN_DOOR_OUTSIDE = 0x13419, 0x13424
HORSE = "00109E3D"
HORSE_RACE = 0x131FD  # HorseRace (Skyrim.esm)
PLAYER_FACTION = 0xDB1  # PlayerFaction: the party owns what it buys
PLAYER_HORSE_FACTION = 0x68D78  # a bought horse is a member, rank 1
ACTIVATE_KEY = 0x12
COOKING_SPIT = 0x101973
IN_FURNITURE = 3
UNRELENTING_FORCE = 0x13E07
STORM_CALL = 0x7097D
UNRELENTING_FORCE_THREE = 0x13F3A
UNRELENTING_FORCE_WORDS = (0x13E22, 0x13E23, 0x13E24)
TURN_UN_DISINTEGRATE = 0x8C1A9  # the ash pile scripts' shader (TurnUnDisintegrate01FXS)
TRUNK_BONES = (1, 2, 3, 0)  # a humanoid ragdoll's spine, then its pelvis: by the pelvis a corpse pulled sideways pivots (physics.md)
KILL_MOVE_BLOW_WINDOW = 5.0  # past every crossed clip's blow (HitFrame) and KillActor
KILL_MOVE_SETTLE_S = 0.4  # s of the slide to the mark (0.3 measured), left out unless the blow comes inside it
KILL_MOVE_ALIGN_S = 2.0  # s of each game's clip compared (the pair's start to its blow, most kill moves)
CHARITY_SHADER = 0x4E220
DOOR_OPEN, DOOR_OPENING, DOOR_CLOSED, DOOR_CLOSING = 1, 2, 3, 4
KOLBJORN_CELL, KOLBJORN_PLATE, PLATE_SCRIPT = "DLC2KolbjornBarrow01", 0x0401DC12, "DLC2dunKolbjornPressureTileScript"
REBELS_CAIRN_CELL, SWORD_BOX, SWORD_IN_STONE, SECRET_DOOR, RED_EAGLE_SWORD = "RebelsCairn01", 0xA05C0, 0xA05AC, 0xC149D, 0x9FD50
HALLDIR_STAFF = 0xAB704
SOLJUND_CELL, SOLJUND_TRIGGER, SOLJUND_SCRIPT = "SoljundsSinkhole01", 0x6AEBE, "dunSoljundsBossSCRIPT"
SOLJUND_FIRE, SOLJUND_FIRE_DAMAGE = 0x12FD0, 0x12F03
CLAW_DOOR_CELL, CLAW_KEYHOLE = "E3demoBleakFallsBarrow", 0x847D6
CLAW_RINGS = {0x847D3: "position01", 0x847D4: "position03", 0x847D5: "position02"}
VOLUNRUUD_CELL, VOLUNRUUD_DOOR, VOLUNRUUD_SCRIPT = "Volunruud01", 0xCDDA4, "dunVolunruudDoorSCRIPT"
VOLUNRUUD_QUEST, VOLUNRUUD_QUEST_ID = "dunVolunruudQST", 0x8ADFA
VOLUNRUUD_AXE, VOLUNRUUD_AXE_SHOWN = 0x8ADFB, 0x8FFDB
MESSAGE_BOX_OK = (636, 389)
QA_SHOUT_BUTTON, QA_SHOUT_SCRIPT = 0x0402A891, "DLC2QALearnShouts"
WORD_FUS, WORD_RO = 0x13E22, 0x13E23
DRAGON_SOULS = 133
ENC_DRAGON = 0x1CA03
PLAYER_WEREWOLF_FACTION = 0x91822
SANGUINARE_VAMPIRIS = 0x020037E9
PLAYER_VAMPIRE_QUEST = 0xEAFD5
AB_VAMPIRE_01 = 0x2E1C3
PLAYER_IS_VAMPIRE = 0xED06D
VC01 = 0x5C625
ALL_CONTROLS = 0xFFFFFFFF
FADE_TO_BLACK_IMOD = 0xF756D
TAKE_CONTROLS = [True, True, False, False, False, True, True, False, 0]
GIVE_CONTROLS = [True] * 8 + [0]
MONK_SCENE_QUEST = 0x76F39
MONK_INTRO_IMOD, MONK_LOOP_IMOD, MONK_OUTRO_IMOD = 0xEF960, 0xEF95F, 0xEF961
MQ206 = 0x36193
STONE_MESSAGE, STONE_CANCEL = 0x16869, 1
SHRINE_CELL = "SolitudeTempleoftheDivines"
SHRINES = {"": (0xD9880, 0xFB995), "client": (0xD9882, 0xFB988)}
VILKAS, C00_QUEST, VILKAS_TRAINING, VILKAS_HATE = 0x1A695, 0x4B2D9, 0xA3EBC, 0x10F5A0
SANDBOX_256, SANDBOX_1024 = 0x956B8, 0xBFB6B
POTENTIAL_MARRIAGE = 0x19809
SMALL_CHEST, SWEETROLL, TAKE_ALL_KEY = 0xC2CE8, 0x64B3D, 0x13
ITEM_LISTS = "_root.Menu_mc.InventoryLists_mc"
# ItemCard.as keeps this clip and shows it by its alpha: 100 while it asks how many, else 0.
QUANTITY_PROMPT = "_root.Menu_mc.ItemCard_mc.QuantitySlider_mc._alpha"
LISTS_SHOWN = (1, 2)
HEIRLOOM = {"item": IRON_SWORD, "count": 1, "health": 1.4, "enchantment": FIRE_DAMAGE_ENCHANTMENT,
            "enchant_charge": 1000, "charge": 800.0, "name": "Old Friend"}
BLUE_MOUNTAIN_FLOWER, WHEAT = 0x77E1C, 0x4B0BA
DEATHBELL, NIGHTSHADE = 0x516C8, 0x2F44C
REFR_LOCK = 1 << 12
BEAST_FORM, WEREWOLF_CHANGE_EFFECT, WEREWOLF_BEAST_RACE, PLAYER_WEREWOLF_QUEST = 0x92C48, 0x92C45, 0xCDD84, 0x2BA16
# Storm Call's bolt (PROJ ShockBoltAimStorm): StormCallLightningBolt0N, cast by magicProjectileStormScript from an activator.
STORM_CALL_BOLT = 0xE4CB5
WORLD_FIELDS = ("base", "cell", "flags", "position", "rotation", "scale", "has_3d", "hidden", "position_3d",
                "lock", "open_state", "owner", "items", "changes", "pose", "collision", "graph", "effects")
WORLD_TOLERANCES = {"position": 1.0, "position_3d": 1.0, "rotation": 0.01, "scale": 0.001}
POSE_TOLERANCE, ROTATE_TOLERANCE, BODY_TOLERANCE, BODY_TURN_TOLERANCE = 1.0, 0.01, 2.0, 0.02
# A simulated body no game moved this session: where it lies within this, any turn, no node pose (each game settles it
# itself after a load). The Bannered Mare's 247 lay 1.49 units apart at most, the plant C9FE7 2.2 (physics.md).
UNMOVED_TOLERANCE = 4.0
CREATED_ID = 0xFF000000
# Scenery: each game's own, never compared (one-simulator.md, piece 10). A reference with a script of these classes
# or one extending them (world_state's "scripts"), or one on a TranslateTo path ("on_path": moved on its game's clock).
SCENERY_SCRIPTS = ("Critter", "FXfakeCritterScript")
# The landing markers Critter.psc places for itself (LandingMarkerForm in Skyrim.esm: DoNotPlaceSmallCritterLanding-
# MarkerHelper, CritterLandingMarker_Small), moved about with it.
CRITTER_MARKERS = (0xC2D47, 0x22201)
FORM_DISABLED = 0x800
FORM_DELETED = 0x20
FORM_PERSISTENT = 0x400
FORM_ALTERED = 0x2
FORM_HEADING_TARGET = 0x40000
FORM_DROPPED_UNLOADED = 0x100000  # a player's drop with no 3D yet (40454, 19550): Load3D's own, set on the dropper's game only
# kDisableFade (CommonLib): Enable or Disable without a fade (Papyrus EnableImpl, 19800), set where the script ran: only
# whether a later enable or disable fades, which the disabled bit and its effect show (form-state.md).
FORM_DISABLE_FADE = 0x8000000
REFR_BIT_8 = 0x100  # TESForm kMustUpdate; on a reference the record's per-type flag (door, static, light)
FORM_NOT_SYNCED = FORM_ALTERED | FORM_HEADING_TARGET | FORM_PERSISTENT | FORM_DROPPED_UNLOADED | FORM_DISABLE_FADE
CHANGES_FORM_FLAGS = 0x1
CHANGES_ENCOUNTER_ZONE = 0x20000000  # CHANGE_REFR_EXTRA_ENCOUNTER_ZONE
CHANGES_OWN = 0x10000000 | 0x2000000 | 0x80000000
CHANGES_MOVED, CHANGES_HAVOK_MOVED = 0x2, 0x4
CHANGES_ITEM_EXTRA = 0x400
# kLockExtra: a lock's record, kept beside the lock itself (its level and state, compared as "lock").
CHANGES_LOCK = 0x1000
# A door opening (2) or closing (4) (BGSOpenCloseForm's open states): it moves, as an awake body does.
DOOR_MOVING = (2, 4)
# Contents' records: counts (0x20) and the leveled roll (0x8000000, 16128: the host rolls, a guest is given its items).
CHANGES_CONTENTS = 0x20 | 0x8000000
# Where a loose physics object nobody carried lies: each game's own (piece-f-plan.md, F2).
LOOSE_ITEM_TYPES = {"SCRL", "ARMO", "BOOK", "INGR", "LIGH", "MISC", "APPA", "WEAP", "AMMO", "KEYM", "ALCH", "SLGM"}
LOOSE_PLACE_FIELDS = ("position", "rotation", "position_3d", "pose")  # and its bodies' places, not their count
IDLE_SAMPLES, IDLE_INTERVAL = 3, 0.3
WORLD_WINDOW = 3.0
WORLD_SETTLE = 15.0  # how long the end comparison waits for a falling body to sleep in both games
VIEWED_CHEST_BASE = 0x10D9FF  # base of QASmoke's chest 10DA00, about 90 kinds of item
WORLD_CHANGES = [
    ("disable", ("STAT", 0), [], "{r}.disable", ["{r}.enable"]),
    ("enable", ("STAT", 1), ["{r}.disable"], "{r}.enable", []),
    # Statics cannot be moved (the console's SetPos and SetAngle leave them).
    ("move", ("ACTI", 0), [], "{r}.setpos z {z_up}", ["{r}.setpos z {z}"]),
    # The console's SetAngle leaves the 3D's world transform until something updates it: a SetPos in place does.
    ("rotate", ("ACTI", 1), [], ["{r}.setangle z {turned}", "{r}.setpos z {z}"], ["{r}.setangle z {angle}", "{r}.setpos z {z}"]),
    ("scale", ("STAT", 2), [], "{r}.setscale 2", ["{r}.setscale {scale}"]),
    # At its own level: the console's Lock reads level 0 as none given, so no level could be put back.
    ("lock", ("DOOR", 0, lambda r: not r.get("lock", {}).get("locked")), [], "{r}.lock {level}", ["{r}.unlock"]),
    # Opened and shut as a player's E would: the console's SetOpenState re-sets a lock the door has (form-state.md).
    ("open", ("DOOR", 0), [], "{r}.activate player", ["{r}.activate player"]),
    # A chest the guest views: QASmoke's 10DA00, about 90 kinds of item. Its other chests hold up to 2138, a list
    # longer than the harness reads (menu_texts: 1024; C2CE4 listed 2158, 20261220-0455).
    ("add items", ("CONT", 0, lambda r: r.get("base") == VIEWED_CHEST_BASE), [], f"{{r}}.additem {GOLD:X} 7",
     [f"{{r}}.removeitem {GOLD:X} 7"]),
    # No console line clears an owner: left owned (the client follows), each run takes the next unowned container.
    ("own", ("CONT", 1, lambda r: not r.get("owner")), [], "{r}.setownership", []),
]
OBJECT_EVENTS = {"activate", "lock_changed", "open", "close", "cell_attach", "cell_detach", "loaded", "unloaded"}
DYNAMIC_MOTIONS = {1, 2, 3, 6}
BONE_ON_BODY = 15.0
BONE_APART = 10.0
SINKHOLE = "SoljundsSinkhole01"
BASE_PICKED = 0x80
COMPANIONS_HOUSEKEEPING = 0x4B2D9
WEREWOLF_TRANSFORM_VISUAL = 0xF8209
ENTER_KEY, ESCAPE_KEY, SHIFT_KEY = 0x1C, 0x01, 0x2A
# Menus that take no key of a player's, or close by themselves (the baseline closes the rest with Esc).
PASSIVE_MENUS = {"HUD Menu", "LoadWaitSpinner", "Fader Menu", "Loading Menu", "Cursor Menu"}
TYPED_KEYS = {**{c: (code, False) for c, code in zip("qwertyuiop", range(0x10, 0x1A))},
              **{c: (code, False) for c, code in zip("asdfghjkl", range(0x1E, 0x27))},
              **{c: (code, False) for c, code in zip("zxcvbnm", range(0x2C, 0x33))},
              **{c: (code, False) for c, code in zip("1234567890", range(0x02, 0x0C))},
              " ": (0x39, False), ",": (0x33, False), ".": (0x34, False), "'": (0x28, False),
              "!": (0x02, True), "?": (0x35, True), "/": (0x35, False)}
QUICK_MAP_KEY, PLACE_MARKER_KEY, TWEEN_MENU_KEY = 0x32, 0x19, 0x0F
LEAVE_IT_BUTTON, REMOVE_IT_BUTTON = (630, 393), (746, 393)
WAIT_KEY, MENU_RIGHT_KEY, MENU_ACCEPT_KEY = 0x14, 0x20, 0x12
HOME_FILE = "home.json"
BOOT_FILE = "boot.json"  # the duo's boot arguments, to boot it again when a scenario breaks the baseline
BOOT_OPTIONS = ("cell", "save", "level", "npc", "seconds", "boot_timeout", "world_timeout", "plugins")
BASELINE_SAVE = "coop-baseline"  # the host's save of the settled baseline (runner.restore_baseline)
HISTORY_FILE = "flow-history.jsonl"  # append-only per-flow verdicts and durations (admission, flake rate, LPT)
# Cairn banners (MSTT B6336, B6337: RockCairnBanner02, 01): their bones move only by the model's looping
# SpecialIdle, on each game's clock and frozen away from its player (docs/re/systems/scenery-animation.md).
LOOPING_BANNER_BASES = frozenset({0xB6336, 0xB6337})
# Riverwood's sawmill (FURN 71C47): its cut moves both logs and the saw sash, a copy's replay a lag behind the owner's
# (docs/re/systems/furniture-graphs.md); copy-worker-drives-furniture keeps them in step.
AMBIENT_LOOP_BODIES = {0x71C47: frozenset({"MillLogLeft", "MillLogRight", "SawSash"})}
TEST_ITEMS = {IRON_SWORD}
HOME_TOLERANCE = 40.0
LOADED_REACH = 3 * 4096.0  # no cell this far off on an axis is loaded around a player (five cells across)
PLAYER_VALUES = ("health", "magicka", "stamina")
POSITION_TOLERANCE = 50.0
ANGLE_TOLERANCE = 0.35
VALUE_TOLERANCE = 1.0
POSE_TOLERANCE = 20.0
FLOAT_TOLERANCE = 15.0
RAISED_PELVIS = 85.0
LOW_PELVIS = 40.0
DESYNC_WINDOW = 0.8
DESYNC_INTERVAL = 0.1
# A speaker turning to face a player: a 180 takes over 2 s, its copy that turn on the playback delay behind (about 30 deg).
TURN_SAMPLES = int(3.0 / DESYNC_INTERVAL) + 1
# Group 1 ours, 2 the kind, 3 the sites. KEPT_APART: an inversion the frame keeps apart (lock-order.md), never a failure.
KEPT_APART = "kept apart by the frame: "
# lock_order_reports' key for pass-through hooks the plugin could not measure: never part of a baseline.
UNMEASURED_HOOKS = "unmeasured hooks"
LOCK_PATTERN = re.compile(r"^(\[ours\] )?(?:kept apart by the frame: )?(live lock order inversion|lock order inversion|self-deadlock) \[([^\]]*)\]")
KNOWN_LOCK_PATTERNS = ROOT / ("scripts/lock_order_known.txt" if SKYRIM_VERSION == "1.6.1170.0"
                              else "scripts/lock_order_known-1.7.104.txt")
FORM_TYPE_NAMES = dict(enumerate(
    "NONE TES4 GRUP GMST KYWD LCRT AACT TXST MICN GLOB CLAS FACT HDPT EYES RACE SOUN ASPC SKIL MGEF SCPT LTEX ENCH "
    "SPEL SCRL ACTI TACT ARMO BOOK CONT DOOR INGR LIGH MISC APPA STAT SCOL MSTT GRAS TREE FLOR FURN WEAP AMMO NPC_ "
    "LVLN KEYM ALCH IDLM NOTE COBJ PROJ HAZD SLGM LVLI WTHR CLMT SPGD RFCT REGN NAVI CELL REFR ACHR PMIS PARW PGRE "
    "PBEA PFLA PCON PBAR PHZD WRLD LAND NAVM TLOD DIAL INFO QUST IDLE PACK CSTY LSCR LVSP ANIO WATR EFSH TOFT EXPL "
    "DEBR IMGS IMAD FLST PERK BPTD ADDN AVIF CAMS CPTH VTYP MATT IPCT IPDS ARMA ECZN LCTN MESG RGDL DOBJ LGTM MUSC "
    "FSTP FSTS SMBN SMQN SMEN DLBR MUST DLVW WOOP SHOU EQUP RELA SCEN ASTP OTFT ARTO MATO MOVT SNDR DUAL SNCT SOPM "
    "COLL CLFM REVB LENS LSPR VOLI".split()))
PLUGIN_LOADED = re.compile(r"\] Loaded \d+ resources$")
UNSYNCED_LINE = re.compile(r"^\[([^\]]+)\].*Reference sync: change flags ([0-9A-F]+) of ([0-9A-F]+) have no row")
REPROS = {
    "quit-main-menu": ("QASmoke", []),
    "quit-in-game": ("QASmoke", []),
    "quit-close-window": ("QASmoke", []),
    "qasmoke-exit": ("QASmoke", ["player.placeatme 000A2C8E", "coc Riverwood"]),
    # The same with the console open, as when typed (vanilla does not crash that way).
    "qasmoke-exit-console": ("QASmoke", ["player.placeatme 000A2C8E", "@show Console", "coc Riverwood"]),
}
CRASH_REGISTER = re.compile(r"^\t(R[A-Z0-9]+)\s+0x([0-9A-F]+)\s")
