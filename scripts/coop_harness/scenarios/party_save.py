"""Save and reload a live party through Skyrim's Journal, quick keys and inn door."""
import os
from contextlib import ExitStack

from . import arrival, native_save, population, solo_save, visit_exit
from ..common import INN, INN_DOOR_INSIDE, QUICKLOAD_KEY, QUICKSAVE_KEY
from ..utilities import log


REASONS = ("guest_save", "guest_load", "unsettled", "busy", "native_failure", "record_failure",
           "missing_record", "cleaning_up", "question", "interrupted")


def check_folder(ctx, folder, owned):
    entries = solo_save.save_entries(folder)
    if entries != set(owned):
        raise ctx.failure(f"Unexpected save folder contents in {folder}: {entries ^ set(owned)}")
    for path, old in owned.items():
        now = path.lstat()
        if not os.path.samestat(now, old) or (now.st_size, now.st_mtime_ns) != (old.st_size, old.st_mtime_ns):
            raise ctx.failure(f"A save changed outside the requested write: {path}")


def empty_folders(ctx):
    host, guest = (native_save.save_path(ctx, who, "probe").parent for who in native_save.PLAYERS)
    if host.samefile(guest):
        raise ctx.failure("party-save needs separate host and guest save folders")
    for folder in (host, guest):
        check_folder(ctx, folder, {})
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


def counts(ctx):
    return {who: ctx.player_command(who, {"cmd": "status"})["session"]["save_refusals"]
            for who in native_save.PLAYERS}


def refusals(ctx, guest_saves):
    seen = counts(ctx)
    log(f"Party save refusals since startup: {seen}")
    for who, actual in seen.items():
        expected = {reason: {"total": 0, "autosaves": 0} for reason in REASONS}
        if who == "guest":
            expected["guest_save"]["total"] = guest_saves
        if actual != expected:
            raise ctx.failure(f"[{who}] expected save refusals {expected}, observed {actual}")


def ready(ctx):
    ctx.wait_for("both players regain input after the fade",
                 lambda: solo_save.ready(ctx) and "HUD Menu" in ctx.menus("guest") and ctx.takes_input("guest"),
                 45, explain=lambda: {who: sorted(ctx.menus(who)) for who in native_save.PLAYERS})


def outside_inn(ctx, expected=None):
    """An autosave filename alone can appear before the guest has followed the host."""
    last = {}

    def arrived():
        places = set()
        for who in native_save.PLAYERS:
            row = last[who] = ctx.game(who).rpc({"cmd": "actor_place", "actor": 0x14}) or {}
            if (not row.get("ok") or not row.get("cell_attached") or not row.get("has_3d")
                    or row.get("still_loading") or not row.get("worldspace") or not row.get("cell")):
                return None
            places.add((row["worldspace"], row["cell"]))
        if len(places) == 1 and (expected is None or expected in places):
            return places.pop()

    place = ctx.wait_for("both players arrive outside the inn", arrived, 45,
                         explain=lambda: f"expected {expected}, observed {last}")
    log(f"Both players outside the inn in worldspace {place[0]:X}, cell {place[1]:X}")
    return place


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
    native_save.expect_counts(ctx, native)
    return native_save.expect_counts(ctx, players, archive=True)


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
    host, guest = (ctx.player_command(who, {"cmd": "status"})["session"] for who in native_save.PLAYERS)
    mark = ctx.log_mark("guest")
    visit_exit.leave(ctx, host_menu=False)
    visit_exit.wait_status(ctx, "guest", "back in the original solo game",
                           lambda s: visit_exit.departed(s, guest, menu=False), 195, closed_since=mark)
    visit_exit.same_character(ctx, "guest", original, installed=False)
    visit_exit.solo_records(ctx, "guest")
    visit_exit.wait_status(ctx, "host", "hosting alone", lambda s: visit_exit.playing(s, host, guest=False)
                           and s["game"]["players"] == [])
    mark = ctx.log_mark("host")
    ctx.steam_command("host", "/leave")
    visit_exit.wait_status(ctx, "host", "offline with all queued deletions complete",
                           lambda s: visit_exit.departed(s, host, menu=False) and s["session"]["active"] is False
                           and s["session"]["pending_deletions"] == 0, closed_since=mark)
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
    ctx.wait_for(f"solo load restores {gold} gold from {saved.name}",
                 lambda: solo_save.ready(ctx) and (ctx.host.rpc({"cmd": "character"}) or {}).get("gold") == gold, 45)
    solo_save.refusals(ctx)
    native_save.expect_counts(ctx, {"host": {"id": records["host"]["id"]}, "guest": records["guest"]}, archive=True)
    check_folder(ctx, manual.parent, owned)
    log(f"Solo overwrite restored {gold} host gold and the retained guest {records['guest']}")
    return owned, dict(records, host=dict(records["host"], gold=gold))


def rejoin(ctx, previous, records, retained):
    host = ctx.start_session("", _game=ctx.host)
    if not host["world"] or host["world"] == previous:
        raise ctx.failure(f"Expected a new host world after {previous}, got {host}")
    # A portable guest file must not be able to repair a missing host record.
    native_save.expect_counts(ctx, records, archive=True)
    key = f"{records['guest']['id']:016x}"
    rows = ctx.joins_picking("returns from the solo overwrite", "kept", name=retained["name"], key=key)
    shown = [(row["name"], row["level"]) for row in rows if row["kind"] == "kept" and row["key"] == key]
    if shown != [(retained["name"], retained["level"])]:
        raise ctx.failure(f"Expected the retained guest {key} at level {retained['level']}, got {rows}")
    if native_save.wait_world(ctx) != host["world"]:
        raise ctx.failure("Rejoin changed the host's world")
    ready(ctx)
    visit_exit.same_character(ctx, "guest", retained, installed=True)
    confirm(ctx, records)
    arrival.healthy(ctx)
    log(f"World {host['world']} restored the guest from the host's row {key} with {retained['gold']} gold")


def run(ctx):
    """Reload a party through Journal, F9 and a door save, refuse guest saves, then overwrite solo and rejoin."""
    host, guest = empty_folders(ctx)
    population.fresh(ctx, INN)
    refusals(ctx, 0)
    entered = arrival.run(ctx)
    world = native_save.wait_world(ctx)
    ready(ctx)
    records = confirm(ctx, {who: {key: entered[who][key] for key in ("gold", "level")}
                            for who in native_save.PLAYERS})
    if empty_folders(ctx) != (host, guest):
        raise ctx.failure("Joining changed the save folders")

    def restore(label, saved, owned, *, quick=False):
        nonlocal world
        ready(ctx)
        advance(ctx, saved, 3)
        check_folder(ctx, host, owned)
        check_folder(ctx, guest, {})
        if quick:
            ctx.tap_key("", QUICKLOAD_KEY)
        else:
            ctx.load_latest_from_menu("")
        world = native_save.wait_world(ctx, world)
        ready(ctx)
        confirm(ctx, saved)
        arrival.healthy(ctx)
        refusals(ctx, 0)
        check_folder(ctx, host, owned)
        check_folder(ctx, guest, {})
        log(f"{label} restored both players in world {world}: {saved}")

    with ExitStack() as files, ExitStack() as rolling:
        first = ctx.journal_new_save("")
        before = own(ctx, files, host, first, "Save", {})
        restore("Journal new save", records, before)

        records = advance(ctx, records, 11)
        replacement, manual = overwrite(ctx, files, first, before)
        restore("Journal overwrite", records, manual)

        records = advance(ctx, records, 11)
        check_folder(ctx, host, manual)
        ctx.tap_key("", QUICKSAVE_KEY)
        quick = ctx.wait_for("F5 writes a quicksave", lambda: next(host.glob("Quicksave*.ess"), None), 15,
                             explain=lambda: counts(ctx))
        owned = own(ctx, rolling, host, quick, "Quicksave", manual)
        restore("F9 quickload", records, owned, quick=True)

        records = advance(ctx, records, 11)
        check_folder(ctx, host, owned)
        ctx.player_command("", {"cmd": "activate", "object": INN_DOOR_INSIDE})
        auto = ctx.wait_for("the inn door writes an autosave", lambda: next(host.glob("Autosave*.ess"), None), 45,
                            explain=lambda: counts(ctx))
        owned = own(ctx, rolling, host, auto, "Autosave", owned)
        destination = outside_inn(ctx)
        restore("Journal load of door autosave", records, owned)
        outside_inn(ctx, destination)

        guest_refusals(ctx, guest)
        if native_save.wait_world(ctx) != world:
            raise ctx.failure("Guest input changed the party's world")
        confirm(ctx, records)
        check_folder(ctx, host, owned)
        check_folder(ctx, guest, {})
        refusals(ctx, 2)

        # Give the guest a balance absent from every earlier save and from its original solo game.
        records = advance(ctx, records, 17)
        retained = ctx.player_command("guest", {"cmd": "character"})
        end_visit(ctx, entered["guest"])
        native_save.expect_counts(ctx, records, archive=True)
        check_folder(ctx, guest, {})
        check_folder(ctx, host, owned)

        # Retire only our quick and auto pairs so the Journal has exactly one possible overwrite.
        rolling.close()
        final, records = solo_overwrite(ctx, files, replacement, manual, records)
        rejoin(ctx, world, records, retained)
        check_folder(ctx, host, final)
        check_folder(ctx, guest, {})
        refusals(ctx, 2)
