"""A character made in Skyrim's creator while joining: what both games show of it and what the host keeps."""
from . import arrival, native_save
from .inventory import guest_record
from .join import _begin_join, _new_key, _observe_join, _pick_visible, base_view, face_view
from .visits import kept_character
from ..checks import Missing, join, visits
from ..checks.session import differences, field
from ..common import (
    FINISH_NAMING_OK, KHAJIIT_RACE, NAME_ACCEPT, NEW_CHARACTER_NAME,
    RACE_BASE, RACE_MENU, RACE_MENU_DONE_KEY,
)
from ..evidence import check, sample, until
from ..utilities import log

TUNIC, SHOES = 0x3C9FE, 0x3CA00  # the prisoner's clothes
KHAJIIT_SPELLS = (0x12FCD, 0x12FCC, 0xAA01D, 0xAA01E)


class CreatedCharacter:
    """Rinara as the creator left her. The creator's data is read before naming, which resumes the join."""

    def __init__(self, ctx, key, copy, appearance):
        self.ctx, self.key, self.copy = ctx, key, copy
        self.made, self.sections, self.tints = appearance

    def expect_same_on_both_games(self):
        ctx = self.ctx
        record = ctx.player_record("client")
        now = {f: ctx.form_save("client", 0x14, base=True, flags=f).get("data") for f in self.sections}
        row = dict(key=self.key, installed=record.get("key"), made=self.made,
                   guest=ctx.player_snapshot("client").get("identity"),
                   host=ctx.actor_snapshot("", self.copy).get("identity"),
                   chosen_tints=self.tints, tints=record.get("tints"),
                   guest_base={f"{f:#x}": dict(own=data, copy=now[f]) for f, data in self.sections.items()},
                   host_base=base_view(ctx, self.copy, now))
        check(ctx, f"created character and host copy {self.copy:X}", row, join.appearance_problems)
        until(ctx, f"[host] copy {self.copy:X} wears the created face", lambda: face_view(ctx, self.copy),
              join.face_problems, 15)

    def expect_starting_clothes(self):
        """The guest carries one of each and no more. The host keeps the same in its record."""
        ctx = self.ctx
        check(ctx, "[guest] carries only the starting clothes", ctx.player_record("client"), join.starting_kit)
        until(ctx, "[host] its record of the guest holds the starting clothes",
              lambda: {f"{item:X}": guest_record(ctx, item) for item in (TUNIC, SHOES)},
              lambda counts: differences(counts, {f"{TUNIC:X}": 1, f"{SHOES:X}": 1}), 15)

    def expect_starting_spells(self):
        ctx = self.ctx
        spells = {f"{who} {spell:X}": ctx.has_spell(instance, actor, spell) for spell in KHAJIIT_SPELLS
                  for who, instance, actor in (("guest", "client", 0x14), ("host", "", self.copy))}
        check(ctx, "Khajiit starting spells in both games", spells, lambda r: differences(r, dict.fromkeys(r, True)))

    def expect_host_keeps(self):
        until(self.ctx, f"[host] keeps created character {self.key}", lambda: kept_character(self.ctx, self.key),
              lambda row: join.kept_problems(row, dict(name=NEW_CHARACTER_NAME)), 15)

    def expect_returned(self):
        check(self.ctx, f"[guest] plays {NEW_CHARACTER_NAME} again", self.ctx.player_snapshot("client").get("identity"),
              lambda row: join.same_identity(row, self.made))


def joins_as_new_character(ctx):
    """Pick New character, make Rinara and enter the host's world. Returns her record from before the transfer."""
    attempt = _begin_join(ctx, choose=True)
    _, offered = _pick_visible(ctx, "makes a new character", lambda: _observe_join(ctx, attempt)[1], "new")
    customize(ctx)
    made = created(ctx, attempt[0])
    log(f"[guest] before transfer {made}")
    # A guest that joined before in this session is admitted to a later seat than two.
    world = native_save.wait_world(ctx, seat=None)
    session = ctx.player_command("guest", {"cmd": "status"}).get("session")
    check(ctx, "[guest] original join to the host world", session, lambda r: differences(r, dict(
        request=attempt[0], state="ready", transfer=True, world=world)))
    until(ctx, "[guest] takes input once the arrival fade is over", lambda: ctx.takes_input("guest"),
          lambda ready: [] if ready else ["no input after arriving"], 30)
    _new_key(ctx, ctx.player_record("guest")["key"], offered)
    return made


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


def expect_entered_as_made(ctx, made):
    """The same Khajiit, with her skills, grants and worn clothes, animates in both games."""
    joined = ctx.player_command("guest", {"cmd": "character"})
    check(ctx, "[guest] the new Khajiit keeps her grants and skills", dict(made=made, joined=joined),
          lambda row: visits.starter_problems(row, NEW_CHARACTER_NAME, KHAJIIT_RACE))
    # The only two non-gold stacks are worn. Identify both and exclude duplicate pieces.
    counts = {f"{item:X}": ctx.console_number("guest", f"player.getitemcount {item:X}") for item in (TUNIC, SHOES)}
    check(ctx, "[guest] one of each starter item", counts,
          lambda row: differences(row, {f"{TUNIC:X}": 1.0, f"{SHOES:X}": 1.0}))
    arrival.healthy(ctx)
