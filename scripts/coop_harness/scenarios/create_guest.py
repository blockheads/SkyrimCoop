"""Make a Khajiit in Skyrim's creator during the original guest join."""
from . import arrival, native_save, population
from ..common import (
    FINISH_NAMING_OK, INN, KHAJIIT_RACE, NAME_ACCEPT, NEW_CHARACTER_NAME,
    RACE_BASE, RACE_MENU, RACE_MENU_DONE_KEY,
)
from ..utilities import log


def customize(ctx):
    ctx.wait_for("[guest] joining opens the race list",
                 lambda: ctx.race_panel("_SubList1.selectedIndex") not in (None, -1), 90, explain=ctx.race_menu_state)

    def readable():
        # ChangeRace updates the race before the model finishes reloading.
        if ctx.menu_var("guest", RACE_MENU, f"{RACE_BASE}.LoadingIconInstance._visible") == 0:
            record = ctx.guest.rpc({"cmd": "character"}) or {}
            if record.get("race"):
                return record

    def identity():
        return readable() or ctx.wait_for("[guest] the player model returns", readable, 15, explain=ctx.race_menu_state)

    ctx.selects_race(KHAJIIT_RACE, identity)
    ctx.tap_key("guest", RACE_MENU_DONE_KEY)
    ctx.clicks_box_button("finish and name the character", FINISH_NAMING_OK)
    ctx.held_a_frame("guest")
    ctx.player_command("guest", {"cmd": "char", "text": NEW_CHARACTER_NAME})
    ctx.move_cursor("guest", NAME_ACCEPT)
    ctx.click("guest")


def created(ctx, request):
    # Sample during the creator's own settling window. An inherited host grant cannot satisfy this check.
    last = {}

    def named():
        nonlocal last
        status = ctx.player_command("guest", {"cmd": "status"})
        session = status["session"]
        if session["request"] != request or session["state"] != "creating":
            raise ctx.failure(f"[guest] creation ended before observing DLC1Init on {NEW_CHARACTER_NAME} "
                              f"with session {session} and character {last}")
        if {RACE_MENU, "MessageBoxMenu", "TextEntryMenu"}.intersection(status["menus"]):
            return None
        last = ctx.guest.rpc({"cmd": "character"}) or {}
        if last.get("ok") and not last["installed"] and last["name"] == NEW_CHARACTER_NAME and arrival.initialized(last):
            return last

    return ctx.wait_for("[guest] the named character receives the DLC1Init perk and ability", named, 25,
                        explain=lambda: f"menus {ctx.menus('guest')}, last character {last}")


def check_guest(ctx, made, joined):
    for record in (made, joined):
        stacks = 3 if record["gold"] else 2
        if (record["name"] != NEW_CHARACTER_NAME or record["race"] != KHAJIIT_RACE or record["level"] != 1
                or not arrival.initialized(record) or record["worn"] != 2 or record["stacks"] != stacks):
            raise ctx.failure(f"[guest] expected the new Khajiit with DLC1Init and only the two starter pieces: {record}")
    if not made["skills"] or joined["skills"] != made["skills"]:
        raise ctx.failure(f"[guest] skills changed during transfer: {made['skills']} -> {joined['skills']}")
    # With exactly two non-gold stacks, both worn, identify each and exclude duplicate pieces.
    for item in (0x3C9FE, 0x3CA00):
        count = ctx.console_number("guest", f"player.getitemcount {item:X}")
        if count != 1:
            raise ctx.failure(f"[guest] expected one starter item {item:X}, found {count}")


def run(ctx):
    """Create and name Rinara, then enter the same host's game with her starting gear and skills."""
    population.fresh(ctx, INN)
    ctx.wait_for("[guest] the startup fade clears before backing up the current game",
                 lambda: "HUD Menu" in ctx.menus("guest") and ctx.takes_input("guest"), 30)
    host = ctx.start_session("", _game=ctx.host)
    pending = ctx.start_session(f"create {host['port']}", _game=ctx.guest, until="creating")
    customize(ctx)
    made = created(ctx, pending["request"])
    log(f"[guest] before transfer {made}")

    world = native_save.wait_world(ctx)
    session = ctx.player_command("guest", {"cmd": "status"})["session"]
    if session["request"] != pending["request"] or world != host["world"]:
        raise ctx.failure(f"[guest] expected the original join {pending} to world {host['world']}, got {session}")
    joined = ctx.player_command("guest", {"cmd": "character"})
    log(f"[guest] after transfer {joined}")
    if not joined["installed"]:
        raise ctx.failure("[guest] ready without installing the created character")
    check_guest(ctx, made, joined)
    arrival.healthy(ctx)
    return joined
