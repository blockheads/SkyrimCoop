"""Drop a guest-held tankard on both games using the normal keyboard handler."""
import math
import subprocess
import time

from . import carry, pickup
from ..utilities import log


def released(rows, writer):
    tracks = [rows[who].get("physics", {}) for who in pickup.PLAYERS]
    return (pickup.available(rows, 1)
            and all(rows[who].get("holder") == 0 for who in pickup.PLAYERS)
            and all(t.get("writer") == writer and t.get("rest") is False for t in tracks)
            and tracks[0].get("action") and tracks[0]["action"] == tracks[1].get("action"))


def resting(rows, flight, high):
    host, guest = (rows[who] for who in pickup.PLAYERS)
    # Once its own body sleeps at the accepted pose, the host can discard the
    # track. The guest still has the reliable rest issued by that host.
    track = guest.get("physics", {})
    if (not pickup.available(rows, 1) or not track.get("rest") or track.get("writer") != 1
            or track.get("action", 0) <= flight or host.get("physics", track) != track):
        return False
    for row in (host, guest):
        if (row.get("holder") != 0 or not row.get("body") or not row.get("rotation")
                or row.get("speed", math.inf) >= 2 or row.get("turn_speed", math.inf) >= 0.1
                or high - row["body"][2] < 10):
            return False
    dot = sum(a * b for a, b in zip(host["rotation"], guest["rotation"]))
    return math.dist(host["body"], guest["body"]) <= 2 and abs(dot) >= math.cos(0.05 / 2)


def run(ctx):
    """Use fresh RiverwoodSleepingGiantInn games. Hold E through the lift, then release it once."""
    pickup.connect(ctx)
    player = ctx.game("guest").read_status()["player_id"]
    rows = {}

    def read():
        rows.update({who: carry.read(ctx, who) for who in pickup.PLAYERS})
        return rows

    def wait(reason, predicate, seconds=10):
        ctx.wait_for(reason, lambda: predicate(read()), seconds, explain=lambda: f"last observations {rows}")
        log(f"{reason} {rows}")

    for who, x, y in (("host", -290, -232), ("guest", -340, -337)):
        if carry.read(ctx, who).get("cell") != carry.INN:
            raise ctx.failure("Load both games with --cell RiverwoodSleepingGiantInn")
        ctx.console_on(who, f"player.setpos x {x}")
        ctx.console_on(who, f"player.setpos y {y}")
    wait("Both games see the same loose tankard", lambda r: pickup.available(r, 1)
         and all(row.get("body") for row in r.values()))
    before = dict(rows)
    ctx.wait_for("guest takes input before the lift", lambda: ctx.takes_input("guest"), 10)
    carry.aim(ctx, "guest")
    env, window = ctx.game_window("guest")
    subprocess.run(["xdotool", "windowfocus", window], env=env, check=True)
    try:
        subprocess.run(["xdotool", "keydown", "e"], env=env, check=True)
        wait("Guest holds the tankard", lambda r: carry.carrying(r, before, player))
        # A sudden turn can break the grip. Share the lift deadline with the two-game readback.
        deadline = time.monotonic() + 10
        action = ctx.act_start("guest", {
            "name": "lift the tankard", "turn": {"pitch": -24, "rate": 30},
            "keep": [{"holding": carry.TANKARD}], "until": ["aimed"], "seconds": 10,
        })
        outcome = ctx.act_finish("guest", action, max(0, deadline - time.monotonic()))
        if outcome["status"] != "done":
            raise ctx.failure(f"Guest tankard lift failed {outcome}")
        wait("Both bodies lift", lambda r: carry.carrying(r, before, player)
             and r["guest"]["body"][2] > before["guest"]["body"][2] + 20,
             seconds=max(0, deadline - time.monotonic()))
        high = rows["guest"]["body"][2]
    finally:
        subprocess.run(["xdotool", "keyup", "e"], env=env, check=True)

    wait("Guest writes the released flight", lambda r: released(r, player), 4)
    flight = rows["guest"]["physics"]["action"]
    wait("Host confirms one quiet orientation and position", lambda r: resting(r, flight, high))
    final = rows["guest"]["physics"]["action"]
    time.sleep(1)
    if not resting(read(), flight, high) or rows["guest"]["physics"]["action"] != final:
        raise ctx.failure(f"Tankard moved again after the reliable rest {rows}")
