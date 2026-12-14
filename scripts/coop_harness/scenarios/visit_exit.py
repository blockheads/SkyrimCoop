"""Return to a running solo inn after /leave and after the host goes to the main menu."""
import hashlib
from pathlib import PureWindowsPath

from . import arrival, native_save, population
from ..common import CREATED_ID, ENTER_KEY, INN, PREFIX_STEM, SKYRIM_VERSION, TEST_HOME, WINDOWS
from ..checks import Missing, visits
from ..checks.session import differences, field
from ..errors import Inconclusive
from ..evidence import check, sample, until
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
    try:
        return not visits.playing_problems(status, admission, guest=guest)
    except Missing:
        return False


def departed(status, admission, *, menu):
    try:
        return not visits.departed_problems(status, admission, menu=menu)
    except Missing:
        return False


def wait_status(ctx, who, label, check, timeout=20, *, closed_since=None):
    """Keep the matching status and closure event together, without falling back to disk."""
    description = f"[{who}] {label}"
    game = ctx.game(who)
    last, problems, gap = None, [], None

    def observed():
        nonlocal last, problems, gap
        status = None
        try:
            status = game.rpc({"cmd": "status"})
            if not isinstance(status, dict) or status.get("ok") is not True:
                raise Missing("no live status")
            result = check(status)
            # Existing callers outside visits supply a predicate.
            issues = result if isinstance(result, list) else ([] if result else [label])
            row = dict(status=visits.status_view(status))
            if closed_since is not None and not issues:
                # Offline precedes the private load. LocalPlay closes only once PlaySession is idle.
                trail = game.rpc({"cmd": "log_trail", "since": closed_since})
                lines = field(trail, "lines", list)
                row["closed_since"] = closed_since
                row["closed"] = next((line for line in lines if field(line, "seq", int) >= closed_since
                                      and field(line, "text", str).startswith("Local session closed:")), None)
                if not row["closed"]:
                    issues = [f"no session closure since {closed_since}"]
            last, problems, gap = row, issues, None
            return None if issues else status
        except (Missing, Inconclusive) as error:
            gap = dict(reason=str(error), row=visits.status_view(status))
            return None

    def explain():
        if gap or last is None:
            raise Inconclusive(f"{description}: {gap['reason'] if gap else 'no status'}")
        return " | ".join(problems)

    try:
        result = ctx.wait_for(description, observed, timeout, explain=explain)
    finally:
        sample(ctx, description, last, problems, gap=gap)
    if last.get("closed"):
        log(f"[{who}] {last['closed']['text']}")
    log(f"{description} player_id={result['player_id']} session={result['session']} "
        f"ENet={result['line']} menus={result['menus']}")
    return result


def guest_id(records, guest):
    # The host may have kept the previous visit's character. Never infer identity from row order.
    try:
        counts = {key: field(guest, key, int) for key in ("level", "gold")}
        matches, _ = visits.guest_matches(records, counts)
    except Missing:
        return None
    return matches[0] if len(matches) == 1 else None


def portable_gold(record, identity, seat):
    """Read only the v12 Character prefix through gold. In a fresh inn only plain stacks precede it."""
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
    if version != 12 or character != identity or subject != ((1 << 32) | seat) or not life:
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
    def read():
        if path.is_symlink():
            raise ctx.failure(f"Unexpected linked guest record {path}")
        if not path.is_file():
            return {"exists": False}
        if path.stat().st_size > 8 * 1024 * 1024:
            raise ctx.failure(f"Oversized guest record {path}")
        try:
            return dict(exists=True, gold=portable_gold(path.read_bytes(), identity, seat))
        except ValueError as error:
            raise ctx.failure(f"{path} has {error}") from error

    until(ctx, f"[guest] {path.name} stores {gold} gold for player {seat}", read,
          lambda row: differences(row, {"gold": gold}) if row["exists"] else ["record absent"], 20)
    log(f"[guest] verified {path.name} player={seat} gold={gold}")


def leave(ctx, *, host_menu):
    if host_menu:
        ctx.player_command("host", {"cmd": "main_menu"})
    else:
        # The guest's return load can start on the same frame as the final Enter.
        ctx.tap_key("guest", ENTER_KEY)
        ctx.type_text("guest", "/leave")
        # The UI consumes key down synchronously. Release it before the return stalls frame polling.
        ctx.key("guest", ENTER_KEY, True)
        ctx.key("guest", ENTER_KEY, False)


def same_character(ctx, who, expected, *, installed):
    actual = ctx.player_command(who, {"cmd": "character"})
    check(ctx, f"[{who}] original character, installed={installed}", dict(before=expected, after=actual),
          lambda row: visits.character_problems(row["before"], row["after"], installed))
    log(f"[{who}] installed={installed} level={actual['level']} gold={actual['gold']} "
        f"race={actual['race']} base={actual['base']} skills={actual['skills']}")


def solo_records(ctx, who):
    records = ctx.player_command(who, {"cmd": "save_records"})
    check(ctx, f"[{who}] solo game without a party", records,
          lambda row: differences(row, dict(player=0, characters=[])))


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
    check(ctx, "guest entered the host's world", joined, lambda row: visits.joined_world(row, host))
    wait_status(ctx, "host", "hosting", lambda s: visits.playing_problems(s, host, guest=False))
    guest = wait_status(ctx, "guest", "visiting", lambda s: visits.playing_problems(s, joined, guest=True))
    seat = guest["player_id"]
    same_character(ctx, "guest", chosen, installed=True)
    same_character(ctx, "host", original, installed=False)
    identity = _recorded(ctx, counts)
    path = directory / f"{707:016x}-{identity:016x}.rec"
    check(ctx, "guest file belongs to this character", dict(existing=path.name in existing, identity=identity),
          lambda row: differences(row, dict(existing=True, identity=returning[0]) if returning else dict(existing=False)))

    ctx.console_on("guest", "player.additem f 23")
    counts = dict(counts, gold=counts["gold"] + 23)
    after = native_save.expect_counts(ctx, {"guest": counts})["guest"]
    _recorded(ctx, counts, identity)
    stored(ctx, path, identity, seat, counts["gold"])
    arrival.healthy(ctx, seat, no_chicken=True)
    _return_to_solo(ctx, host, original, joined, seat, solo, host_menu)
    stored(ctx, path, identity, seat, counts["gold"])
    return identity, after


def _recorded(ctx, counts, identity=None):
    row = until(ctx, f"the host records the guest with {counts}",
                lambda: dict(records=ctx.player_command("host", {"cmd": "save_records"}), counts=counts, identity=identity),
                visits.record_problems, 15)
    return guest_id(row["records"], counts)


def _return_to_solo(ctx, host, original, joined, seat, solo, host_menu):
    action = "host main menu" if host_menu else "guest /leave"
    wait_status(ctx, "guest", f"ready for {action}",
                lambda s: visits.playing_problems(s, joined, guest=True, seat=seat, hud=not host_menu))
    guest_mark = ctx.log_mark("guest")
    if host_menu:
        host_mark = ctx.log_mark("host")
    leave(ctx, host_menu=host_menu)
    if host_menu:
        wait_status(ctx, "host", "ended the session at the main menu", lambda s: visits.departed_problems(s, host, menu=True),
                    90, closed_since=host_mark)
    else:
        subject = (1 << 32) | seat
        until(ctx, "the departing guest leaves the host's inn",
              lambda: [field(a, "subject", int) for a in _actors(ctx, "host")],
              lambda ids: [f"still shows guest {subject}"] if subject in ids else [], 20)
        wait_status(ctx, "host", "still hosting", lambda s: visits.playing_problems(s, host, guest=False))
        same_character(ctx, "host", original, installed=False)

    wait_status(ctx, "guest", "back in solo play", lambda s: visits.departed_problems(s, joined),
                195, closed_since=guest_mark)
    same_character(ctx, "guest", solo, installed=False)
    solo_records(ctx, "guest")


def _actors(ctx, who):
    return field(ctx.player_command(who, {"cmd": "population"}), "actors", list)


def _inn(ctx, who):
    actors = _actors(ctx, who)
    return dict(innkeeper=[a for a in actors if field(a, "form", int) == population.ORGNAR],
                birds=[a for a in actors if field(a, "base", int) == population.CHICKEN])


def _local_bird(ctx, original=None):
    def read():
        actors = _actors(ctx, "guest")
        return dict(birds=[a for a in actors if field(a, "base", int) == population.CHICKEN],
                    others=[field(a, "form", int) for a in actors if field(a, "mode", str) != "local"])

    label = "the guest has a local chicken" if original is None else f"chicken {original:08X} returns without copies"
    row = until(ctx, label, read, lambda r: visits.bird_problems(r, CREATED_ID, original), 15, setup=original is None)
    return row["birds"][0]["form"]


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
        until(ctx, f"[{who}] the startup fade and DLC1Init finish",
              lambda: dict(menus=sorted(ctx.menus(who)), input=ctx.takes_input(who),
                           record=ctx.player_command(who, {"cmd": "character"})),
              lambda r: differences(r, {"input": True}) + visits.grants(r["record"])
              + ([] if "HUD Menu" in r["menus"] else ["no HUD"]), 30, setup=True)
    until(ctx, "both inns have Orgnar and no chicken",
          lambda: {who: _inn(ctx, who) for who in ("host", "guest")}, visits.inn_problems, 15, setup=True)
    ctx.console_on("guest", f"player.placeatme {population.CHICKEN:08X} 1")
    bird = _local_bird(ctx)
    original = ctx.player_command("host", {"cmd": "character"})
    host = ctx.start_session("", _game=ctx.host)
    previous = None
    for level, host_menu in ((9, False), (12, True)):
        previous = visit(ctx, host, original, directory, level=level, host_menu=host_menu,
                         returning=previous if returning else None)
        _local_bird(ctx, bird)


def return_guest(ctx):
    """Choose the previous visit's host row instead of importing the second solo character."""
    run(ctx, returning=True)
