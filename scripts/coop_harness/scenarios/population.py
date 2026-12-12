"""Placed and created actors in two fresh games at the Sleeping Giant Inn."""
import math

from . import pickup
from ..common import CREATED_ID, INN
from ..utilities import log

ORGNAR = 0x13486
CHICKEN = 0xFA6D9  # Also used by scenario_guest_joins_elsewhere in join.py.


def one(actors, field, value):
    found = [actor for actor in actors if actor[field] == value]
    return found[0] if len(found) == 1 else None


def rendered(actor, mode):
    return (actor and actor["mode"] == mode and actor["model"] and actor["root"] is not None
            and not actor["dead"])


def representative(host, guest, owner):
    if (not rendered(owner, "local") or not owner["base"] or not owner["subject"]
            or one(host, "subject", owner["subject"]) != owner):
        return None
    copy = one(guest, "subject", owner["subject"])
    if (rendered(copy, "copy") and copy["ready"] and copy["registration"] and copy["base"] == owner["base"]
            and one(guest, "form", copy["form"]) == copy
            and math.dist(copy["position"], owner["position"]) < 8
            and math.dist(copy["root"], owner["root"]) < 12):
        return copy


def inn(host, guest, guest_only):
    """Keep the guest's original chicken hidden even after the host creates one of the same base."""
    hidden = one(guest, "form", guest_only)
    if (not hidden or hidden["base"] != CHICKEN or hidden["mode"] != "hidden" or hidden["subject"]
            or hidden["model"] or hidden["root"] is not None):
        return None
    chicken = one(host, "base", CHICKEN)
    bird = representative(host, guest, chicken)
    visible = [a for a in guest if a["base"] == CHICKEN and (a["model"] or a["mode"] == "copy")]
    if not bird or visible != [bird] or min(chicken["form"], bird["form"]) < CREATED_ID:
        return None
    owner = one(host, "form", ORGNAR)
    copy = representative(host, guest, owner)
    if (copy and copy["form"] == ORGNAR and copy["graph_tick"] > 0 and copy["sit"] == owner["sit"]
            and abs(math.remainder(copy["yaw"] - owner["yaw"], math.tau)) < 0.1
            and all(one(actors, "base", owner["base"]) for actors in (host, guest))):
        return copy


def playing(first, copy, seconds=0):
    return (copy and copy["subject"] == first["subject"] and copy["registration"] == first["registration"]
            and copy["graph_tick"] > first["graph_tick"] + seconds * 1000)


def moved(first, copy, target):
    return (playing(first, copy) and abs(copy["position"][0] - target) < 8
            and copy["root"][0] - first["root"][0] > 64)


def run(ctx):
    """Orgnar moves on the guest's original reference. Only the host's chicken appears on both games."""
    for who in pickup.PLAYERS:
        status = ctx.player_command(who, {"cmd": "status"})
        if (status["session"]["state"] != "idle" or not status["session"]["world_ready"]
                or status["boot"]["command"].lower() != f"coc {INN}".lower()):
            raise ctx.failure(f"[{who}] start fresh games with duo --load-only --keep-running --cell {INN}")

    last = {}

    def observe(label, check):
        def sample():
            for who in pickup.PLAYERS:
                last[who] = ctx.player_command(who, {"cmd": "population"})
            return check(last["host"]["actors"], last["guest"]["actors"])

        result = ctx.wait_for(label, sample, 9, explain=lambda: f"last populations {last}")
        for who, row in last.items():
            actors = [a for a in row["actors"] if a["form"] == ORGNAR or a["base"] == CHICKEN]
            log(f"[{who}] {len(row['actors'])} actors, {row['pending_clips']} pending clips, {actors}")
        return result

    def before_join(host, guest):
        bird = one(guest, "base", CHICKEN)
        if (rendered(bird, "local") and bird["form"] >= CREATED_ID and not any(a["base"] == CHICKEN for a in host)
                and all(rendered(one(rows, "form", ORGNAR), "local") for rows in (host, guest))):
            return bird["form"]

    ctx.console_on("guest", f"player.placeatme {CHICKEN:08X} 1")
    guest_only = observe("both games have Orgnar and only the guest has a chicken", before_join)
    pickup.connect(ctx)
    ctx.console_on("host", f"player.placeatme {CHICKEN:08X} 1")
    first = observe("one placed innkeeper, one hidden chicken and one created copy",
                    lambda h, g: inn(h, g, guest_only))
    traffic = {who: ctx.player_command(who, {"cmd": "status"}) for who in pickup.PLAYERS}
    target = round(one(last["host"]["actors"], "form", ORGNAR)["position"][0]) + 96
    ctx.console_on("host", f"{ORGNAR:X}.setpos x {target}")
    observe(f"the same guest model follows Orgnar to x={target} and plays his graph",
            lambda h, g: moved(first, inn(h, g, guest_only), target))

    # Playback ticks are milliseconds on the host's clock.
    for seconds in (5, 10, 15):
        observe(f"Orgnar's graph advances {seconds}s with both chickens accounted for",
                lambda h, g, seconds=seconds: playing(first, inn(h, g, guest_only), seconds))
        for who, start in traffic.items():
            end = ctx.player_command(who, {"cmd": "status"})
            elapsed = (end["heartbeat_ms"] - start["heartbeat_ms"]) / 1000
            sent = end["line"]["sent"] - start["line"]["sent"]
            if elapsed > 0:
                log(f"[{who}] session sent {sent} bytes over {elapsed:.3f}s ({sent / elapsed:.0f} B/s)")
            traffic[who] = end
