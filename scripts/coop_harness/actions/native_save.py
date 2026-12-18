"""An ordinary host save takes both players back. Guest save and load requests are refused."""
import os
import shutil
import struct
import sys
import uuid
import zlib
from contextlib import ExitStack
from pathlib import PureWindowsPath

from . import arrival, population
from .session import party_visit
from ..checks import Missing, join, saves
from ..checks.saves import PLAYERS, party
from ..checks.session import differences
from ..common import INN_DOOR_INSIDE, ROOT
from ..comparisons import distance
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, sample, until
from ..utilities import log


def round_trip(ctx, world, difficulty, saved, positions, *, first):
    token = "sc" + uuid.uuid4().hex[:20]
    host, guest = (save_path(ctx, who, token) for who in PLAYERS)
    blocked = guest.with_stem("sg" + token[2:])
    if host.parent.samefile(guest.parent):
        raise Inconclusive("native-save needs separate host and guest save folders")

    records = expect_counts(ctx, saved, archive=True)
    with ExitStack() as files:
        before = save_party(ctx, files, host, guest, blocked, spawn=first)
        later = advance_past_save(ctx, saved, records)
        refused(ctx, f"load {guest.stem}", "Only the host loads")
        same_world(ctx, world, "the guest's load leaves the party in its world")
        expect_counts(ctx, later)
        separate_players(ctx, away_from=positions["guest"])

        ctx.run_console(f"load {host.stem}", timeout=195, _game=ctx.host)
        restored = wait_world(ctx, world)
        require_reuse(ctx)
        require_difficulty(ctx, difficulty)
        confirm_counts(ctx, saved, records)
        unused(ctx, blocked)
        log(f"Host load {world} -> {restored} restored {saved}")
        compare_positions(ctx, positions)
        check_copies(ctx, before)
        return restored


def save_party(ctx, files, host, guest, blocked, *, spawn):
    before = saved_copies(ctx, spawn=spawn)
    check(ctx, "temporary copy flags before saving", before, saves.copy_flags)
    initial = cache(ctx)
    checkpoint(ctx, files, host, guest)
    until(ctx, "guest verifies an ordinary save during play",
          lambda: dict(before=initial, after=_transfer(ctx)), join.ahead_problems, 60)
    inspect_save(ctx, host, population.one(before["host"], "subject", (1 << 32) | 2))
    unused(ctx, blocked, setup=True)
    refused(ctx, f"save {blocked.stem}", "Only the host saves")
    unused(ctx, blocked)
    return before


def advance_past_save(ctx, saved, records):
    later = {}
    for who, gold, levels in (("host", 11, 2), ("guest", 53, 3)):
        later[who] = {"gold": saved[who]["gold"] + gold, "level": saved[who]["level"] + levels}
        ctx.console_on(who, f"player.additem f {gold}")
        ctx.console_on(who, f"player.setlevel {later[who]['level']}")
    # A console level edit need not fire a level-up event. Wait for both inventory reports.
    reported = {who: {"id": records[who]["id"], "gold": later[who]["gold"]} for who in PLAYERS}
    confirm_counts(ctx, later, reported, setup=True)
    return later


def shared_world(status, previous=0):
    """Ignore the ready heartbeat from before the load and either game still installing."""
    try:
        if not join.world_problems(dict(status, previous=(previous, 2))):
            return status["host"]["session"]["world"]
    except Missing:
        return None


def wait_world(ctx, previous=0, seat=2):
    """Fresh parties install the guest in seat two; each later admission in one session takes the next seat (None:
    any seat)."""
    world, _ = party_visit(ctx, (previous, seat))
    return world


def same_world(ctx, world, label):
    check(ctx, label, {"world": wait_world(ctx)}, lambda row: differences(row, {"world": world}))


def read(ctx, who, command):
    """An unavailable read can occur during a load. Never repeat a command that drives the game."""
    try:
        row = ctx.player_command(who, {"cmd": command})
    except GameCrash:
        raise
    except TestFailure as error:
        raise Inconclusive(str(error)) from error
    if not isinstance(row, dict) or row.get("ok") is False:
        raise Inconclusive(f"[{who or 'host'}] {command} unavailable")
    return row


def expect_counts(ctx, expected, *, archive=False, setup=False):
    def characters():
        if archive:
            return dict(expected=expected, archive=read(ctx, "host", "save_records"))
        return dict(expected=expected, native={who: read(ctx, who, "character") for who in expected})

    source = "host party records" if archive else "native players"
    row = until(ctx, f"{source} match {expected}", characters, saves.count_problems, 15, setup=setup)
    return party(row["archive"]) if archive else row["native"]


def confirm_counts(ctx, native, records, *, setup=False):
    """Keep each 15 s deadline. If the archive lags, refresh both characters on every further poll."""
    first = expect_counts(ctx, native, setup=setup)

    def both():
        nonlocal first
        current, first = first, None
        if current is None:
            current = {who: read(ctx, who, "character") for who in native}
        return dict(players=dict(expected=native, native=current),
                    records=dict(expected=records, archive=read(ctx, "host", "save_records")))

    row = until(ctx, "host party records and native players agree", both, saves.confirmed, 15)
    return party(row["records"]["archive"])


def refusal_counts(ctx):
    return {who: (read(ctx, who, "status").get("session") or {}).get("save_refusals") for who in PLAYERS}


def refused(ctx, command, reason):
    def notices(instance):
        return sum(line.startswith(reason) for line in ctx.system_chat(instance))

    before = notices("client")
    since = ctx.log_mark("guest")
    ctx.console_on("guest", command)
    log(ctx.expect_logged("guest", f"Save or load declined: {reason}", since))

    def chat():
        row = dict(before=before, guest=notices("client"), host=notices(""))
        if row["host"]:
            check(ctx, f"The host saw the guest's private refusal: {reason}", row,
                  lambda seen: differences(seen, {"host": 0}))
        return row

    until(ctx, f"new guest chat line for {reason}", chat,
          lambda row: [] if row["guest"] > row["before"] else [f"guest notices {row['guest']}, before {before}"], 10)


def _transfer(ctx):
    game = read(ctx, "guest", "status").get("game")
    return game.get("save_sync") if isinstance(game, dict) else None


def cache(ctx):
    return check(ctx, "guest save counters before saving", _transfer(ctx), join.cache_problems)


def require_reuse(ctx):
    check(ctx, "guest reuses the verified save without a second transfer", _transfer(ctx), join.reuse_problems)


def native_difficulty(ctx, who):
    try:
        value = ctx.difficulty(who)
    except GameCrash:
        raise
    except (KeyError, TestFailure) as error:
        raise Inconclusive(f"[{who}] native difficulty unavailable: {error}") from error
    if type(value) is not int:
        raise Inconclusive(f"[{who}] invalid native difficulty {value!r}")
    return value


def require_difficulty(ctx, expected):
    """Skyrim itself can keep the setting across a lost party notice."""
    def observed():
        pair = {}
        for who in PLAYERS:
            game = read(ctx, who, "status").get("game")
            pair[who] = dict(native=native_difficulty(ctx, who), party=(game or {}).get("party_difficulty"))
            if isinstance(game, dict) and "party_difficulty" not in game:
                pair[who]["unset"] = True
        return pair

    until(ctx, f"both party and native difficulty at {expected}", observed,
          lambda row: saves.difficulty_problems(row, expected), 10)


def at_saved_places(positions, actual):
    try:
        return not saves.position_problems(dict(saved=positions, actual=actual))
    except Missing:
        return False


def compare_positions(ctx, saved):
    def read_positions():
        pair = {who: ctx.game(who).read_status(live=True) for who in PLAYERS}
        return dict(saved=saved, actual={who: ((status or {}).get("player") or {}).get("position")
                                        for who, status in pair.items()})

    until(ctx, "each player at their saved position", read_positions, saves.position_problems, 10)


def separate_players(ctx, *, away_from=None):
    # Before saving, separate the players. After saving, move the guest away from the saved position.
    for form in (population.ORGNAR, INN_DOOR_INSIDE):
        ctx.console_on("guest", f"player.moveto {form:X}")
        positions = {who: ctx.player_rests(who) for who in PLAYERS}
        origin = positions["host"] if away_from is None else away_from
        if distance(origin, positions["guest"]) > 220:
            break
    else:
        raise Inconclusive(f"Could not move the guest away from {origin} in the inn: {positions}")

    def ready(host, guest):
        copies = (population.one(guest, "subject", (1 << 32) | 1), population.one(host, "subject", (1 << 32) | 2))
        return all(copies) and at_saved_places(positions, {who: row["position"] for who, row in zip(PLAYERS, copies)})

    population.observe(ctx, "each copy reaches its player's position", ready)
    return positions


def same_spawn(first, actors):
    return next((a for a in actors if a["mode"] == "local" and a["form"] == first["form"]
                 and a["handle"] == first["handle"] and a["base_form"] == first["base_form"]), None)


def saved_copies(ctx, *, spawn):
    if spawn:
        ctx.console_on("host", f"player.placeatme {population.CHICKEN:08X} 1")

    pair = population.census(ctx, "both players and a temporary NPC before the load", saves.before_save)
    for who in PLAYERS:
        log(f"[{who}] private bases before saving: {pair[who]['registered_private_bases']}")
    keys = ("form", "base_form", "handle", "subject", "game_flags", "mode")
    return {who: [{k: actor.get(k) for k in keys} for actor in pair[who]["actors"]
                  if actor["mode"] == "copy" and actor["form"] >= population.CREATED_ID]
            for who in PLAYERS}


def check_copies(ctx, before):
    arrival.healthy(ctx)
    start = population.observe(ctx, "the host's innkeeper has an animated copy", population.innkeeper)
    first = population.innkeeper(start["host"]["actors"], start["guest"]["actors"])
    end = population.census(ctx, "the same innkeeper keeps playing after the load",
                            lambda h, g: saves.innkeeper_playback(h, g, first), first=first)
    log(population.describe(end))
    for who, previous in before.items():
        actors = end[who]["actors"]
        log(f"[{who}] registered private bases observed: {end[who]['registered_private_bases']}")
        for old in previous:
            if same_spawn(old, actors):
                log(f"[{who}] former copy still local {old}")
    population.verify_retirement(ctx, {who: {actor["form"]: actor["handle"] for actor in previous}
                                       for who, previous in before.items()})


def inspect_save(ctx, path, actor):
    """Check the actual host save, including queued Papyrus deletes."""
    tools = str(ROOT / "scripts/re")
    if tools not in sys.path:
        sys.path.insert(0, tools)
    from deletion_queue import pending_deletes
    from lz4.block import LZ4BlockError
    from save_diff import Save
    if not actor:
        raise Inconclusive("No temporary guest copy identified in the host game")
    row = dict(actor=actor, changes={})
    try:
        data = Save(path)
        for key in (actor["form"], actor["base_form"]):
            if key in data.created:
                row["changes"][f"{key:08X}"] = {k: data.created[key][k] for k in ("type", "flags", "version")}
        row["deletes"] = [entry._asdict() for entry in pending_deletes(data)]
    except (OSError, ValueError, IndexError, struct.error, zlib.error, LZ4BlockError) as error:
        row["error"] = f"Unable to inspect {path.name}: {error}"
    check(ctx, f"{path.name} omits temporary guest forms and stale deletes", row, saves.save_contents)


def save_path(ctx, who, token):
    game = ctx.game(who)
    path = ctx.save_file(who, token)
    drive = game.prefix / "pfx/drive_c"
    if not path.is_relative_to(drive) or not path.parent.resolve().is_relative_to(game.prefix.resolve()):
        raise Inconclusive(f"[{who}] native-save requires an isolated test prefix")
    expected = PureWindowsPath("C:/", *path.parent.relative_to(drive).parts)
    actual = read(ctx, who, "save_folder").get("path")
    if not isinstance(actual, str) or PureWindowsPath(actual) != expected or not path.parent.is_dir():
        raise Inconclusive(f"[{who}] expected Skyrim to use {expected}, got {actual!r}")
    return path


def unused(ctx, path, *, setup=False):
    # Wine matches case-insensitively. An orphan co-save or a dangling link also occupies the name.
    if any(entry.name.split(".", 1)[0].casefold() == path.stem.casefold() for entry in path.parent.iterdir()):
        message = f"Expected an unused save name at {path}"
        raise Inconclusive(message) if setup else ctx.failure(message)


def unchanged(path, created):
    """A different file may now occupy the same save slot."""
    try:
        now = path.lstat()
    except FileNotFoundError:
        return False
    return os.path.samestat(now, created) and now.st_mtime_ns == created.st_mtime_ns and now.st_size == created.st_size


def _retire(ctx, path, created):
    with cleanup(ctx):
        if unchanged(path, created):
            path.unlink()


def own_pair(ctx, files, path, seconds=15):
    written = ctx.saves_written(path)
    until(ctx, f"{path.name} and its co-save finish", written,
          lambda stable: [] if stable else ["save or co-save absent or still being written"], seconds)
    return own_written_pair(ctx, files, path)


def own_written_pair(ctx, files, path):
    """Verify a completed save and remove only these files when the test is done."""
    pair = {}
    for file, magic in ((path, b"TESV_SAVEGAME"), (path.with_suffix(".skse"), b"SKSE")):
        if file.is_symlink() or not file.is_file():
            raise ctx.failure(f"Expected a regular save file at {file}")
        with file.open("rb") as stream:
            if stream.read(len(magic)) != magic:
                raise ctx.failure(f"Bad save header at {file}")
            pair[file] = os.fstat(stream.fileno())
            files.callback(_retire, ctx, file, pair[file])
    sample(ctx, "verified save headers and sizes", {p.name: info.st_size for p, info in pair.items()})
    return pair


def new_name():
    return "Session" + uuid.uuid4().hex[:16]


def write_save(ctx, files, who, path=None, *, seconds=15):
    """Write to a free slot and keep the verified pair until the caller finishes loading it."""
    if path is None:
        path = ctx.save_file(who, new_name())
    unused(ctx, path, setup=True)
    ctx.console_on(who, f"save {path.stem}")
    own_pair(ctx, files, path, seconds)
    return path.stem


def checkpoint(ctx, files, host, guest):
    unused(ctx, guest, setup=True)
    write_save(ctx, files, "host", host, seconds=30)
    copy_pair(ctx, files, host, guest)


def copy_pair(ctx, files, save, destination):
    """Create both files exclusively and retire only the copies this test made."""
    for source in (save, save.with_suffix(".skse")):
        target = destination.with_suffix(source.suffix)
        with source.open("rb") as stream, target.open("xb") as output:
            try:
                shutil.copyfileobj(stream, output)
                output.flush()
            finally:
                files.callback(_retire, ctx, target, os.fstat(output.fileno()))
