"""Scenarios world for the co-op harness."""
from ..common import (
    ESCAPE_KEY,
    HOME_CELL,
    INN,
)


def scenario_shared_wait_guest(ctx):
    """The guest asks for a wait; the host drives both menus and calendars across midnight."""
    ctx.shared_wait_roundtrip("client")

def scenario_shared_sleep_host(ctx):
    """The host sleeps in the inn; the guest waits, both calendars jump and the sleeper recovers health."""
    ctx.shared_wait_roundtrip("", sleeping=True)

def scenario_shared_sleep_guest(ctx):
    """The guest sleeps in the inn; the host represents the party's sleep and drives the countdown."""
    ctx.shared_wait_roundtrip("client", sleeping=True)

def scenario_guest_sleep_fires_host_script(ctx):
    """A guest wait grants no host rested bonus; a guest sleep runs the host's vanilla PlayerSleepQuest."""
    quest, script = 0xFC1A2, "PlayerSleepQuestScript"
    if not ctx.quest_running("", quest):
        raise ctx.failure("[host] PlayerSleepQuest must be running for the native sleep-listener fixture")
    housekeeping = ctx.script_var("", quest, script, "CHScript")
    if ctx.script_var("", housekeeping, "CompanionsHousekeepingScript", "PlayerHasBeastBlood"):
        raise ctx.failure("[host] rested-bonus fixture requires a player without beast blood")
    lover = ctx.script_var("", quest, script, "pDoomLoverAbility")
    before = set(ctx.player_record("")["spells"])
    if f"0:{lover:X}" in before:
        raise ctx.failure("[host] rested-bonus fixture requires a player without the Lover Stone ability")
    bonuses = [ctx.script_var("", quest, script, name) for name in ("Rested", "WellRested", "MarriageSleepAbility")]
    if not all(bonuses):
        raise ctx.failure("[host] PlayerSleepQuest has an empty rested-spell property")
    bonus_keys = {f"0:{spell:X}" for spell in bonuses}
    ctx.both_go(INN)
    bed_owner = ctx.player_command("", {"cmd": "form", "form": 0x5EDA7}).get("owner")
    try:
        ctx.console_on("", "0005EDA7.setownership 00000007")
        ctx.wait_for("both games allow the guest to use the bed",
                 lambda: all(ctx.player_command(name, {"cmd": "form", "form": 0x5EDA7}).get("owner") == 7
                             for name in ("", "client")), 5)
        for spell in bonuses:
            if f"0:{spell:X}" in before:
                ctx.console_on("", f"player.removespell {spell:08X}")
        ctx.wait_for("[host] has no previous rested bonus", lambda: not bonus_keys.intersection(ctx.player_record("")["spells"]), 5)

        ctx.begin_shared_wait("client", 1)
        ctx.wait_for("the guest's control wait completes", lambda: all(ctx.takes_input(name) for name in ("", "client")), 15)
        if bonus_keys.intersection(ctx.player_record("")["spells"]):
            raise ctx.failure("[host] a guest wait incorrectly ran the sleep-stop bonus handler")

        ctx.begin_shared_wait("client", 1, sleeping=True)
        ctx.wait_for("the guest's sleep completes", lambda: all(ctx.takes_input(name) for name in ("", "client")), 15)
        # These are the quest's scripted abilities, not native health regeneration or the bed's furniture spell.
        ctx.wait_for("[host] its vanilla sleep-stop script grants a new rested bonus",
                 lambda: bool(bonus_keys.intersection(ctx.player_record("")["spells"])), 10)
        ctx.wait_for("[host] PlayerSleepQuest finishes its event", lambda: not ctx.script_running("", script), 5)
    finally:
        for name in ("", "client"):
            if ctx.shared_wait_menu(name):
                ctx.tap_key(name, ESCAPE_KEY)
        ctx.wait_for("both shared rest menus release", lambda: all(ctx.takes_input(name) for name in ("", "client")), 10)
        current = set(ctx.player_record("")["spells"])
        for spell in bonuses:
            key = f"0:{spell:X}"
            if (key in current) != (key in before):
                action = "addspell" if key in before else "removespell"
                ctx.console_on("", f"player.{action} {spell:08X}")
        ctx.wait_for("[host] its original rested abilities are restored",
                 lambda: bonus_keys.intersection(ctx.player_record("")["spells"]) == bonus_keys.intersection(before), 5)
        if bed_owner is not None:
            ctx.console_on("", f"0005EDA7.setownership {bed_owner:08X}")
            ctx.wait_for("both games restore the bed's owner",
                     lambda: all(ctx.player_command(name, {"cmd": "form", "form": 0x5EDA7}).get("owner") == bed_owner
                                 for name in ("", "client")), 5)
        ctx.both_go(HOME_CELL)


