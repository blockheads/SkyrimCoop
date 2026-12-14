"""Make a Khajiit in Skyrim's creator during the original guest join."""
from . import arrival, native_save, population
from ..checks import Missing, visits
from ..checks.session import differences, field
from ..common import (
    FINISH_NAMING_OK, INN, KHAJIIT_RACE, NAME_ACCEPT, NEW_CHARACTER_NAME,
    RACE_BASE, RACE_MENU, RACE_MENU_DONE_KEY,
)
from ..evidence import check, sample, until
from ..utilities import log


def run(ctx):
    """Create and name Rinara, then enter the same host's game with her starting gear and skills."""
    population.fresh(ctx, INN)
    until(ctx, "[guest] the startup fade clears before backing up the current game",
          lambda: dict(menus=sorted(ctx.menus("guest")), ready=ctx.takes_input("guest")),
          lambda r: differences(r, {"ready": True}) + ([] if "HUD Menu" in r["menus"] else ["no HUD"]), 30, setup=True)
    host = ctx.start_session("", _game=ctx.host)
    pending = ctx.start_session(f"create {host['port']}", _game=ctx.guest, until="creating")
    customize(ctx)
    made = created(ctx, pending["request"])
    log(f"[guest] before transfer {made}")

    world = native_save.wait_world(ctx)
    session = ctx.player_command("guest", {"cmd": "status"}).get("session")
    check(ctx, "[guest] original join to the host world", dict(session=session, world=world),
          lambda r: differences(r, {"world": host["world"]}) + differences(r["session"], dict(
              request=pending["request"], state="ready", transfer=True, world=host["world"])))
    joined = ctx.player_command("guest", {"cmd": "character"})
    log(f"[guest] after transfer {joined}")
    check_guest(ctx, made, joined)
    arrival.healthy(ctx)
    return joined


def customize(ctx):
    until(ctx, "[guest] joining opens the race list", lambda: ctx.race_panel("_SubList1.selectedIndex"),
          lambda row: [] if type(row) in (int, float) and row >= 0 else [f"race index {row}"], 90)

    def read_model():
        # ChangeRace updates the race before the model finishes reloading.
        loading = ctx.menu_var("guest", RACE_MENU, f"{RACE_BASE}.LoadingIconInstance._visible")
        if loading != 0:
            return dict(loading=loading)
        return dict(loading=loading, record=ctx.guest.rpc({"cmd": "character"}))

    def model_problems(row):
        if field(row, "loading", bool, int, float):
            return ["race model is loading"]
        record = field(row, "record", dict)
        return [] if field(record, "race", int) else ["no race on player model"]

    def identity():
        return until(ctx, "[guest] the player model returns", read_model, model_problems, 15)["record"]

    ctx.selects_race(KHAJIIT_RACE, identity)
    ctx.tap_key("guest", RACE_MENU_DONE_KEY)
    ctx.clicks_box_button("finish and name the character", FINISH_NAMING_OK)
    ctx.held_a_frame("guest")
    ctx.player_command("guest", {"cmd": "char", "text": NEW_CHARACTER_NAME})
    ctx.move_cursor("guest", NAME_ACCEPT)
    ctx.click("guest")


def created(ctx, request):
    """Only the creator's own grants count. A later host grant cannot satisfy this wait."""
    def read():
        status = ctx.player_command("guest", {"cmd": "status"})
        session = field(status, "session", dict)
        if issues := differences(session, dict(request=request, state="creating")):
            sample(ctx, "[guest] creation ended before observing DLC1Init", session, issues)
            raise ctx.failure("[guest] creation ended before observing DLC1Init: " + " | ".join(issues))
        blocking = sorted({RACE_MENU, "MessageBoxMenu", "TextEntryMenu"}.intersection(field(status, "menus", list)))
        row = dict(session=session, blocking=blocking)
        if not blocking:
            record = ctx.guest.rpc({"cmd": "character"})
            if not isinstance(record, dict) or record.get("ok") is not True:
                raise Missing("character unavailable during creation")
            row["character"] = record
            if record.get("installed") is True:
                check(ctx, "[guest] transfer before observing DLC1Init", row,
                      lambda r: visits.creator_problems(r, NEW_CHARACTER_NAME))
        return row

    return until(ctx, "[guest] the named character receives the DLC1Init perk and ability", read,
                 lambda row: visits.creator_problems(row, NEW_CHARACTER_NAME), 25)["character"]


def check_guest(ctx, made, joined):
    check(ctx, "[guest] the new Khajiit keeps her grants and skills", dict(made=made, joined=joined),
          lambda row: visits.starter_problems(row, NEW_CHARACTER_NAME, KHAJIIT_RACE))
    # The only two non-gold stacks are worn. Identify both and exclude duplicate pieces.
    counts = {f"{item:X}": ctx.console_number("guest", f"player.getitemcount {item:X}") for item in (0x3C9FE, 0x3CA00)}
    check(ctx, "[guest] one of each starter item", counts,
          lambda row: differences(row, {"3C9FE": 1.0, "3CA00": 1.0}))
