"""Carry the guest's active character through an actual host save and Skyrim load."""
import time

from . import population
from ..utilities import log


class Baseline:
    """A fresh COC world can still grant starting perks after the first playable frame."""

    def __init__(self):
        self.previous = None
        self.since = 0.0

    def observe(self, now, records):
        if records != self.previous:
            self.previous = records
            self.since = now
        return now - self.since >= 2.0


def same_player(before, after):
    keys = ("name", "level", "gold", "worn", "favorites", "globals", "race", "base", "skills", "perks", "spells")
    return (all(key in before and before[key] == after.get(key) for key in keys)
            and before.get("base_bytes", 0) > 0 and after.get("base_bytes", 0) > 0
            and before.get("globals") == 3)


def run(ctx):
    def read(who):
        return ctx.player_command(who, {"cmd": "character"})

    for who in ("host", "guest"):
        status = ctx.player_command(who, {"cmd": "status"})
        session = status["session"]
        if session["state"] != "idle" or not session["world_ready"]:
            raise ctx.failure(f"[{who}] start two fresh games with duo --load-only --keep-running")
    baseline = Baseline()

    def settled():
        records = read("host"), read("guest")
        if baseline.previous and records != baseline.previous:
            log(f"Startup perks changed from {[r['perks'] for r in baseline.previous]} to {[r['perks'] for r in records]}")
        return records if baseline.observe(time.monotonic(), records) else None

    host, guest = ctx.wait_for("both starting characters settle", settled, 12)
    level = 9 if host["level"] != 9 else 10
    count = 37 if guest["gold"] + 37 != host["gold"] else 38
    ctx.console_on("guest", "player.setrace BretonRace")
    ctx.console_on("guest", "player.addperk BABE4")
    ctx.console_on("guest", "player.addspell 12FD0")
    ctx.console_on("guest", f"player.setlevel {level}")
    ctx.console_on("guest", f"player.additem f {count}")

    def distinct():
        now = read("guest")
        changed = all(now[field] != host[field] for field in ("base", "race", "perks", "spells"))
        return now if changed and now["level"] == level and now["gold"] == guest["gold"] + count else None

    selected = ctx.wait_for("the guest changes appearance, talents, level and gold", distinct, 8)
    log(f"Before transfer: host {host}, guest {selected}")
    port = ctx.start_session("transfer", _game=ctx.host)["port"]
    joined = ctx.start_session(f"transfer join {port}", _game=ctx.guest, timeout=195)
    if joined.get("transfer") is not True:
        raise ctx.failure(f"The guest became ready without loading a world: {joined}")

    results = {who: read(who) for who in ("host", "guest")}
    for who, after in results.items():
        log(f"After transfer: {who} {after}")
    for who, before in (("host", host), ("guest", selected)):
        after = results[who]
        if after["installed"] is not (who == "guest") or not same_player(before, after):
            raise ctx.failure(f"[{who}] character changed on entry: {before} -> {after}")
    population.observe(ctx, "both player models appear and start animating",
                       lambda host, guest: population.player_ready(host, 2) and population.player_ready(guest, 1),
                       timeout=15)
