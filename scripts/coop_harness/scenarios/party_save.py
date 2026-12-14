"""Save and reload a live party through Skyrim's Journal, quick keys and inn door."""
import os
from contextlib import ExitStack

from . import arrival, native_save, population, solo_save, visit_exit
from ..checks import saves, visits
from ..checks.saves import REASONS as REASONS
from ..checks.session import differences, field
from ..common import INN, INN_DOOR_INSIDE, QUICKLOAD_KEY, QUICKSAVE_KEY
from ..errors import Inconclusive
from ..evidence import check, until
from ..utilities import log


def run(ctx):
    """Restore four party saves, deny guest writes, then keep the guest through a solo overwrite."""
    folders = empty_folders(ctx)
    host, guest = folders
    population.fresh(ctx, INN)
    refusals(ctx, 0)
    entered = arrival.run(ctx)
    world = native_save.wait_world(ctx)
    ready(ctx)
    records = confirm(ctx, {who: {key: entered[who][key] for key in ("gold", "level")}
                            for who in native_save.PLAYERS})
    if empty_folders(ctx, setup=False) != folders:
        raise ctx.failure("Joining changed the save folders")

    with ExitStack() as files, ExitStack() as rolling:
        first = ctx.journal_new_save("")
        before = own(ctx, files, host, first, "Save", {})
        world = restore(ctx, folders, world, "Journal new save", records, before)

        records = advance(ctx, records, 11)
        replacement, manual = overwrite(ctx, files, first, before)
        world = restore(ctx, folders, world, "Journal overwrite", records, manual)

        records = advance(ctx, records, 11)
        check_folder(ctx, host, manual)
        ctx.tap_key("", QUICKSAVE_KEY)
        quick = solo_save.rolling_save(ctx, host, "Quicksave", 15, party=True)
        owned = own(ctx, rolling, host, quick, "Quicksave", manual)
        world = restore(ctx, folders, world, "F9 quickload", records, owned, quick=True)

        records = advance(ctx, records, 11)
        check_folder(ctx, host, owned)
        ctx.player_command("", {"cmd": "activate", "object": INN_DOOR_INSIDE})
        auto = solo_save.rolling_save(ctx, host, "Autosave", 45, party=True)
        owned = own(ctx, rolling, host, auto, "Autosave", owned)
        destination = outside_inn(ctx)
        world = restore(ctx, folders, world, "Journal load of door autosave", records, owned)
        outside_inn(ctx, destination)

        records, retained = leave_after_guest_saves(ctx, folders, world, records, owned, entered["guest"])
        rolling.close()  # Leave exactly one possible Journal overwrite.
        final, records = solo_overwrite(ctx, files, replacement, manual, records)
        rejoin(ctx, world, records, retained)
        check_folder(ctx, host, final)
        check_folder(ctx, guest, {})
        refusals(ctx, 2)


def leave_after_guest_saves(ctx, folders, world, records, owned, original):
    host, guest = folders
    guest_refusals(ctx, guest)
    native_save.same_world(ctx, world, "guest input leaves the party in its world")
    confirm(ctx, records)
    check_folder(ctx, host, owned)
    check_folder(ctx, guest, {})
    refusals(ctx, 2)
    # Give the guest a balance absent from every save and its original solo game.
    records = advance(ctx, records, 17)
    retained = native_save.read(ctx, "guest", "character")
    end_visit(ctx, original)
    native_save.expect_counts(ctx, records, archive=True)
    check_folder(ctx, guest, {})
    check_folder(ctx, host, owned)
    return records, retained


def restore(ctx, folders, world, label, saved, owned, *, quick=False):
    host, guest = folders
    ready(ctx)
    advance(ctx, saved, 3)
    check_folder(ctx, host, owned)
    check_folder(ctx, guest, {})
    if quick:
        ctx.tap_key("", QUICKLOAD_KEY)
    else:
        ctx.load_latest_from_menu("")
    restored = native_save.wait_world(ctx, world)
    ready(ctx)
    confirm(ctx, saved)
    arrival.healthy(ctx)
    refusals(ctx, 0)
    check_folder(ctx, host, owned)
    check_folder(ctx, guest, {})
    log(f"{label} restored both players in world {restored}: {saved}")
    return restored


def check_folder(ctx, folder, owned, *, setup=False):
    entries = solo_save.save_entries(folder)
    if entries != set(owned):
        message = f"Unexpected save folder contents in {folder}: {entries ^ set(owned)}"
        raise Inconclusive(message) if setup else ctx.failure(message)
    for path, old in owned.items():
        now = path.lstat()
        if not os.path.samestat(now, old) or (now.st_size, now.st_mtime_ns) != (old.st_size, old.st_mtime_ns):
            raise ctx.failure(f"A save changed outside the requested write: {path}")


def empty_folders(ctx, *, setup=True):
    host, guest = (native_save.save_path(ctx, who, "probe").parent for who in native_save.PLAYERS)
    if host.samefile(guest):
        raise Inconclusive("party-save needs separate host and guest save folders")
    for folder in (host, guest):
        check_folder(ctx, folder, {}, setup=setup)
    return host, guest


def own(ctx, files, folder, path, kind, kept):
    if not path or path.parent != folder or not path.match(f"{kind}*.ess") or path in kept:
        raise ctx.failure(f"Expected a new {kind} in {folder}, got {path}")
    # Never adopt one of several candidates, even for a quicksave or autosave.
    if solo_save.save_entries(folder) - set(kept) - {path, path.with_suffix(".skse")}:
        raise ctx.failure(f"Unexpected files alongside {path}")
    owned = kept | solo_save.own(ctx, files, path)
    check_folder(ctx, folder, owned)
    return owned


def refusals(ctx, guest_saves):
    check(ctx, f"only {guest_saves} guest saves refused since startup", native_save.refusal_counts(ctx),
          lambda row: saves.party_refusals(row, guest_saves))


def ready(ctx):
    def read():
        return dict(host=solo_save.controls(ctx, ""), guest=solo_save.controls(ctx, "guest"))

    until(ctx, "both players regain input after the fade", read,
          lambda pair: [f"[{who}] {p}" for who, row in pair.items() for p in saves.ready(row)], 45)


def outside_inn(ctx, expected=None):
    """An autosave filename alone can appear before the guest has followed the host."""
    def places():
        return {who: ctx.game(who).rpc({"cmd": "actor_place", "actor": 0x14}) for who in native_save.PLAYERS}

    pair = until(ctx, f"both players arrive outside the inn at {expected or 'the same place'}", places,
                 lambda row: saves.exterior(row, expected), 45)
    return pair["host"]["worldspace"], pair["host"]["cell"]


def guest_refusals(ctx, guest):
    ready(ctx)
    for total, action in enumerate(("Journal", "F5"), 1):
        check_folder(ctx, guest, {})
        since = ctx.log_mark("guest")
        if action == "Journal":
            ctx.journal_new_save("guest", only_new=True)
        else:
            ctx.tap_key("guest", QUICKSAVE_KEY)
        log(ctx.expect_logged("guest", "Save or load declined: Only the host saves", since))
        refusals(ctx, total)
        ready(ctx)
        check_folder(ctx, guest, {})


def confirm(ctx, players):
    native = {who: {key: row[key] for key in ("level", "gold")} for who, row in players.items()}
    return native_save.confirm_counts(ctx, native, players)


def advance(ctx, records, amount):
    changed = {}
    for who, extra in (("host", amount), ("guest", 2 * amount)):
        changed[who] = dict(records[who], gold=records[who]["gold"] + extra)
        ctx.console_on(who, f"player.additem f {extra}")
    return confirm(ctx, changed)


def overwrite(ctx, files, manual, pair):
    check_folder(ctx, manual.parent, pair)
    saved = ctx.journal_new_save("", verify_overwrite=lambda rows: solo_save.verify_only_save(ctx, manual, pair, rows))
    return saved, own(ctx, files, manual.parent, saved, "Save", {})


def end_visit(ctx, original):
    """Let the guest get back to the inn, then stop hosting without leaving the current world."""
    host, guest = (native_save.read(ctx, who, "status").get("session") for who in native_save.PLAYERS)
    mark = ctx.log_mark("guest")
    visit_exit.leave(ctx, host_menu=False)
    visit_exit.wait_status(ctx, "guest", "back in the original solo game",
                           lambda s: visits.departed_problems(s, guest), 195, closed_since=mark)
    visit_exit.same_character(ctx, "guest", original, installed=False)
    visit_exit.solo_records(ctx, "guest")
    visit_exit.wait_status(ctx, "host", "hosting alone", lambda s: visits.playing_problems(s, host, guest=False)
                           + differences(s.get("game"), {"players": []}))
    mark = ctx.log_mark("host")
    ctx.steam_command("host", "/leave")
    visit_exit.wait_status(ctx, "host", "offline with all queued deletions complete",
                           lambda s: visits.departed_problems(s, host)
                           + differences(s["session"], dict(active=False, pending_deletions=0)), closed_since=mark)
    ready(ctx)


def solo_overwrite(ctx, files, manual, pair, records):
    # Solo saves carry the last party archive. Skyrim itself saves the host's subsequent progress.
    gold = records["host"]["gold"] + 19
    ctx.console_on("host", "player.additem f 19")
    native_save.expect_counts(ctx, {"host": {"gold": gold}})
    saved, owned = overwrite(ctx, files, manual, pair)
    ready(ctx)
    ctx.console_on("host", "player.additem f 7")
    native_save.expect_counts(ctx, {"host": {"gold": gold + 7}})
    check_folder(ctx, manual.parent, owned)
    ctx.load_latest_from_menu("")
    solo_save.expect_load(ctx, f"solo load from {saved.name}", gold)
    solo_save.refusals(ctx)
    native_save.expect_counts(ctx, {"host": {"id": records["host"]["id"]}, "guest": records["guest"]}, archive=True)
    check_folder(ctx, manual.parent, owned)
    log(f"Solo overwrite restored {gold} host gold and the retained guest {records['guest']}")
    return owned, dict(records, host=dict(records["host"], gold=gold))


def rejoin(ctx, previous, records, retained):
    host = ctx.start_session("", _game=ctx.host)
    check(ctx, f"new host world after {previous}", host,
          lambda row: [] if field(row, "world", int) > 0 and row["world"] != previous else [f"world {row['world']}"])
    # A portable guest file must not be able to repair a missing host record.
    native_save.expect_counts(ctx, records, archive=True)
    key = f"{records['guest']['id']:016x}"
    rows = ctx.joins_picking("returns from the solo overwrite", "kept", name=retained["name"], key=key)
    choice = dict(choices=rows, key=key, expected=dict(name=retained["name"], level=retained["level"]))
    check(ctx, "picker shows the retained guest", choice, saves.retained_guest)
    native_save.same_world(ctx, host["world"], "rejoin preserves the host's world")
    ready(ctx)
    visit_exit.same_character(ctx, "guest", retained, installed=True)
    confirm(ctx, records)
    arrival.healthy(ctx)
    log(f"World {host['world']} restored the guest from the host's row {key} with {retained['gold']} gold")
