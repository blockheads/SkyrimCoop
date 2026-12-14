"""Exercise Skyrim's own save routes with no party, using an empty, isolated prefix."""
import os
import stat
from contextlib import ExitStack
from uuid import uuid4

from . import arrival, native_save
from ..common import ACTIVATE_KEY, DOWN_KEY, INN_DOOR_INSIDE, QUICKLOAD_KEY, QUICKSAVE_KEY
from ..errors import Inconclusive
from ..utilities import log


def save_entries(folder):
    """An ordinary empty capture directory can outlive a visit. Other entries block a write."""
    entries = set(folder.iterdir())
    private = folder / "SkyrimCoop"
    if private in entries:
        info = private.lstat()
        linked = getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
        if stat.S_ISDIR(info.st_mode) and not linked and not any(private.iterdir()):
            entries.remove(private)
    return entries


def verify_only_save(ctx, expected, before, rows):
    # A slot on screen and the two files on disk must still be ours at confirmation.
    if rows != 2 or save_entries(expected.parent) != set(before):
        raise ctx.failure("Overwrite requires New Save and just this run's manual save")
    for path, old in before.items():
        now = path.lstat()
        if not os.path.samestat(now, old) or now.st_size != old.st_size or now.st_mtime_ns != old.st_mtime_ns:
            raise ctx.failure(f"Save changed under the overwrite prompt: {path}")


def console_slot(ctx, instance, name=None):
    path = native_save.save_path(ctx, instance, name or "Session" + uuid4().hex[:16])
    native_save.unused(ctx, path)
    return path


def console_save(ctx, files, instance, name=None):
    path = console_slot(ctx, instance, name)
    ctx.console_on(instance, f"save {path.stem}")
    own(ctx, files, path)
    return path.stem


def own(ctx, files, path):
    ctx.wait_for(f"{path.name} and its co-save finish", ctx.saves_written(path), 15)
    pair = {}
    for file, magic in ((path, b"TESV_SAVEGAME"), (path.with_suffix(".skse"), b"SKSE")):
        if file.is_symlink() or not file.is_file():
            raise ctx.failure(f"Unexpected save path {file}")
        with file.open("rb") as stream:
            if stream.read(len(magic)) != magic:
                raise ctx.failure(f"Bad save header at {file}")
            pair[file] = os.fstat(stream.fileno())
            files.callback(native_save.remove_created, file, pair[file])
    log(f"{path.name} wrote {pair[path].st_size} bytes and {pair[path.with_suffix('.skse')].st_size} co-save bytes")
    return pair


def ready(ctx):
    return "HUD Menu" in ctx.menus("") and ctx.takes_input("")


def continue_game(ctx):
    ctx.player_command("", {"cmd": "main_menu"})
    menu = "Main Menu"
    roots = ("_root.MenuHolder.Menu_mc.", "_root.Menu_mc.", "_root.StartMenuObj.")
    root = ctx.wait_for("the main menu's list is ready", lambda: next(
        (path for path in roots if ctx.menu_var("", menu, path + "MainListHolder.List_mc.selectedIndex") is not None),
        None), 35)
    log(f"Main menu movie root: {root}")
    listing = root + "MainListHolder.List_mc."

    def selected():
        return ctx.menu_var("", menu, listing + "selectedIndex")

    for _ in range(12):
        index = selected()
        label = ctx.menu_var("", menu, listing + f"entryList.{int(index)}.text") or ""
        if label.lstrip("$").casefold() == "continue":
            break
        ctx.tap_key("", DOWN_KEY)
        ctx.wait_for("the main menu selection moves", lambda: selected() != index, 5)
    else:
        raise ctx.failure("Continue is absent from the main menu")
    ctx.tap_key("", ACTIVATE_KEY)
    ctx.wait_for("Continue confirmation opens",
                 lambda: ctx.menu_var("", menu, root + "currentState") == "MainConfirm", 5)
    ctx.held_a_frame("")
    ctx.tap_key("", ACTIVATE_KEY)


def refusals(ctx):
    status = ctx.player_command("", {"cmd": "status"})
    counts = status["session"]["save_refusals"]
    log(f"Solo save and load refusals since startup: {counts}")
    if status["line"]["online"] or any(row["total"] for row in counts.values()):
        raise ctx.failure("Expected solo play without a single save or load refusal")


def run(ctx):
    """Journal new and overwrite, F5 and F9, a door autosave and Continue. Distinct gold proves each load."""
    folder = native_save.save_path(ctx, "", "probe").parent
    if save_entries(folder):
        raise Inconclusive(f"solo-save requires an empty test Saves directory: {folder}")
    refusals(ctx)

    def read():
        return ctx.host.rpc({"cmd": "character"}) or {}

    def expect(label, gold):
        ctx.wait_for(f"{label} restores {gold} gold", lambda: read().get("gold") == gold
                     and ready(ctx), 45, explain=lambda: sorted(ctx.menus("")))
        log(f"{label} confirmed with {gold} gold")

    def increase():
        gold = read()["gold"] + 17
        ctx.console_on("", "player.additem f 17")
        ctx.wait_for(f"mark progress with {gold} gold", lambda: read().get("gold") == gold, 10)
        return gold

    ctx.wait_for("the new character finishes startup", lambda: ready(ctx) and arrival.initialized(read()), 30)
    with ExitStack() as files:
        initial = read()["gold"]
        first = ctx.journal_new_save("")
        before = own(ctx, files, first)
        increase()
        ctx.load_latest_from_menu("")
        expect("Journal new and load", initial)

        revised = increase()
        replacement = ctx.journal_new_save("", verify_overwrite=lambda rows: verify_only_save(ctx, first, before, rows))
        revised_files = own(ctx, files, replacement)
        if save_entries(folder) != set(revised_files):
            raise ctx.failure("Overwrite left the previous save in the folder")
        increase()
        ctx.load_latest_from_menu("")
        expect("Journal overwrite and load", revised)

        quick = increase()
        ctx.tap_key("", QUICKSAVE_KEY)
        quicksave = ctx.wait_for("F5 writes a quicksave", lambda: next(folder.glob("Quicksave*.ess"), None), 15)
        own(ctx, files, quicksave)
        increase()
        ctx.tap_key("", QUICKLOAD_KEY)
        expect("F9 quickload", quick)

        travel = increase()
        ctx.player_command("", {"cmd": "activate", "object": INN_DOOR_INSIDE})
        autosave = ctx.wait_for("the load door autosaves", lambda: next(folder.glob("Autosave*.ess"), None), 45)
        own(ctx, files, autosave)
        expect("outside the inn", travel)
        increase()
        continue_game(ctx)
        expect("Continue from the door autosave", travel)
        refusals(ctx)
