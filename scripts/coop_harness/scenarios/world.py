"""Shared rest and the host's vanilla PlayerSleepQuest."""
from ..actions.story import script_frames
from ..actions.world import across_midnight, dismiss_rest, finish_rest, original_owner, set_owner
from ..checks import world
from ..checks.story import expected
from ..common import HOME_CELL, INN
from ..errors import Inconclusive, cleanup
from ..evidence import check, until

SLEEP_QUEST, SCRIPT = 0xFC1A2, "PlayerSleepQuestScript"


def scenario_shared_wait_guest(ctx):
    """The guest asks for a wait. Both menus and calendars cross midnight."""
    ctx.shared_wait_roundtrip("client")


def scenario_shared_sleep_host(ctx):
    """The host uses the inn bed and both players sleep across midnight."""
    ctx.shared_wait_roundtrip("", sleeping=True)


def sleep_fixture(ctx):
    check(ctx, "PlayerSleepQuest running", ctx.quest_running("", SLEEP_QUEST),
          lambda running: expected(running, True, "quest running"), setup=True)
    housekeeping = ctx.script_var("", SLEEP_QUEST, SCRIPT, "CHScript")
    if not housekeeping:
        raise Inconclusive("PlayerSleepQuest has no Companions housekeeping script")
    beast = ctx.script_var("", housekeeping, "CompanionsHousekeepingScript", "PlayerHasBeastBlood")
    lover = ctx.script_var("", SLEEP_QUEST, SCRIPT, "pDoomLoverAbility")
    spells = ctx.player_record("").get("spells")
    bonuses = [ctx.script_var("", SLEEP_QUEST, SCRIPT, name)
               for name in ("Rested", "WellRested", "MarriageSleepAbility")]
    check(ctx, "host qualifies for a rested bonus", dict(beast=beast, lover=lover, spells=spells, bonuses=bonuses),
          world.sleep_fixture, setup=True)
    return {f"0:{spell:X}": spell for spell in bonuses}, set(spells)


def current_bonuses(ctx, bonuses):
    spells = ctx.player_record("").get("spells")
    if not isinstance(spells, list):
        raise Inconclusive("missing host spell list")
    return sorted(bonuses.keys() & set(spells))


def restore_bonuses(ctx, bonuses, before):
    current = current_bonuses(ctx, bonuses)
    for key, spell in bonuses.items():
        if (key in current) != (key in before):
            action = "addspell" if key in before else "removespell"
            ctx.console_on("", f"player.{action} {spell:08X}")
    until(ctx, "host's original rested abilities are restored", lambda: current_bonuses(ctx, bonuses),
          lambda row: world.rested_spells(row, bonuses.keys() & before), 5)


def scenario_guest_sleep_fires_host_script(ctx):
    """A control wait grants no ability. Sleeping across midnight runs the host's sleep-stop script."""
    bonuses, before = sleep_fixture(ctx)
    ctx.both_go(INN)
    owner = None
    try:
        owner = original_owner(ctx)
        set_owner(ctx, 7, setup=True)
        for key, spell in bonuses.items():
            if key in before:
                ctx.console_on("", f"player.removespell {spell:08X}")
        until(ctx, "host has no previous rested bonus", lambda: current_bonuses(ctx, bonuses),
              lambda row: world.rested_spells(row, []), 5, setup=True)

        ctx.begin_shared_wait("client", 1)
        finish_rest(ctx, "the guest's control wait completes", 15)
        check(ctx, "guest wait grants no rested bonus", current_bonuses(ctx, bonuses),
              lambda row: world.rested_spells(row, []))

        across_midnight(ctx, "client", sleeping=True)
        until(ctx, "host's sleep-stop script grants a new rested bonus",
              lambda: current_bonuses(ctx, bonuses), world.rested_spells, 10)
        until(ctx, "host PlayerSleepQuest finishes its event",
              lambda: script_frames(ctx, SCRIPT + "."),
              lambda frames: expected(frames, [], "sleep event frames"), 5)
    finally:
        dismiss_rest(ctx)
        with cleanup(ctx):
            finish_rest(ctx, "both shared rest menus release", 10)
        with cleanup(ctx):
            restore_bonuses(ctx, bonuses, before)
        with cleanup(ctx):
            if owner is not None:
                set_owner(ctx, owner)
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)
