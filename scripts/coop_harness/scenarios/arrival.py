"""Carry the guest's active character through an actual host save and Skyrim load."""
from . import population
from ..errors import Inconclusive
from ..game import player_loaded
from ..utilities import log


def initialized(record):
    # DLC1Init, Dawnguard.esm in slot 02 of the fresh inn fixture. Both grants can arrive after COC.
    return [0x0200D83A, 1] in record["perks"] and 0x02012CCC in record["spells"]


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
        if not player_loaded(status) or status["player_id"] != 0 or status["session"]["state"] != "idle":
            raise Inconclusive(f"[{who}] start two fresh games with duo --load-only --keep-running")

    def started():
        records = read("host"), read("guest")
        return records if all(map(initialized, records)) else None

    host, guest = ctx.wait_for("DLC1Init grants the starting perk and ability in both games", started, 20)
    level = 9 if host["level"] != 9 else 10
    count = 37 if guest["gold"] + 37 != host["gold"] else 38
    ctx.console_on("guest", "player.setrace BretonRace")
    ctx.console_on("guest", "player.addperk BABE4")
    ctx.console_on("guest", "player.addspell 12FD0")
    ctx.console_on("guest", "player.advskill alchemy 10")
    ctx.console_on("guest", f"player.setlevel {level}")
    ctx.console_on("guest", f"player.additem f {count}")

    def distinct():
        now = read("guest")
        changed = all(now[field] != host[field] for field in ("base", "race", "perks", "spells", "skills"))
        return now if changed and now["level"] == level and now["gold"] == guest["gold"] + count else None

    selected = ctx.wait_for("the guest changes appearance, talents, level and gold", distinct, 8)
    log(f"Before transfer: host {host}, guest {selected}")
    port = ctx.start_session("", _game=ctx.host)["port"]
    joined = ctx.start_session(f"join {port}", _game=ctx.guest)
    if joined.get("transfer") is not True:
        raise ctx.failure(f"The guest became ready without loading a world: {joined}")

    results = {who: read(who) for who in ("host", "guest")}
    for who, after in results.items():
        log(f"After transfer: {who} {after}")
    for who, before in (("host", host), ("guest", selected)):
        after = results[who]
        if after["installed"] is not (who == "guest") or not same_player(before, after):
            raise ctx.failure(f"[{who}] character changed on entry: {before} -> {after}")
    healthy(ctx)
    return results


def healthy(ctx):
    rows = population.observe(ctx, "both player models appear and start animating",
                              lambda host, guest: population.player_ready(host, 2) and population.player_ready(guest, 1),
                              timeout=15)
    log(population.describe(rows))
