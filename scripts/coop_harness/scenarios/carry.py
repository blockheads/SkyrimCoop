"""One real keyboard carry in two independently loaded copies of the Sleeping Giant Inn."""
import math
import time

from . import pickup
from ..utilities import log

TANKARD = 0x00060185
INN = 0x000133C6


def aim_angles(eye, body, lift):
    x, y, z = (b - a for a, b in zip(eye, body))
    return math.degrees(math.atan2(x, y)) % 360, -math.degrees(math.atan2(z + lift, math.hypot(x, y)))


def shows_player(row, owner, number):
    if len(row.get("copies", [])) != 1:
        return False
    copy = row["copies"][0]
    return (copy.get("player") == number and copy.get("ready") is True and copy.get("root") is not None
            and all(copy.get(field) is True for field in ("looks", "outfit", "hands", "state", "process"))
            and math.dist(copy["position"], owner["position"]) < 8
            and math.dist(copy["root"], owner["position"]) < 12
            and abs(math.remainder(copy["yaw"] - owner["yaw"], math.tau)) < 0.1)


def carrying(rows, before, guest):
    host, owner = rows["host"], rows["guest"]
    return (host.get("held") is False and owner.get("held") is True
            and all(row.get("holder") == guest and row.get("present") is True and row.get("body")
                    and row.get("carried_base") == before[who]["carried_base"] == row.get("expected_base")
                    for who, row in rows.items())
            and math.dist(host["body"], owner["body"]) < 10
            and shows_player(host, owner, guest))


def moved(start, end):
    first, last = start["copies"][0], end["copies"][0]
    return (first["registration"] == last["registration"] and first["form"] == last["form"]
            and math.dist(first["root"], last["root"]) > 20
            and math.dist(start["body"], end["body"]) > 20
            and abs(math.remainder(first["yaw"] - last["yaw"], math.tau)) > 0.12)


def walks(copy, gait):
    """Measure the same rendered skeleton, before the scripted turn can move either foot."""
    return (all(gait.get(k) == copy[k] for k in ("registration", "model", "graph"))
            and gait.get("frames", 0) >= 5 and gait.get("travelled", 0) >= 40
            and gait.get("feet", 0) >= 0.35 * gait["travelled"]
            and gait.get("played_tick", 0) > gait.get("first_tick", 0) > 0)


def watch_walk(ctx, start):
    observer = start["host"]
    copy = observer["copies"][0]
    # Keep the guest in view through the short backwards walk. Avoid counting the aim change.
    eye = observer["eye"]
    yaw, pitch = aim_angles(eye, copy["root"], 45)
    ctx.console_on("host", f"player.setangle z {yaw:.3f}")
    ctx.console_on("host", f"player.setangle x {pitch:.3f}")
    ctx.player_command("host", {"cmd": "gait", "reset": True})
    key(ctx, "guest", "s", 0.42)
    gait = {}

    def animated():
        nonlocal gait
        gait = ctx.player_command("host", {"cmd": "gait"})["actors"].get(str(copy["form"]), {})
        return walks(copy, gait)

    ctx.wait_for("host sees the guest walking before the turn", animated, 2,
                 explain=lambda: f"guest copy {copy}, gait {gait}")
    log(f"[host] guest gait before turn {gait}")


def key(ctx, who, button, seconds):
    # XTEST on this game's own display. The normal input handler sees the hold and its release.
    # A usable crosshair can appear before the arrival fade stops swallowing input.
    ctx.wait_for(f"[{who}] the game takes input", lambda: ctx.takes_input(who), 10)
    log(f"[{who}] {button} down for {seconds:.2f}s")
    start = time.monotonic()
    ctx.hold_key(who, button, seconds)
    log(f"[{who}] {button} up after {time.monotonic() - start:.3f}s")


def read(ctx, who):
    return ctx.player_command(who, {"cmd": "carry_status", "object": TANKARD})


def aim(ctx, who):
    row = read(ctx, who)
    if not row.get("first_person"):
        key(ctx, who, "f", 0.12)
        ctx.wait_for(f"[{who}] first person", lambda: read(ctx, who).get("first_person"), 4)
    # Havok reports the body's origin. Aim up the side of the mug if its origin is on the tabletop.
    for lift in (5, 0, 9, -3):
        row = read(ctx, who)
        if not row.get("body") or not row.get("eye"):
            break
        yaw, pitch = aim_angles(row["eye"], row["body"], lift)
        ctx.console_on(who, f"player.setangle z {yaw:.3f}")
        ctx.console_on(who, f"player.setangle x {pitch:.3f}")
        row = read(ctx, who)
        if row.get("target") == TANKARD:
            log(f"[{who}] crosshair on {TANKARD:08X} at {row['body']}")
            return
    raise ctx.failure(f"[{who}] could not aim at {TANKARD:08X}: {row}")


def run(ctx):
    """Walk and turn with a tankard. Another player's hold fails and their next tap takes it."""
    pickup.connect(ctx)
    guest = ctx.game("guest").read_status()["player_id"]

    def observe(label, predicate):
        rows = {}

        def check():
            for who in pickup.PLAYERS:
                rows[who] = read(ctx, who)
            return predicate(rows)

        ctx.wait_for(label, check, 10, explain=lambda: f"last observations {rows}")
        log(f"{label}: {rows}")
        return rows

    for who, x, y in (("host", -290, -232), ("guest", -340, -337)):
        if read(ctx, who).get("cell") != INN:
            raise ctx.failure("Load both games with --cell RiverwoodSleepingGiantInn")
        ctx.console_on(who, f"player.setpos x {x}")
        ctx.console_on(who, f"player.setpos y {y}")

    before = observe("one copy on each game and a loose tankard",
                     lambda r: pickup.available(r, 1) and all(row.get("body") for row in r.values())
                     and shows_player(r["host"], r["guest"], guest) and shows_player(r["guest"], r["host"], 1))
    traffic = {who: ctx.player_command(who, {"cmd": "status"}) for who in pickup.PLAYERS}
    aim(ctx, "guest")
    key(ctx, "guest", "e", 1.0)
    start = observe("guest holds the tankard", lambda r: carrying(r, before, guest))
    watch_walk(ctx, start)
    heading = (math.degrees(start["guest"]["yaw"]) + 16) % 360
    ctx.console_on("guest", f"player.setangle z {heading:.3f}")
    observe("host sees the same copy and tankard move",
            lambda r: carrying(r, before, guest) and moved(start["host"], r["host"]))

    for who, initial in traffic.items():
        final = ctx.player_command(who, {"cmd": "status"})
        seconds = (final["heartbeat_ms"] - initial["heartbeat_ms"]) / 1000
        sent = final["line"]["sent"] - initial["line"]["sent"]
        if seconds > 0:
            log(f"[{who}] complete session traffic during carry {sent} bytes over {seconds:.3f}s ({sent / seconds:.0f} B/s)")

    aim(ctx, "host")
    key(ctx, "host", "e", 1.0)
    time.sleep(0.6)
    observe("host hold refused without a pickup", lambda r: carrying(r, before, guest))
    aim(ctx, "host")
    key(ctx, "host", "e", 0.12)
    observe("fresh host tap clears both hands and credits only the host",
            lambda r: pickup.taken(before, r, "host", 1) and all(row.get("holder") == 0 for row in r.values()))
