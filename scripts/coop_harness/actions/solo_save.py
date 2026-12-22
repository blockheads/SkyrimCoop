"""One player's own save: its files, its character and the controls around it."""

from . import native_save
from .dialogue import input_state
from .input import InputActions
from ..checks import join, saves
from ..errors import Inconclusive
from ..evidence import check, until
from ..save_files import save_entries, unchanged


def controls(ctx, who):
    # In a Session, menus() and takes_input() each fetch status. Use one live heartbeat.
    if isinstance(ctx, InputActions):
        return input_state(ctx, who)
    # Standalone callers of the save helpers supply the two control observations directly.
    return dict(menus=sorted(ctx.menus(who, required=True)), input=ctx.takes_input(who))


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


def check_folder(ctx, folder, owned, *, setup=False, operation=""):
    entries = save_entries(folder)
    if entries != owned.keys():
        message = f"{operation}Unexpected save folder contents in {folder}: {entries ^ owned.keys()}"
        raise Inconclusive(message) if setup else ctx.failure(message)
    for path, old in owned.items():
        if not unchanged(path, old):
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
