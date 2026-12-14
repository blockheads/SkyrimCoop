"""Player chat commands in a fresh QASmoke visit."""
from . import pickup, population
from ..actions.dialogue import input_state
from ..actions.interface import _held, wait_chat
from ..actions.magic import reading
from ..checks import combat, dialogue, tools
from ..checks.population import players
from ..checks.tools import spawns as spawns
from ..common import ESCAPE_KEY, HOME_CELL, UP_KEY, WOLF
from ..errors import Inconclusive
from ..evidence import check, until
from ..utilities import log


def run(ctx):
    """Release W in chat, change time and weather, then spawn wolves as both players."""
    population.fresh(ctx, HOME_CELL)
    pickup.connect(ctx)
    rows = population.census(ctx, "both player copies ready before commands",
                             lambda h, g: players(h, g, 1, 2), timeout=15, setup=True)
    release_in_chat(ctx, "guest")
    before = {who: {a["form"] for a in row["actors"]} for who, row in rows.items()}
    set_time(ctx)
    command(ctx, "guest", "/weather rain")
    spawn(ctx, before, "host", "/spawn wolf 2", 2)
    owners = spawn(ctx, before, "guest", "/spawn wolf", 3)
    verify_wolves(ctx, owners)


def release_in_chat(ctx, who):
    """Let go of W in a draft. Closing chat must leave the player still and able to move."""
    start = ctx.player_rests(who)
    with _held(ctx, who, UP_KEY):
        until(ctx, f"[{who}] walking before Enter", lambda: ctx.my_position(who),
              lambda at: combat.moved(at, start, 5), 3, setup=True)
        ctx.open_chat(who)
    released = ctx.my_position(who)
    ctx.type_text(who, "wow")
    wait_chat(ctx, who, draft="wow")
    resting = ctx.player_rests(who, timeout=3)
    ctx.tap_key(who, ESCAPE_KEY)
    wait_chat(ctx, who, open=False)
    after = ctx.player_rests(who, timeout=3)
    check(ctx, f"[{who}] stopped and takes input after Escape",
          dict(released=released, resting=resting, after=after, input=input_state(ctx, who)), tools.stopped)
    log(f"[{who}] released W in chat at {released}, stopped at {resting} and stayed at {after} after Escape")


def command(ctx, who, text):
    name = ctx.player_record(who).get("name")
    if not isinstance(name, str):
        raise Inconclusive(f"[{who}] missing player name for {text}")
    expected = f"{name} used {text}."
    ctx.say(who, text)
    for viewer in pickup.PLAYERS:
        until(ctx, f"[{viewer}] one system line for {expected}",
              lambda viewer=viewer: dict(expected=expected, lines=ctx.system_chat(viewer)), tools.notice, 5)


def set_time(ctx):
    now = ctx.calendar("host").get("hour")
    if type(now) not in (int, float) or not 0 <= now < 24:
        raise Inconclusive(f"unreadable host hour {now!r}")
    hour = (int(now) + 1) % 24
    command(ctx, "host", f"/settime {hour} 30")
    until(ctx, "both clocks reach the host's chosen time",
          lambda: {who: ctx.calendar(who).get("hour") for who in pickup.PLAYERS},
          lambda pair: dialogue.hours(pair, hour + 0.5), 10)


def spawn(ctx, before, who, text, total):
    command(ctx, who, text)
    rows = population.census(ctx, f"{total} new NPCs, each with exactly one rendered guest copy",
                             lambda h, g: tools.spawn_problems(h, g, before, total))
    return tools.added(rows["host"]["actors"], before["host"])


def verify_wolves(ctx, owners):
    wolf = int(WOLF, 16)
    rows = []
    for actor in owners:
        row = dict(form=actor["form"], base=actor["base"])
        if actor["base"] != wolf:
            row["templates"] = reading(ctx, "host", "npc_templates", actor=actor["form"]).get("forms")
        rows.append(row)
    check(ctx, "all spawned actors are wolves", rows, lambda rows: tools.wolves(rows, wolf))
