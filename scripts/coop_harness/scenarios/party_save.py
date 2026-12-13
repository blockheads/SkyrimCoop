"""Save and reload a live party through Skyrim's Journal, quick keys and inn door."""
import os
from contextlib import ExitStack

from . import arrival, native_save, solo_save
from ..common import (
    ACTIVATE_KEY, DOWN_KEY, ESCAPE_KEY, INN_DOOR_INSIDE, JOURNAL_ROOT, JOURNAL_SYSTEM, QUICKLOAD_KEY, QUICKSAVE_KEY,
)
from ..utilities import log


REASONS = ("guest_save", "guest_load", "unsettled", "busy", "native_failure", "record_failure",
           "missing_record", "cleaning_up", "question")


def check_folder(ctx, folder, owned):
    entries = set(folder.iterdir())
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
    if set(folder.iterdir()) - set(kept) - {path, path.with_suffix(".skse")}:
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


def guest_journal(ctx):
    # The shared guest shortcut closes the Journal with a legacy menu command. Use the player's keys.
    menu = "Journal Menu"

    def value(field):
        return ctx.menu_var("guest", menu, JOURNAL_SYSTEM + field)

    ctx.tap_key("guest", ESCAPE_KEY)
    ctx.wait_for("the guest opens the Journal", lambda: menu in ctx.menus("guest"), 5)
    ctx.move_cursor("guest", (910, 100))
    ctx.click("guest")
    ctx.wait_for("the guest opens System", lambda: ctx.menu_var("guest", menu, JOURNAL_ROOT + ".iCurrentTab") == 2, 5)
    ctx.move_cursor("guest", (700, 300))
    for _ in range(12):
        selected = value("CategoryList.selectedIndex")
        if value(f"CategoryList.entryList.{int(selected)}.text") == "$SAVE":
            break
        ctx.tap_key("guest", DOWN_KEY)
        ctx.wait_for("the System highlight moves", lambda: value("CategoryList.selectedIndex") != selected, 5)
    else:
        raise ctx.failure("Save is absent from the guest's System menu")
    ctx.tap_key("guest", ACTIVATE_KEY)
    listing = "SaveLoadListHolder.List_mc."
    ctx.wait_for("the guest sees only New Save", lambda: value("iCurrentState") == 1
                 and value(listing + "entryList.length") == 1, 10,
                 explain=lambda: (value("iCurrentState"), value(listing + "entryList.length")))
    ctx.move_cursor("guest", (700, 150))
    if value(listing + "selectedIndex") != 0:
        ctx.tap_key("guest", DOWN_KEY)
    ctx.wait_for("New Save is highlighted", lambda: value(listing + "selectedIndex") == 0, 5)
    ctx.tap_key("guest", ACTIVATE_KEY)


def guest_refusals(ctx, guest):
    def state():
        return ctx.menu_var("guest", "Journal Menu", JOURNAL_SYSTEM + "iCurrentState")

    ready(ctx)
    for total, action in enumerate(("Journal", "F5"), 1):
        check_folder(ctx, guest, {})
        since = ctx.log_mark("guest")
        if action == "Journal":
            guest_journal(ctx)
        else:
            ctx.tap_key("guest", QUICKSAVE_KEY)
        log(ctx.expect_logged("guest", "Save or load declined: Only the host saves", since))
        refusals(ctx, total)
        # Back out of the save list and then System if Skyrim left either open.
        if action == "Journal":
            for _ in range(2):
                before = state()
                if before is None:
                    break
                ctx.tap_key("guest", ESCAPE_KEY)
                ctx.wait_for("the guest can back out of the Journal", lambda: state() != before, 5)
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


def run(ctx):
    """Journal new and overwrite, F5, F9 and a door autosave with a guest whose own Journal and F5 are refused."""
    host, guest = empty_folders(ctx)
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

    with ExitStack() as files:
        first = ctx.journal_new_save("")
        before = own(ctx, files, host, first, "Save", {})
        restore("Journal new save", records, before)

        records = advance(ctx, records, 11)
        replacement = ctx.journal_new_save("", verify_overwrite=lambda rows: solo_save.verify_only_save(
            ctx, first, before, rows))
        owned = own(ctx, files, host, replacement, "Save", {})
        restore("Journal overwrite", records, owned)

        records = advance(ctx, records, 11)
        check_folder(ctx, host, owned)
        ctx.tap_key("", QUICKSAVE_KEY)
        quick = ctx.wait_for("F5 writes a quicksave", lambda: next(host.glob("Quicksave*.ess"), None), 15,
                             explain=lambda: counts(ctx))
        owned = own(ctx, files, host, quick, "Quicksave", owned)
        restore("F9 quickload", records, owned, quick=True)

        records = advance(ctx, records, 11)
        check_folder(ctx, host, owned)
        ctx.player_command("", {"cmd": "activate", "object": INN_DOOR_INSIDE})
        auto = ctx.wait_for("the inn door writes an autosave", lambda: next(host.glob("Autosave*.ess"), None), 45,
                            explain=lambda: counts(ctx))
        owned = own(ctx, files, host, auto, "Autosave", owned)
        restore("Journal load of door autosave", records, owned)

        guest_refusals(ctx, guest)
        if native_save.wait_world(ctx) != world:
            raise ctx.failure("Guest input changed the party's world")
        confirm(ctx, records)
        check_folder(ctx, host, owned)
        check_folder(ctx, guest, {})
        refusals(ctx, 2)
