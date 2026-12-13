"""Save and reload a live party through Skyrim's Journal, quick keys and inn door."""
import os
from contextlib import ExitStack

from . import arrival, native_save, solo_save
from ..common import INN_DOOR_INSIDE, QUICKLOAD_KEY, QUICKSAVE_KEY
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
