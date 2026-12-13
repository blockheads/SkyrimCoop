"""One real guest swing against a host wolf in two fresh QASmoke games."""
import math
import time
from contextlib import ExitStack

from . import arrival, carry, native_save, pickup, population
from ..common import (
    BLOW_TOLERANCE, CREATED_ID, HOME_CELL, IRON_SWORD, KILL_MOVE_APART, KILL_MOVE_BLOW_WINDOW,
    KILL_MOVE_DEATHS_APART, KILL_MOVE_DROP, KILL_MOVE_LAG,
    MELEE_GAP, WEAPON_DRAWN, WEAPON_SHEATHED, WOLF,
)
from ..utilities import log


HALL = 0x32AE7
WOLF_SPOT = (700, 2048, 6978)  # Clear floor, facing west along the hall.
PLAYERS = pickup.PLAYERS


def status(ctx, who, op, **subjects):
    return ctx.player_command(who, {"cmd": "pair_status", "op": op, **subjects})


def observe(ctx, label, predicate, timeout=5, **subjects):
    last = {}

    def sample():
        for who in PLAYERS:
            last[who] = status(ctx, who, "inspect" if subjects else "read", **subjects)
        return all(row["ready"] for row in last.values()) and predicate(last)

    ctx.wait_for(label, sample, timeout, explain=lambda: f"last observations {last}")
    return last


def place(ctx, who, ref, spot, heading):
    for axis, value in zip("xyz", spot):
        ctx.console_on(who, f"{ref}.setpos {axis} {value}")
    ctx.console_on(who, f"{ref}.setangle z {heading}")


def spawn(ctx):
    def actors():
        return ctx.player_command("host", {"cmd": "population"})["actors"]

    previous = {a["form"] for a in actors()}
    ctx.console_on("host", f"player.placeatme {WOLF} 1")

    def created():
        fresh = [a for a in actors() if a["form"] >= CREATED_ID and a["form"] not in previous]
        wolf = population.one(fresh, "base", int(WOLF, 16))
        return population.rendered(wolf, "local") and wolf["form"]

    form = ctx.wait_for("[host] one new local wolf", created, 10)
    ref = f"{form:08X}"
    ctx.console_on("host", f"{ref}.setrestrained 1")
    place(ctx, "host", ref, WOLF_SPOT, 270)

    def copied(host, guest):
        owner = population.one(host, "form", form)
        copy = population.representative(host, guest, owner)
        return population.follows(owner, copy)

    rows = population.observe(ctx, "guest sees the host wolf on the hall floor", copied)
    owner = population.one(rows["host"]["actors"], "form", form)
    copy = population.one(rows["guest"]["actors"], "subject", owner["subject"])
    return owner, copy


def clear(actor):
    return not any(actor[field] for field in ("pair", "flag", "synced", "queued", "clip_death"))


def staged(rows):
    for row in rows.values():
        lead, wolf = row["attacker"], row["victim"]
        if (row["blocked"] or not wolf["process"] or not 0 < wolf["health"] < 5
                or lead["weapon"] != IRON_SWORD or lead["equipping"] or lead["attacking"]):
            return False
        if any(actor["dead"] or not clear(actor) or actor["cell"] != HALL for actor in (lead, wolf)):
            return False
        if abs(math.dist(lead["position"], wolf["position"]) - MELEE_GAP) > 8:
            return False
    for part in ("attacker", "victim"):
        if math.dist(rows["host"][part]["position"], rows["guest"][part]["position"]) > 8:
            return False
    local = rows["guest"]["attacker"]
    return (rows["host"]["victim"]["restrained"] and local["ground"]
            and local["weapon_state"] == WEAPON_DRAWN)


def eligible(rows):
    guest = rows["guest"]
    return (staged(rows) and guest.get("should_attack_kill")
            and guest.get("attack_target") == guest["victim"]["form"])


def prepare(ctx, attacker):
    # Stand the observer clear of the swing. Use the real player controller for the weapon draw.
    place(ctx, "host", "player", (400, 1980, 6978), 77)
    owner, copy = spawn(ctx)
    # Restraint does not undo the movement already in progress when Skyrim spawns the wolf.
    ctx.wait_for("guest has control after arrival", lambda: ctx.takes_input("guest"), 10)
    ctx.place_before("guest", copy["form"], MELEE_GAP, bearing=270)
    subjects = dict(attacker=attacker, victim=owner["subject"])
    ctx.console_on("guest", f"player.additem {IRON_SWORD:08X} 1")
    ctx.console_on("guest", f"player.equipitem {IRON_SWORD:08X}")

    def equipped(rows):
        lead = rows["guest"]["attacker"]
        return (lead["weapon"] == IRON_SWORD and lead["ground"] and not lead["equipping"]
                and lead["weapon_state"] in (WEAPON_SHEATHED, WEAPON_DRAWN))

    rows = observe(ctx, "both lives published and the sword equipped", equipped, 10, **subjects)
    if rows["guest"]["attacker"]["weapon_state"] == WEAPON_SHEATHED:
        ctx.key_on("guest", "r")
    rows = observe(ctx, "guest draws the sword", lambda r: equipped(r)
                   and r["guest"]["attacker"]["weapon_state"] == WEAPON_DRAWN, **subjects)
    wolf = rows["host"]["victim"]
    if (wolf["form"] != owner["form"] or rows["guest"]["victim"]["form"] != copy["form"]
            or rows["guest"]["attacker"]["form"] != 0x14 or wolf["health"] <= 3 or wolf["dead"]):
        raise ctx.failure(f"unexpected actors before staging the blow {rows}")
    ctx.console_on("host", f"{wolf['form']:08X}.damageav health {wolf['health'] - 3:.0f}")
    ready = observe(ctx, "active restrained wolf at 3 HP picked by the guest's killing swing",
                    eligible, **subjects)
    return subjects, ready


def same_actors(before, after):
    identity = ("form", "life", "registration", "model", "graph")
    for who in PLAYERS:
        old, new = before[who], after[who]
        if any(old[key] != new[key] for key in ("world", "cell", "local")):
            return False
        for part in ("attacker", "victim"):
            actor = new[part]
            if (actor["life"] != after["host"][part]["life"]
                    or any(not actor[k] or actor[k] != old[part][k] for k in identity)):
                return False
    return True


def started(rows):
    return all(row["watch"]["instance"] and row["watch"]["start_us"] for row in rows.values())


def finished(rows):
    return (rows["guest"]["watch"]["kill_actor"]
            and all(row["watch"]["deaths"] and row["victim"]["dead"] for row in rows.values()))


def restored(before, rows):
    for who, row in rows.items():
        watch = row["watch"]
        if (not watch["exit_us"] or not watch["settled"] or not watch["host_rest"]
                or not row["victim"]["lying"] or row["blocked"] or row["attacker"]["dead"]
                or not clear(row["attacker"]) or not clear(row["victim"]) or row["victim"]["deferred"]
                or row["attacker"]["deferred"] != before[who]["attacker"]["deferred"]
                or any(row[key] != before[who][key] for key in ("controls", "camera", "target"))):
            return False
    return math.dist(*(rows[who]["victim"]["position"] for who in PLAYERS)) <= KILL_MOVE_APART


def problem(before, rows):
    """The two engines have independent form, registration and native instance numbers."""
    if not same_actors(before, rows):
        return "world or participant changed"
    if not started(rows):
        return "missing shared native pair"
    host, guest = (rows[who]["watch"] for who in PLAYERS)
    if any(not guest[key] or host[key] != guest[key] for key in ("action", "idle")):
        return "different paired action or idle"
    for who, row in rows.items():
        w = row["watch"]
        if not w["guest_fall"]:
            return f"[{who}] never observed guest authority over the fall"
        for key in ("accepted", "delivered", "cancelled", "awards"):
            expected = int(who == "guest" and key != "cancelled")
            count = w[key] - before[who]["watch"][key]
            if count != expected:
                return f"[{who}] {key} changed by {count}, expected {expected}"
        if w["replaced"] or w["observer_paired"] or not 0 < w["start_us"] < w["exit_us"]:
            return f"[{who}] wrong pair, observer or exit"
        if (w["dying"] != 1 or w["deaths"] != 1 or w["other_death_events"] or not row["victim"]["dead"]
                or not w["start_us"] <= w["dying_us"] <= w["death_us"]):
            return f"[{who}] expected only the watched wolf to die once"
        expected = row["attacker"]["form"] if who == "host" else 0
        if w["killer"] != expected:
            return f"[{who}] native killer {w['killer']:08X}, expected {expected:08X}"
    # This wolf sends KillActor before PairEnd. Host playback may be overtaken by the guest's blow.
    blow = guest["kill_actor_us"]
    if guest["kill_actor"] != 1 or not guest["start_us"] <= blow <= guest["exit_us"]:
        return "expected a single KillActor inside the guest pair"
    if guest["kill_end_us"] and guest["kill_end_us"] < blow:
        return "guest wolf ended its clip before the blow"
    if min(guest["dying_us"], host["dying_us"]) < blow:
        return "wolf died before the guest's blow"
    if abs(host["start_us"] - guest["start_us"]) > KILL_MOVE_LAG * 1e6:
        return "pair starts too far apart"
    if max(host["dying_us"], guest["dying_us"]) - blow > KILL_MOVE_DROP * 1e6:
        return "wolf stood after final contact"
    if abs(host["dying_us"] - guest["dying_us"]) > KILL_MOVE_DEATHS_APART * 1e6:
        return "deaths too far apart"
    if abs((host["dying_us"] - host["start_us"]) - (blow - guest["start_us"])) > BLOW_TOLERANCE * 1e6:
        return "different pace to the blow"
    if not restored(before, rows):
        return "pair jobs, controls, camera or body placement did not settle"


def swing(ctx):
    # One short press like key_on. Waiting for the pair with the button held risks a power attack.
    try:
        ctx.mouse_on("guest", "mousedown")
        time.sleep(0.1)
    finally:
        ctx.mouse_on("guest", "mouseup")


def walk_away(ctx, clean):
    origin = clean["guest"]["position"]
    copy = clean["host"]["attacker"]
    ctx.player_command("host", {"cmd": "gait", "reset": True})
    ctx.hold_key("guest", "s", 0.6)
    gait = {}

    def walked():
        nonlocal gait
        gait = ctx.player_command("host", {"cmd": "gait"})["actors"].get(str(copy["form"]), {})
        guest = status(ctx, "guest", "read")
        return math.dist(origin[:2], guest["position"][:2]) > 20 and carry.walks(copy, gait)

    ctx.wait_for("guest walks away and host sees the same copy animate again", walked, 3,
                 explain=lambda: f"guest copy {copy}, gait {gait}")


def run(ctx):
    """The guest's normal attack pairs both games, kills only the host wolf and returns control."""
    population.fresh(ctx, HOME_CELL)
    pickup.connect(ctx)
    arrival.healthy(ctx)
    world = native_save.shared_world({who: ctx.player_command(who, {"cmd": "status"}) for who in PLAYERS})
    games = {who: status(ctx, who, "check") for who in PLAYERS}
    if (not world or any(row["world"] != world or row["cell"] != HALL for row in games.values())
            or games["guest"]["local"] == games["host"]["local"]):
        raise ctx.failure(f"expected both players installed in one QASmoke session {games}")

    with ExitStack() as cleanup:
        # Skyrim ignores KillMoveRandom. /killmove would override the fatal-hit and last-hostile checks.
        subjects, ready = prepare(ctx, games["guest"]["local"])
        before = {}
        for who in PLAYERS:
            cleanup.callback(status, ctx, who, "stop")
            before[who] = status(ctx, who, "arm", **subjects)
        if not same_actors(ready, before) or not eligible(before):
            raise ctx.failure(f"participants changed before input {before}")
        log(f"Guest swing {subjects}, host and guest native actors {before}")
        swing(ctx)
        observe(ctx, "both games enter one shared native instance each", started, 3)
        observe(ctx, "guest wolf receives KillActor", lambda r: r["guest"]["watch"]["kill_actor"],
                KILL_MOVE_BLOW_WINDOW)
        observe(ctx, "final native death on both games", finished, 10)
        clean = observe(ctx, "pair settled, controls restored and the host took the resting body", lambda r: restored(before, r), 10)

        # Keep both listeners active through the next inputs so a second delayed death is visible.
        if error := problem(before, clean):
            raise ctx.failure(f"{error} after the kill {clean}")
        walk_away(ctx, clean)
        lead = status(ctx, "guest", "read")["attacker"]
        if lead["weapon"] != IRON_SWORD or lead["weapon_state"] != WEAPON_DRAWN or lead["equipping"]:
            raise ctx.failure(f"expected drawn sword before sheathing {lead}")
        ctx.key_on("guest", "r")
        end = observe(ctx, "guest can sheathe the sword",
                      lambda r: r["guest"]["attacker"]["weapon_state"] == WEAPON_SHEATHED
                      and not r["guest"]["attacker"]["equipping"] and restored(before, r))
        for who in PLAYERS:
            log(f"[{who}] native pair {end[who]['watch']}")
        if error := problem(before, end):
            raise ctx.failure(f"{error} at end of native pair {end}")
