"""Player chat commands in a fresh QASmoke visit."""
from . import pickup, population
from ..common import CREATED_ID, ESCAPE_KEY, HOME_CELL, UP_KEY, WOLF
from ..comparisons import distance
from ..utilities import log


def release_in_chat(ctx, who):
    """Start walking before opening chat. Letting go in the draft must stop the player."""
    start = ctx.player_rests(who)
    ctx.key(who, UP_KEY, True)
    try:
        ctx.wait_for(f"[{who}] walking before Enter", lambda: distance(start, ctx.my_position(who)) > 5, 3)
        ctx.open_chat(who)
    finally:
        ctx.key(who, UP_KEY, False)
    released = ctx.my_position(who)
    ctx.type_text(who, "wow")
    ctx.wait_for(f"[{who}] chat has the draft", lambda: ctx.chat(who)["draft"] == "wow", 5)
    resting = ctx.player_rests(who, timeout=3)
    ctx.tap_key(who, ESCAPE_KEY)
    ctx.wait_for(f"[{who}] chat closed", lambda: not ctx.chat(who)["open"], 5)
    after = ctx.player_rests(who, timeout=3)
    if distance(resting, after) > 5 or not ctx.takes_input(who):
        raise ctx.failure(f"[{who}] still moving or in a menu after Escape. At rest {resting}, now {after}")
    log(f"[{who}] released W in chat at {released}, stopped at {resting} and stayed at {after} after Escape")


def command(ctx, who, text):
    expected = f"{ctx.player_record(who)['name']} used {text}."
    ctx.say(who, text)
    for viewer in pickup.PLAYERS:
        ctx.wait_for(f"[{viewer}] one system line for {expected}",
                     lambda viewer=viewer: ctx.system_chat(viewer).count(expected) == 1, 5)


def spawns(host, guest, before, count):
    def added(rows, who):
        return [a for a in rows if a["form"] >= CREATED_ID and a["form"] not in before[who]]

    owners = added(host, "host")
    copies = added(guest, "guest")
    return (len(owners) == len(copies) == count
            and len({a["subject"] for a in owners}) == count
            and all(population.representative(host, guest, actor) in copies for actor in owners))


def run(ctx):
    """Both games see named time and weather commands and one shared wolf per requested spawn."""
    population.fresh(ctx, HOME_CELL)
    pickup.connect(ctx)
    rows = population.observe(ctx, "both player copies ready before commands",
                              lambda h, g: population.player_ready(h, 2) and population.player_ready(g, 1), timeout=15)
    release_in_chat(ctx, "guest")
    before = {who: {a["form"] for a in row["actors"]} for who, row in rows.items()}
    hour = (int(ctx.calendar("host")["hour"]) + 1) % 24
    command(ctx, "host", f"/settime {hour} 30")
    ctx.wait_for("both clocks reach the host's chosen time",
                 lambda: all(abs(ctx.calendar(who)["hour"] - (hour + 0.5)) < 0.1 for who in pickup.PLAYERS), 10)
    command(ctx, "guest", "/weather rain")

    for who, text, total in (("host", "/spawn wolf 2", 2), ("guest", "/spawn wolf", 3)):
        command(ctx, who, text)
        rows = population.observe(ctx, f"{total} new NPCs, each with exactly one rendered guest copy",
                                  lambda h, g, total=total: spawns(h, g, before, total))
    for actor in rows["host"]["actors"]:
        if actor["form"] in before["host"] or actor["form"] < CREATED_ID or actor["base"] == int(WOLF, 16):
            continue
        templates = ctx.player_command("host", {"cmd": "npc_templates", "actor": actor["form"]})
        if not any(row["id"] in (0xB83C2, int(WOLF, 16)) for row in templates["forms"]):
            raise ctx.failure(f"Unexpected /spawn wolf result {actor['form']:08X}: {templates}")
