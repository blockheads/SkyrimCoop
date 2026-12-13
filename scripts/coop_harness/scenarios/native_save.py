"""An ordinary host save takes both players back. Guest save and load requests are refused."""
import os
import shutil
import sys
import uuid
from contextlib import ExitStack
from pathlib import PureWindowsPath

from . import arrival, population
from ..common import ROOT
from ..game import playing_as
from ..utilities import log


PLAYERS = ("host", "guest")


def shared_world(status, previous=0):
    """Ignore the ready heartbeat from before the load and either game still installing."""
    world = None
    for number, who in enumerate(PLAYERS, 1):
        game = status.get(who) or {}
        session = game.get("session", {})
        if (not playing_as(game, guest=who == "guest") or game["player_id"] != number
                or not session.get("world") or session["world"] == previous
                or (who == "guest" and session.get("transfer") is not True)):
            return None
        if world is not None and world != session["world"]:
            return None
        world = session["world"]
    return world


def wait_world(ctx, previous=0):
    last = {}

    def both():
        for who in PLAYERS:
            last[who] = ctx.game(who).rpc({"cmd": "status"})
            session = (last[who] or {}).get("session", {})
            if session.get("state") in ("failed", "disconnected"):
                raise ctx.failure(f"[{who}] lost the session during native-save: {session}")
        return shared_world(last, previous)

    return ctx.wait_for("both players in the same new world with the guest installed", both, 195,
                        explain=lambda: f"previous world {previous}, last status {last}")


def party(records):
    rows = records["characters"]
    player = records["player"]
    by_id = {row["id"]: row for row in rows}
    if len(rows) != 2 or len(by_id) != 2 or not all(by_id) or player not in by_id:
        return {}
    host = by_id.pop(player)
    return {"host": host, "guest": next(iter(by_id.values()))}


def expect_counts(ctx, expected, *, archive=False):
    last = {}

    def matches():
        nonlocal last
        if archive:
            last = ctx.player_command("host", {"cmd": "save_records"})
            players = party(last)
        else:
            last = {who: ctx.player_command(who, {"cmd": "character"}) for who in PLAYERS}
            players = last
        if all(players.get(who, {}).get(key) == value for who, row in expected.items() for key, value in row.items()):
            return players

    source = "host party records" if archive else "native players"
    return ctx.wait_for(f"{source} match {expected}", matches, 15, explain=lambda: f"last read {last}")


def save_path(ctx, who, token):
    game = ctx.game(who)
    path = ctx.save_file(who, token)
    drive = game.prefix / "pfx/drive_c"
    if not path.is_relative_to(drive) or not path.parent.resolve().is_relative_to(game.prefix.resolve()):
        raise ctx.failure(f"[{who}] native-save requires an isolated test prefix")
    expected = PureWindowsPath("C:/", *path.parent.relative_to(drive).parts)
    actual = ctx.player_command(who, {"cmd": "save_folder"})["path"]
    if PureWindowsPath(actual) != expected or not path.parent.is_dir():
        raise ctx.failure(f"[{who}] expected Skyrim to use {expected}, got {actual!r}")
    return path


def unused(ctx, path):
    # Wine matches case-insensitively. An orphan co-save or a dangling link also occupies the name.
    if any(entry.name.split(".", 1)[0].casefold() == path.stem.casefold() for entry in path.parent.iterdir()):
        raise ctx.failure(f"Expected an unused save name at {path}")


def remove_created(path, created):
    try:
        now = path.lstat()
    except FileNotFoundError:
        return
    if os.path.samestat(now, created) and now.st_mtime_ns == created.st_mtime_ns and now.st_size == created.st_size:
        path.unlink()


def checkpoint(ctx, files, host, guest):
    unused(ctx, host)
    unused(ctx, guest)
    ctx.console_on("host", f"save {host.stem}")
    ctx.wait_for("host writes the named save and co-save", ctx.saves_written(host), 30)
    sources = (host, host.with_suffix(".skse"))
    for source, magic in zip(sources, (b"TESV_SAVEGAME", b"SKSE")):
        if source.is_symlink() or not source.is_file():
            raise ctx.failure(f"Expected a regular save file at {source}")
        with source.open("rb") as stream:
            if stream.read(len(magic)) != magic:
                raise ctx.failure(f"Bad save header at {source}")
            files.callback(remove_created, source, os.fstat(stream.fileno()))

    # Give the guest a real load target without replacing either file.
    for source in sources:
        target = guest.with_suffix(source.suffix)
        with source.open("rb") as stream, target.open("xb") as output:
            try:
                shutil.copyfileobj(stream, output)
                output.flush()
            finally:
                files.callback(remove_created, target, os.fstat(output.fileno()))


def refused(ctx, command, reason):
    since = ctx.log_mark("guest")
    ctx.console_on("guest", command)
    log(ctx.expect_logged("guest", f"Save or load declined: {reason}", since))


def spawned_changes(path, actor):
    """Separate a save that includes a co-op actor from one that leaves a live actor behind."""
    sys.path.insert(0, str(ROOT / "scripts/re"))
    import save_diff
    data = save_diff.Save(path)
    return {f"{key:08X}": {field: entry[field] for field in ("type", "flags", "version")}
            for key, entry in data.created.items() if key in (actor["form"], actor["base_form"])}


def same_spawn(first, actors):
    return next((a for a in actors if a["mode"] == "local" and a["form"] == first["form"]
                 and a["handle"] == first["handle"] and a["base_form"] == first["base_form"]), None)


def saved_copies(ctx):
    ctx.console_on("host", f"player.placeatme {population.CHICKEN:08X} 1")

    def ready(host, guest):
        chicken = population.one(host, "base", population.CHICKEN)
        bird = population.representative(host, guest, chicken)
        return (bird and bird["form"] >= population.CREATED_ID
                and population.player_ready(host, 2) and population.player_ready(guest, 1))

    sample = population.observe(ctx, "both players and a temporary NPC before the load", ready)
    return {who: [actor for actor in sample[who]["actors"]
                  if actor["mode"] == "copy" and actor["form"] >= population.CREATED_ID]
            for who in PLAYERS}


def cache(ctx):
    status = ctx.player_command("guest", {"cmd": "status"})
    data = status.get("game", {}).get("save_sync", {})
    if any(type(data.get(field)) is not int or data[field] < 0 for field in ("ahead", "ahead_bytes", "world_bytes")):
        raise ctx.failure(f"Guest has no usable save counters: {data}")
    return data


def require_reuse(ctx):
    data = cache(ctx)
    if data.get("reused") is not True or data.get("retried") is not False or data["world_bytes"] != 0:
        raise ctx.failure(f"Guest needed a second world transfer for an advertised save: {data}")
    log(f"Guest reused the verified save and applied the new private record: {data}")


def require_difficulty(ctx, expected):
    """Check each game's party state too. Skyrim itself can keep the setting across a lost notice."""
    def observed():
        return all(ctx.player_command(who, {"cmd": "status"}).get("game", {}).get("party_difficulty") == expected
                   and ctx.difficulty(who) == expected for who in PLAYERS)

    ctx.wait_for(f"both party and native difficulty at {expected}", observed, 10)


def run(ctx):
    """Save both characters through the console, refuse guest requests and follow an ordinary host load."""
    entered = arrival.run(ctx)
    world = wait_world(ctx)
    difficulty = ctx.difficulty("host")
    require_difficulty(ctx, difficulty)
    token = "sc" + uuid.uuid4().hex[:20]
    host, guest = (save_path(ctx, who, token) for who in PLAYERS)
    blocked = guest.with_stem("sg" + token[2:])
    if host.parent.samefile(guest.parent):
        raise ctx.failure("native-save needs separate host and guest save folders")

    saved = {who: {key: entered[who][key] for key in ("gold", "level")} for who in PLAYERS}
    ctx.console_on("guest", "player.additem f 23")
    saved["guest"]["gold"] += 23
    expect_counts(ctx, saved)
    records = expect_counts(ctx, saved, archive=True)

    with ExitStack() as files:
        before = saved_copies(ctx)
        for who, actors in before.items():
            log(f"[{who}] temporary copies before saving {actors}")
            for actor in actors:
                flags = actor["game_flags"]
                if flags == 0xFFFF or not flags & 0x80:
                    raise ctx.failure(f"[{who}] invalid live copy flags {flags:#06x} on {actor['form']:08X}")
        initial = cache(ctx)
        checkpoint(ctx, files, host, guest)

        def received():
            data = cache(ctx)
            if data["ahead"] > initial["ahead"] and data["ahead_bytes"] > initial["ahead_bytes"]:
                return data
            return None

        uploaded = ctx.wait_for("guest verifies an ordinary save during play", received, 60,
                                explain=lambda: f"before {initial}, guest {cache(ctx)}")
        log(f"Guest verified the background save: {uploaded}")
        changes = spawned_changes(host, population.one(before["host"], "subject", (1 << 32) | 2))
        log(f"Host ESS contains these guest copy change forms: {changes}")
        unused(ctx, blocked)
        refused(ctx, f"save {blocked.stem}", "Only the host saves")
        unused(ctx, blocked)

        later = {}
        for who, gold, levels in (("host", 11, 2), ("guest", 53, 3)):
            later[who] = {"gold": saved[who]["gold"] + gold, "level": saved[who]["level"] + levels}
            ctx.console_on(who, f"player.additem f {gold}")
            ctx.console_on(who, f"player.setlevel {later[who]['level']}")
        expect_counts(ctx, later)
        # A console level edit need not fire a level-up event. Wait for both inventory reports.
        expect_counts(ctx, {who: {"id": records[who]["id"], "gold": later[who]["gold"]} for who in PLAYERS},
                      archive=True)
        refused(ctx, f"load {guest.stem}", "Only the host loads")
        if wait_world(ctx) != world:
            raise ctx.failure("The guest's load replaced the party's world")
        expect_counts(ctx, later)

        ctx.run_console(f"load {host.stem}", timeout=195, _game=ctx.host)
        restored = wait_world(ctx, world)
        require_reuse(ctx)
        require_difficulty(ctx, difficulty)
        for who in PLAYERS:
            status = ctx.player_command(who, {"cmd": "status"})
            counts = status["session"]["save_refusals"]
            log(f"[{who}] save requests refused since startup: {counts}")
            if who == "guest" and not all(counts[kind]["total"] for kind in ("guest_save", "guest_load")):
                raise ctx.failure("Guest save and load refusals were not both observed")
        expect_counts(ctx, saved)
        expect_counts(ctx, records, archive=True)
        unused(ctx, blocked)
        log(f"Host load {world} -> {restored} restored {saved}")
        arrival.healthy(ctx)
        start = population.observe(ctx, "the host's innkeeper has an animated copy", population.innkeeper)
        first = population.innkeeper(start["host"]["actors"], start["guest"]["actors"])
        end = population.observe(ctx, "the same innkeeper keeps playing after the load",
                                 lambda h, g: population.playing(first, population.innkeeper(h, g), .25))
        log(population.describe(end))
        for who, previous in before.items():
            actors = end[who]["actors"]
            log(f"[{who}] registered private bases observed: {end[who]['registered_private_bases']}")
            for old in previous:
                if same_spawn(old, actors):
                    log(f"[{who}] former copy still local {old}")
        population.verify_retirement(ctx, {who: {actor["form"]: actor["handle"] for actor in previous}
                                           for who, previous in before.items()})
        if changes:
            raise ctx.failure(f"The host serialized the temporary guest copy: {changes}")
