"""Return to a running solo inn after /leave and after the host goes to the main menu."""
import hashlib
from pathlib import PureWindowsPath

from . import arrival, native_save, population
from ..common import CREATED_ID, ENTER_KEY, INN, PREFIX_STEM, SKYRIM_VERSION, TEST_HOME, WINDOWS
from ..utilities import log


def profiles(ctx, who):
    game = ctx.game(who)
    prefix = TEST_HOME / f"{PREFIX_STEM}-{'host' if who == 'host' else 'client'}"
    if WINDOWS or game.prefix != prefix or prefix.resolve() != prefix:
        raise ctx.failure(f"[{who}] visit-exit requires a dedicated Proton test prefix")
    drive = prefix / "pfx/drive_c"
    saves = game.my_games / "Saves"
    characters = game.my_games / "SkyrimCoop/characters"
    # Scratch creates Saves on first use. Check both destinations even when they don't exist yet.
    if not saves.is_relative_to(drive) or not all(p.resolve().is_relative_to(prefix) for p in (saves, characters)):
        raise ctx.failure(f"[{who}] save or character directory escapes {prefix}")
    actual = ctx.player_command(who, {"cmd": "save_folder"})["path"]
    expected = PureWindowsPath("C:/", *saves.relative_to(drive).parts)
    if PureWindowsPath(actual) != expected:
        raise ctx.failure(f"[{who}] expected the test save folder {expected}, got {actual!r}")
    return characters


def playing(status, admission, *, guest):
    session, line = status["session"], status["line"]
    return (session["request"] == admission["request"] and session["port"] == admission["port"] > 0
            and session["state"] == "ready" and session["world_ready"] and session["world"] == admission["world"] != 0
            and session["transfer"] is guest and (status["player"] > 1 if guest else status["player"] == 1)
            and line["online"] and line["sent"] > 0 and line["received"] > 0)


def departed(status, admission, *, menu):
    session, menus = status["session"], set(status["menus"])
    if (session["request"] != admission["request"] or session["state"] != "disconnected"
            or status["line"]["online"] or status["player"] or session["world"] or session["transfer"]):
        return False
    if menu:
        return "Main Menu" in menus and "Loading Menu" not in menus and not session["world_ready"]
    return session["world_ready"] and "HUD Menu" in menus and menus <= {"HUD Menu", "LoadWaitSpinner"}


def wait_status(ctx, who, label, check, timeout=20, *, closed_since=None):
    last = {}

    def observed():
        nonlocal last
        # A loading game may not answer. Don't fall back to a previous heartbeat on disk.
        last = ctx.game(who).rpc({"cmd": "status"}) or {}
        if not last.get("ok") or not check(last):
            return None
        # The view goes offline before the private load. LocalPlay closes only once PlaySession is idle.
        if closed_since is not None:
            trail = ctx.game(who).rpc({"cmd": "log_trail", "since": closed_since}) or {}
            closed = next((line for line in trail.get("lines", []) if line["seq"] >= closed_since
                           and line["text"].startswith("Local session closed:")), None)
            if not closed:
                return None
            log(f"[{who}] {closed['text']}")
        return last

    result = ctx.wait_for(f"[{who}] {label}", observed, timeout, explain=lambda: f"last status {last}")
    log(f"[{who}] {label} player={result['player']} session={result['session']} "
        f"ENet={result['line']} menus={result['menus']}")
    return result


def guest_id(records, guest):
    # The host may have kept the previous visit's character. Never infer identity from row order.
    rows = records["characters"]
    ids = {r["id"] for r in rows}
    if len(ids) != len(rows) or not all(ids) or records["player"] not in ids:
        return None
    matches = [r["id"] for r in rows if r["id"] != records["player"] and r["level"] == guest["level"]
               and r["gold"] == guest["gold"]]
    return matches[0] if len(matches) == 1 else None


def portable_gold(record, identity, seat):
    """Read only the v9 Character prefix through gold. In a fresh inn only plain stacks precede it."""
    payload = record[:-32]
    if not payload or hashlib.sha256(payload).digest() != record[-32:]:
        raise ValueError("bad portable record digest")
    offset = 0

    def bits(width):
        nonlocal offset
        start = offset
        offset += width
        if offset > len(payload) * 8:
            raise ValueError("truncated portable character")
        chunk = payload[start // 8:(offset + 7) // 8]
        return (int.from_bytes(chunk, "little") >> (start % 8)) & ((1 << width) - 1)

    def number():
        value = 0
        for shift in range(0, 64, 7):
            value |= bits(7) << shift
            if not bits(1):
                return value
        raise ValueError("bad portable integer")

    version, character, subject, life = number(), number(), number(), number()
    if version != 10 or character != identity or subject != ((1 << 32) | seat) or not life:
        raise ValueError("wrong portable version, character or player body")
    stacks = number()
    if stacks > 65536:
        raise ValueError("oversized portable inventory")
    for _ in range(stacks):
        item = number()
        # StackKey's nine presence bits, optional charge, six flags, effect count and optional mixture.
        if item > 0xF or bits(16) or number() or bits(1):
            break
        count = number()
        if item == 0xF:
            return count
    raise ValueError("expected plain gold in the fresh inn inventory")


def stored(ctx, path, identity, seat, gold):
    last = None

    def read():
        nonlocal last
        if path.is_symlink():
            raise ctx.failure(f"Unexpected linked guest record {path}")
        if not path.is_file():
            return False
        if path.stat().st_size > 8 * 1024 * 1024:
            raise ctx.failure(f"Oversized guest record {path}")
        try:
            last = portable_gold(path.read_bytes(), identity, seat)
            return last == gold
        except ValueError as error:
            raise ctx.failure(f"{path} has {error}") from error

    ctx.wait_for(f"[guest] {path.name} stores {gold} gold for player {seat}", read, 20,
                 explain=lambda: f"last stored gold {last}")
    log(f"[guest] verified {path.name} player={seat} gold={gold}")


def leave(ctx, *, host_menu):
    if host_menu:
        ctx.player_command("host", {"cmd": "main_menu"})
    else:
        # The local harness exposes keyboard dispatch but no chat draft for ctx.say to poll.
        ctx.tap_key("guest", ENTER_KEY)
        ctx.type_text("guest", "/leave")
        # The UI consumes key down synchronously. Release it before the return stalls frame polling.
        ctx.key("guest", ENTER_KEY, True)
        ctx.key("guest", ENTER_KEY, False)


def same_character(ctx, who, expected, *, installed):
    actual = ctx.player_command(who, {"cmd": "character"})
    if actual["installed"] is not installed or not arrival.same_player(expected, actual):
        raise ctx.failure(f"[{who}] expected installed={installed} and {expected}, got {actual}")
    log(f"[{who}] installed={installed} level={actual['level']} gold={actual['gold']} "
        f"race={actual['race']} base={actual['base']} skills={actual['skills']}")


def solo_records(ctx, who):
    records = ctx.player_command(who, {"cmd": "save_records"})
    if records["player"] or records["characters"]:
        raise ctx.failure(f"[{who}] expected a fresh solo game without a party, got {records}")


def selection(port, solo, returning):
    if returning is None:
        return f"join {port}", solo
    identity, previous = returning
    return f"join {port} pick host {identity}", previous


def visit(ctx, host, original, directory, *, level, host_menu, returning=None):
    # Each visit starts with a different unsaved solo game. The earlier backup cannot satisfy the second return.
    before = ctx.player_command("guest", {"cmd": "character"})
    ctx.console_on("guest", f"player.setlevel {level}")
    ctx.console_on("guest", "player.additem f 37")
    counts = dict(level=level, gold=before["gold"] + 37)
    solo = native_save.expect_counts(ctx, {"guest": counts})["guest"]
    existing = {p.name.casefold() for p in directory.glob("*")}
    command, chosen = selection(host["port"], solo, returning)
    counts = {key: chosen[key] for key in ("level", "gold")}
    joined = ctx.start_session(command, _game=ctx.guest)
    if joined["world"] != host["world"] or joined["port"] != host["port"]:
        raise ctx.failure(f"Guest joined a different host or world {joined}, expected {host}")

    wait_status(ctx, "host", "hosting", lambda s: playing(s, host, guest=False))
    guest = wait_status(ctx, "guest", "visiting", lambda s: playing(s, joined, guest=True))
    seat = guest["player"]
    same_character(ctx, "guest", chosen, installed=True)
    same_character(ctx, "host", original, installed=False)

    def record():
        return guest_id(ctx.player_command("host", {"cmd": "save_records"}), counts)

    identity = ctx.wait_for(f"the host records the guest with {counts}", record, 15)
    # LocalPlay binds account 707 to the joining ENet peer.
    path = directory / f"{707:016x}-{identity:016x}.rec"
    if returning is None:
        if path.name in existing:
            raise ctx.failure(f"Fresh solo import reused a guest file {path}")
    elif identity != returning[0] or path.name not in existing:
        raise ctx.failure(f"Expected the existing host character {returning[0]}, got {identity} at {path}")
    ctx.console_on("guest", "player.additem f 23")
    counts["gold"] += 23
    after = native_save.expect_counts(ctx, {"guest": counts})["guest"]
    ctx.wait_for(f"host sees {counts} for the same guest {identity}", lambda: record() == identity, 15)
    stored(ctx, path, identity, seat, counts["gold"])

    rows = population.observe(ctx, "both players animate together in the host's inn without the guest's chicken",
                              lambda h, g: population.player_ready(h, seat) and population.player_ready(g, 1)
                              and not any(a["base"] == population.CHICKEN and a["model"] for a in h + g), timeout=15)
    log(population.describe(rows))
    action = "host main menu" if host_menu else "guest /leave"
    wait_status(ctx, "guest", f"ready for {action}", lambda s: playing(s, joined, guest=True) and s["player"] == seat
                and (host_menu or set(s["menus"]) == {"HUD Menu"}))
    guest_mark = ctx.log_mark("guest")
    if host_menu:
        host_mark = ctx.log_mark("host")
    leave(ctx, host_menu=host_menu)
    if host_menu:
        wait_status(ctx, "host", "ended the session at the main menu", lambda s: departed(s, host, menu=True),
                    90, closed_since=host_mark)
    else:
        subject = (1 << 32) | seat
        ctx.wait_for("the departing guest leaves the host's inn", lambda: not any(
            a["subject"] == subject for a in ctx.player_command("host", {"cmd": "population"})["actors"]), 20)
        wait_status(ctx, "host", "still hosting", lambda s: playing(s, host, guest=False))
        same_character(ctx, "host", original, installed=False)

    wait_status(ctx, "guest", "back in solo play", lambda s: departed(s, joined, menu=False),
                195, closed_since=guest_mark)
    same_character(ctx, "guest", solo, installed=False)
    solo_records(ctx, "guest")
    stored(ctx, path, identity, seat, counts["gold"])
    return identity, after


def run(ctx, *, returning=False):
    """Visit twice. Restore a different solo game on each departure."""
    population.fresh(ctx, INN)
    if SKYRIM_VERSION != "1.7.104.0":
        raise ctx.failure("visit-exit requires Steam 1.7.104")
    profiles(ctx, "host")
    directory = profiles(ctx, "guest")
    # game_process matches each Linux process to its WINEPREFIX. Windows PIDs can repeat across prefixes.
    if ctx.game_process("host") == ctx.game_process("guest"):
        raise ctx.failure("visit-exit requires two separate Skyrim processes")
    for who in ("host", "guest"):
        solo_records(ctx, who)
        ctx.wait_for(f"[{who}] the startup fade and DLC1Init finish",
                     lambda: "HUD Menu" in ctx.menus(who) and ctx.takes_input(who)
                     and arrival.initialized(ctx.player_command(who, {"cmd": "character"})), 30)

    def fresh_inns(host, guest):
        return all(population.rendered(population.one(rows, "form", population.ORGNAR), "local")
                   and not any(a["base"] == population.CHICKEN for a in rows) for rows in (host, guest))

    population.observe(ctx, "both inns have Orgnar and no chicken", fresh_inns, timeout=15)

    def local_bird():
        rows = ctx.player_command("guest", {"cmd": "population"})["actors"]
        bird = population.one(rows, "base", population.CHICKEN)
        if population.rendered(bird, "local") and bird["form"] >= CREATED_ID and all(a["mode"] == "local" for a in rows):
            return bird["form"]

    ctx.console_on("guest", f"player.placeatme {population.CHICKEN:08X} 1")
    bird = ctx.wait_for("the guest has a local chicken in the solo inn", local_bird, 15)
    original = ctx.player_command("host", {"cmd": "character"})
    host = ctx.start_session("", _game=ctx.host)
    previous = None
    for level, host_menu in ((9, False), (12, True)):
        previous = visit(ctx, host, original, directory, level=level, host_menu=host_menu,
                         returning=previous if returning else None)
        ctx.wait_for(f"the guest's own chicken {bird:08X} returns without any copies", lambda: local_bird() == bird, 15)


def return_guest(ctx):
    """Choose the previous visit's host row instead of importing the second solo character."""
    run(ctx, returning=True)
