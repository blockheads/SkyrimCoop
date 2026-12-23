"""Use Skyrim's rest menu and read the shared world."""
from ..checks import Missing, dialogue, world
from ..checks.story import expected
from .dialogue import input_state
from ..common import (
    ESCAPE_KEY, INSTANCE, MENU_ACCEPT_KEY, MENU_RIGHT_KEY, WAIT_KEY,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, until

BED = 0x5EDA7


def script_state(ctx, instance, ref, script):
    reply = ctx.game(instance).rpc({"cmd": "script_state", "object": ref, "script": script}) or {}
    if reply.get("ok") is not True or not isinstance(reply.get("state"), str):
        raise Inconclusive(f"[{instance or 'host'}] {script} on {ref:X}: {reply.get('error', 'no state')}")
    return reply["state"].lower()


def menu_hours(ctx, instance):
    game = ctx.game_state(instance)
    if not game:
        raise Inconclusive(f"[{instance or 'host'}] unavailable game status")
    # Time.cpp emits sleeping even when Scaleform cannot read the open menu's slider.
    hours = game.get("wait_hours")
    if ("sleeping" in game or "wait_hours" in game) and type(hours) not in (int, float):
        raise Inconclusive(f"[{instance or 'host'}] unreadable rest slider")
    return hours


def open_rest(ctx, instance, sleeping):
    until(ctx, f"[{instance or 'host'}] takes input", lambda: input_state(ctx, instance), dialogue.input_problems, 10,
          setup=True)
    if sleeping:
        ctx.place_before(instance, BED, 100)
        ctx.activate_on(instance, BED)
    else:
        ctx.tap_key(instance, WAIT_KEY)


def choose_hours(ctx, instance, hours, sleeping):
    open_rest(ctx, instance, sleeping)
    pick_hours(ctx, instance, hours)


def pick_hours(ctx, instance, hours):
    """On the open rest menu: move the slider to `hours` and confirm."""
    who = instance or "host"

    def slider():
        return {"hours": menu_hours(ctx, instance)}

    row = until(ctx, f"[{who}] chooses hours", slider, lambda r: world.slider(r["hours"]), 5)
    while (shown := row["hours"]) < hours:
        ctx.tap_key(instance, MENU_RIGHT_KEY)
        row = until(ctx, f"[{who}] the slider moves past {shown:g}", slider,
                    lambda r: world.slider(r["hours"], shown), 3)
    check(ctx, f"[{who}] confirm the duration", shown, lambda value: expected(value, hours, "hours"))
    ctx.tap_key(instance, MENU_ACCEPT_KEY)


def finish_rest(ctx, description, seconds):
    until(ctx, description, lambda: {who: input_state(ctx, game) for who, game in INSTANCE.items()},
          dialogue.input_both, seconds)


def dismiss_rest(ctx):
    for game in INSTANCE.values():
        with cleanup(ctx):
            if ctx.shared_wait_menu(game):
                ctx.tap_key(game, ESCAPE_KEY)


def calendars(ctx):
    return {who: ctx.calendar(game) for who, game in INSTANCE.items()}


class WorldActions:
    def in_memory(ctx, instance, form_id):
        response = ctx.game(instance).rpc({"cmd": "form", "form": form_id}) or {}
        if response.get("ok") is True:
            return True
        if response.get("ok") is False and response.get("error") == "no such form":
            return False
        raise Inconclusive(f"[{instance or 'host'}] unreadable form {form_id:X}: {response.get('error')}")

    def calendar(ctx, instance):
        return ctx.game_state(instance).get("time") or {}

    def wait_hours(ctx, instance, hours):
        """Open Wait with T, choose hours with D and confirm with E."""
        choose_hours(ctx, instance, hours, False)
        until(ctx, f"[{instance or 'host'}] has waited and the menu closed", lambda: input_state(ctx, instance),
              dialogue.input_problems, 10 + 2 * hours)

    def same_calendar(ctx, tolerance=1 / 1440):
        """Compare the date, whole days passed and GameDaysPassed (within a game minute)."""
        try:
            return not world.calendar_problems(calendars(ctx), tolerance)
        except Missing:
            return False

    def calendars(ctx, why):
        fields = ("days_passed", "raw_days", "day", "month", "year", "hour")
        return f"{why}: " + "; ".join(who + " " + ", ".join(f"{k} {row.get(k)}" for k in fields)
                                      for who, row in calendars(ctx).items())

    def shared_wait_menu(ctx, instance):
        return menu_hours(ctx, instance) is not None

    def begin_shared_wait(ctx, instance, hours, sleeping=False):
        """Confirm one native wait, then observe both menus before the first hour passes."""
        choose_hours(ctx, instance, hours, sleeping)
        until(ctx, "both games show the shared Wait menu",
              lambda: {who: ctx.shared_wait_menu(game) for who, game in INSTANCE.items()},
              lambda row: world.both(row, True), 5)
        for who, game in INSTANCE.items():
            def field(path, game=game):
                return ctx.menu_var(game, "Sleep/Wait Menu", "_root.SleepWaitMenu_mc." + path)
            check(ctx, f"[{who}] rest prompt", field("QuestionInstance.text"),
                  lambda text: world.question(text, sleeping))
            until(ctx, f"[{who}] its shared countdown starts", lambda: field("disableControls"),
                  world.countdown, 5)

    def clock_speed(ctx, instance):
        """How fast the game's clock runs (1 normal, a kill cam or Slow Time slows it)."""
        return (ctx.game(instance).read_status() or {}).get("clock_speed")
