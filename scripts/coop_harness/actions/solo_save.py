"""Exercise Skyrim's own save routes with no party, using an empty, isolated prefix."""
import stat
from contextlib import ExitStack

from . import native_save
from .dialogue import input_state
from .input import InputActions
from ..checks import join, saves
from ..checks.session import differences
from ..common import ACTIVATE_KEY, DOWN_KEY, INN_DOOR_INSIDE, QUICKLOAD_KEY, QUICKSAVE_KEY
from ..errors import Inconclusive
from ..evidence import check, until


def run(ctx):
    """Each load must undo a fresh gold change and give control back to the player."""
    folder = native_save.save_path(ctx, "", "probe").parent
    if save_entries(folder):
        raise Inconclusive(f"solo-save requires an empty test Saves directory: {folder}")
    refusals(ctx)
    start = until(ctx, "the new character finishes startup", lambda: player(ctx, startup=True),
                  saves.startup, 30, setup=True)
    with ExitStack() as files:
        journal_saves(ctx, files, folder, start["gold"])

        quick = increase(ctx)
        ctx.tap_key("", QUICKSAVE_KEY)
        native_save.own_pair(ctx, files, rolling_save(ctx, folder, "Quicksave", 15))
        increase(ctx)
        ctx.tap_key("", QUICKLOAD_KEY)
        expect_load(ctx, "F9 quickload", quick)

        travel = increase(ctx)
        ctx.player_command("", {"cmd": "activate", "object": INN_DOOR_INSIDE})
        native_save.own_pair(ctx, files, rolling_save(ctx, folder, "Autosave", 45))
        expect_load(ctx, "outside the inn", travel)
        increase(ctx)
        continue_game(ctx)
        expect_load(ctx, "Continue from the door autosave", travel)
        refusals(ctx)


def journal_saves(ctx, files, folder, initial):
    first = ctx.journal_new_save("")
    before = native_save.own_pair(ctx, files, first)
    increase(ctx)
    ctx.load_latest_from_menu("")
    expect_load(ctx, "Journal new and load", initial)

    revised = increase(ctx)
    replacement = overwrite(ctx, first, before)
    revised_files = native_save.own_pair(ctx, files, replacement)
    if save_entries(folder) != set(revised_files):
        raise ctx.failure("Overwrite left the previous save in the folder")
    increase(ctx)
    ctx.load_latest_from_menu("")
    expect_load(ctx, "Journal overwrite and load", revised)


def continue_game(ctx):
    ctx.player_command("", {"cmd": "main_menu"})
    menu = "Main Menu"
    roots = ("_root.MenuHolder.Menu_mc.", "_root.Menu_mc.", "_root.StartMenuObj.")

    def first_selection():
        for root in roots:
            index = ctx.menu_var("", menu, root + "MainListHolder.List_mc.selectedIndex")
            if index is not None:
                return dict(root=root, index=index)

    first = until(ctx, "the main menu's list is ready", first_selection,
                  lambda row: join.highlight_problems(row["index"], None), 35)
    root, index = first["root"], first["index"]
    listing = root + "MainListHolder.List_mc."

    def selected():
        return ctx.menu_var("", menu, listing + "selectedIndex")

    for _ in range(12):
        label = ctx.menu_var("", menu, listing + f"entryList.{int(index)}.text")
        if not isinstance(label, str) or not label:
            raise Inconclusive(f"Unreadable main menu label at row {index}")
        if label.lstrip("$").casefold() == "continue":
            break
        ctx.tap_key("", DOWN_KEY)
        index = until(ctx, "the main menu selection moves", selected,
                      lambda now: join.highlight_problems(now, index), 5)
    else:
        raise ctx.failure("Continue is absent from the main menu")
    ctx.tap_key("", ACTIVATE_KEY)
    until(ctx, "Continue confirmation opens", lambda: ctx.menu_var("", menu, root + "currentState"),
          lambda state: [] if state == "MainConfirm" else [f"main menu state {state!r}"], 5)
    ctx.held_a_frame("")
    ctx.tap_key("", ACTIVATE_KEY)


def controls(ctx, who):
    # In a Session, menus() and takes_input() each fetch status. Use one live heartbeat.
    if isinstance(ctx, InputActions):
        return input_state(ctx, who)
    # Standalone callers of the save helpers supply the two control observations directly.
    return dict(menus=sorted(ctx.menus(who, required=True)), input=ctx.takes_input(who))


def ready(ctx):
    return not saves.ready(controls(ctx, ""))


def character(ctx):
    row = ctx.host.rpc({"cmd": "character"})
    if not isinstance(row, dict) or row.get("ok") is not True:
        raise Inconclusive(f"Solo character unavailable: {row}")
    return row


def player(ctx, *, startup=False):
    row = character(ctx)
    keys = ("gold", "perks", "spells") if startup else ("gold",)
    return dict(controls(ctx, ""), **{key: row.get(key) for key in keys})


def expect_load(ctx, label, gold):
    until(ctx, f"{label} restores {gold} gold", lambda: dict(player(ctx), expected=gold), saves.restored, 45)


def increase(ctx):
    before = character(ctx).get("gold")
    if type(before) is not int:
        raise Inconclusive(f"Unreadable starting gold {before!r}")
    gold = before + 17
    ctx.console_on("", "player.additem f 17")
    until(ctx, f"mark progress with {gold} gold", lambda: {"gold": character(ctx).get("gold")},
          lambda row: differences(row, {"gold": gold}), 10, setup=True)
    return gold


def refusals(ctx):
    status = native_save.read(ctx, "", "status")
    row = dict(online=status.get("line", {}).get("online"), refusals=status.get("session", {}).get("save_refusals"))
    check(ctx, "solo play without a single save or load refusal", row, saves.solo_refusals)


def rolling_save(ctx, folder, kind, seconds, *, party=False):
    def read():
        names = sorted(path.name for path in folder.glob(f"{kind}*.ess"))
        row = dict(names=names)
        if not names and party:
            row["refusals"] = native_save.refusal_counts(ctx)
        return row

    row = until(ctx, f"the game writes a {kind}", read,
                lambda r: [] if r["names"] else [f"no {kind} in {folder}"], seconds)
    if len(row["names"]) != 1:
        raise Inconclusive(f"Cannot identify this run's {kind} among {row['names']}")
    return folder / row["names"][0]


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


def check_folder(ctx, folder, owned, *, setup=False, operation=""):
    entries = save_entries(folder)
    if entries != owned.keys():
        message = f"{operation}Unexpected save folder contents in {folder}: {entries ^ owned.keys()}"
        raise Inconclusive(message) if setup else ctx.failure(message)
    for path, old in owned.items():
        if not native_save.unchanged(path, old):
            raise ctx.failure(f"{operation}A save changed outside the requested write: {path}")


def overwrite(ctx, manual, pair):
    check_folder(ctx, manual.parent, pair)
    return ctx.journal_new_save("", verify_overwrite=lambda rows: verify_only_save(ctx, manual, pair, rows))


def verify_only_save(ctx, expected, before, rows):
    # Confirm the same pair again with the prompt open, immediately before pressing Return.
    if not join.index(rows):
        raise Inconclusive(f"Overwrite list size is unreadable: {rows}")
    if rows != 2:
        raise ctx.failure("Overwrite requires New Save and just this run's manual save")
    check_folder(ctx, expected.parent, before, operation="Overwrite: ")


def console_slot(ctx, instance):
    path = native_save.save_path(ctx, instance, native_save.new_name())
    native_save.unused(ctx, path, setup=True)
    return path


def console_save(ctx, files, instance, name=None):
    path = native_save.save_path(ctx, instance, name or native_save.new_name())
    return native_save.write_save(ctx, files, instance, path)
