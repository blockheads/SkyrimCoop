"""One real keyboard carry in two independently loaded copies of the Sleeping Giant Inn."""
import math
import time

from . import pickup
from ..actions.input import aim_angles, key
from ..checks import carry
from ..checks.carry import carrying as carrying, moved as moved, shows_player as shows_player
from ..checks.gait import walks as walks
from ..checks.inventory import counts, ready
from ..errors import Inconclusive
from ..evidence import check, sample, until
from ..utilities import log

TANKARD = 0x00060185
INN = 0x000133C6


def run(ctx):
    """Walk and turn with a tankard. Another player's hold fails and their next tap takes it."""
    pickup.connect(ctx)
    guest = (ctx.game("guest").read_status() or {}).get("player_id")
    if type(guest) is not int or guest <= 1:
        raise Inconclusive(f"missing guest player number ({guest!r})")
    place_at_tankard(ctx)
    before = until(ctx, "one copy on each game and a loose tankard", lambda: both(ctx),
                   lambda rows: carry.loose(rows, guest), 10, setup=True)
    traffic = traffic_totals(ctx)
    press_at_tankard(ctx, "guest", 1.0)
    start = until(ctx, "guest holds the tankard", lambda: both(ctx),
                  lambda rows: carry.carrying_problems(rows, before, guest), 10)

    watch_walk(ctx, start)
    heading = (math.degrees(start["guest"]["yaw"]) + 16) % 360
    ctx.console_on("guest", f"player.setangle z {heading:.3f}")
    until(ctx, "host sees the same copy and tankard move", lambda: still_holding(ctx, start, before, guest),
          lambda rows: carry.pose(rows, guest) + carry.travel(start["host"], rows["host"]), 10)
    report_traffic(ctx, traffic)

    press_at_tankard(ctx, "host", 1.0)
    time.sleep(0.6)  # Keep the original delay before checking the refusal.
    until(ctx, "host hold refused without a pickup", lambda: still_holding(ctx, start, before, guest),
          lambda rows: carry.pose(rows, guest), 10)
    press_at_tankard(ctx, "host", 0.12)
    until(ctx, "fresh host tap clears both hands and credits only the host", lambda: both(ctx),
          lambda rows: carry.released(before, rows), 10)


def read(ctx, who):
    return ctx.player_command(who, {"cmd": "carry_status", "object": TANKARD})


def both(ctx):
    return {who: read(ctx, who) for who in pickup.PLAYERS}


def still_holding(ctx, start, before, guest):
    """The pose can catch up. A lost grip or replacement copy cannot recover on a later poll."""
    rows = both(ctx)
    problems = carry.uninterrupted(rows, before, guest, start)
    if problems:
        sample(ctx, "guest keeps the original grip and copy", rows, problems)
        raise ctx.failure("Carry interrupted: " + " | ".join(problems))
    return rows


def watch_walk(ctx, start):
    observer = start["host"]
    copy = check(ctx, "guest skeleton before walking", observer["copies"][0], carry.skeleton)
    # Keep the guest in view through the short backwards walk. Avoid counting the aim change.
    check(ctx, "host can see the tankard", observer, carry.aim_points, setup=True)
    yaw, pitch = aim_angles(observer["eye"], copy["root"], 45)
    ctx.console_on("host", f"player.setangle z {yaw:.3f}")
    ctx.console_on("host", f"player.setangle x {pitch:.3f}")
    ctx.player_command("host", {"cmd": "gait", "reset": True})
    key(ctx, "guest", "s", 0.42)

    def gait():
        actors = ctx.player_command("host", {"cmd": "gait"}).get("actors") or {}
        return dict(copy=copy, gait=actors.get(str(copy["form"])))

    until(ctx, "host sees the guest walking before the turn", gait, carry.walking, 2)


def press_at_tankard(ctx, who, duration):
    aim(ctx, who)
    key(ctx, who, "e", duration)


def aim(ctx, who):
    row = read(ctx, who)
    if type(row.get("first_person")) is not bool:
        raise Inconclusive(f"[{who}] camera mode unavailable")
    if not row["first_person"]:
        key(ctx, who, "f", 0.12)
        row = until(ctx, f"[{who}] first person", lambda: read(ctx, who),
                    lambda row: ready(row.get("first_person")), 4, setup=True)
    # The body's origin may lie on the tabletop. Try the same four heights before pressing E.
    for lift in (5, 0, 9, -3):
        check(ctx, f"[{who}] aim at tankard", row, carry.aim_points, setup=True)
        yaw, pitch = aim_angles(row["eye"], row["body"], lift)
        ctx.console_on(who, f"player.setangle z {yaw:.3f}")
        ctx.console_on(who, f"player.setangle x {pitch:.3f}")
        row = read(ctx, who)
        sample(ctx, f"[{who}] crosshair on {TANKARD:08X}", dict(lift=lift, target=row.get("target")))
        if row.get("target") == TANKARD:
            return
    raise Inconclusive(f"[{who}] could not aim at {TANKARD:08X}, last target {row.get('target')}")


def place_at_tankard(ctx):
    cells = {who: read(ctx, who).get("cell") for who in pickup.PLAYERS}
    check(ctx, "load both games with --cell RiverwoodSleepingGiantInn", cells,
          lambda row: counts(row, dict(host=INN, guest=INN)), setup=True)
    for who, x, y in (("host", -290, -232), ("guest", -340, -337)):
        ctx.console_on(who, f"player.setpos x {x}")
        ctx.console_on(who, f"player.setpos y {y}")


def traffic_totals(ctx):
    rows = {}
    for who in pickup.PLAYERS:
        status = ctx.player_command(who, {"cmd": "status"})
        rows[who] = dict(ms=status.get("heartbeat_ms"), sent=(status.get("line") or {}).get("sent"))
    return rows


def report_traffic(ctx, before):
    after = traffic_totals(ctx)
    check(ctx, "session traffic during carry", dict(before=before, after=after), carry.traffic)
    for who, initial in before.items():
        final = after[who]
        seconds = (final["ms"] - initial["ms"]) / 1000
        sent = final["sent"] - initial["sent"]
        if seconds > 0:
            log(f"[{who}] complete session traffic during carry {sent} bytes over {seconds:.3f}s ({sent / seconds:.0f} B/s)")
