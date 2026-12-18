"""Native death, wipe and recovery evidence from one polling round."""
import math

from . import Missing, findings
from .combat import expected, ids, number, point, require


def prepared(rows, spell, blessing):
    guest = rows["guest"]
    problems = expected(ids(guest.get("hands"), "hands", 2)[1], spell, "guest right hand")
    if not ids(guest.get("abilities"), "guest abilities"):
        problems.append("guest has no abilities")
    if blessing not in ids(guest.get("active"), "guest spells"):
        problems.append("guest has no timed blessing")
    return problems


def counting(rows):
    guest = rows["guest"]
    problems = (expected(rows["host"].get("native_dead"), False, "host dead")
                + expected(guest.get("native_dead"), True, "guest dead")
                + expected(guest.get("stage"), "counting", "guest stage"))
    if not 0 < number(guest.get("seconds"), "countdown") <= 10:
        problems.append(f"guest countdown {guest['seconds']}, expected (0, 10]")
    return problems


def wiped(rows):
    """A visible revival breaks the hold even if the other game is temporarily unreadable."""
    problems, gaps = [], []
    for who in ("host", "guest"):
        row = rows.get(who)
        if not isinstance(row, dict) or row.get("ok") is not True:
            gaps.append(f"[{who}] no death_status")
            continue
        for key, wanted in (("native_dead", True), ("stage", "wiped")):
            try:
                problems += expected(row.get(key), wanted, f"{who} {key}")
            except Missing as error:
                gaps.append(str(error))
    return findings(problems, gaps)


def standing(rows):
    problems = []
    for who in ("host", "guest"):
        row = rows[who]
        for key, wanted in (("native_dead", False), ("bleedout", False), ("watching", 0),
                            ("stage", "hidden"), ("process_level", 0), ("vertical_input", False)):
            problems += expected(row.get(key), wanted, f"{who} {key}")
        if number(row.get("health"), f"{who} health") <= 0:
            problems.append(f"{who} health {row['health']}, expected positive")
    return problems


def together(rows, inn=None):
    cell = require(rows["host"].get("cell"), "host cell", int)
    problems = expected(rows["guest"].get("cell"), cell, "guest cell")
    if not cell:
        problems.append("host has no cell")
    elif inn is not None and cell == inn:
        problems.append(f"host still in inn {inn:X}")
    return problems


def outside(rows, inn, *, revived=False):
    problems = together(rows, inn)
    if not revived:
        return problems + expected(rows["guest"].get("native_dead"), True, "guest dead after travel")
    gap = math.dist(*(point(rows[who].get("position"), who) for who in ("host", "guest")))
    if gap > 32:
        problems.append(f"players {gap:.2f} apart after revival, limit 32")
    return problems + standing(rows)


def restored(rows, hands, abilities, blessing):
    guest = rows["guest"]
    problems = expected(ids(guest.get("hands"), "hands", 2), hands, "guest hands")
    if blessing in ids(guest.get("active"), "active spells"):
        problems.append(f"guest kept timed blessing {blessing:X}")
    return problems + expected(sorted(ids(guest.get("abilities"), "abilities")), abilities, "guest abilities")


def alive(row):
    problems = expected(row.get("dead"), False, "dead")
    if number(row.get("health"), "health") <= 0:
        problems.append(f"health {row['health']}, expected positive")
    return problems


def controls(row, ground):
    return (alive(row) + expected(row.get("knock"), 0, "knock")
            + expected(row.get("footing"), ground, "character state")
            + expected(row.get("input"), True, "takes input"))


def retained(row, before):
    problems = []
    for game, loose in row["loose"].items():
        extra = set(loose) - set(before["loose"][game])
        if extra:
            problems.append(f"[{game or 'host'}] dropped swords {sorted(f'{v:X}' for v in extra)}")
    return problems + expected(row.get("carried"), before["carried"], "swords carried")


def camera(view, actor_layer, mode=None, scene=()):
    """scene: the actors being watched. Their own bodies are the view, not something in front of it."""
    problems = [] if mode is None else expected(view.get("state"), mode, "camera state")
    followed = require(view.get("following"), "camera target", int)
    if not followed:
        return problems + ["camera follows nobody"]
    if "sight" not in view:
        raise Missing("no camera sight observation")
    sight = view["sight"]
    if sight is None:
        if math.dist(point(view.get("position")), point(view.get("followed_head"))) > 20:
            raise Missing("no sight ray outside the followed head")
    elif (require(sight.get("hit"), "sight hit", bool) and require(sight.get("layer"), "sight layer", int) != actor_layer
          and sight.get("ref") not in {followed, *scene}):
        problems.append(f"view of {followed:X} obstructed by {sight}")
    return problems


def wall(row):
    gap, ray = number(row.get("gap"), "respawn gap"), row.get("ray")
    problems = []
    if gap > 40 and require(require(ray, "chest ray", dict).get("hit"), "chest ray hit", bool):
        if require(ray.get("ref"), "chest ray reference", int) != 0x14:
            problems.append(f"respawned behind a wall, ray hit {ray}")
    if gap > 300:
        problems.append(f"respawned {gap} units away, limit 300")
    return problems


def floor(row, ground):
    problems = []
    if number(row.get("deepest"), "minimum clearance") < -20:
        problems.append(f"stood {-row['deepest']:.2f} units under floor at {row['at']} (the ray met {row.get('floor')})")
    problems += expected(row.get("state"), ground, "final footing")
    if number(row.get("end_gap"), "final clearance") > 20:
        problems.append(f"finished {row['end_gap']:.2f} above floor, limit 20")
    return problems


def fallen(row):
    return [p for key in ("down", "dead", "copy_dead") for p in expected(row.get(key), True, key)]


def interrupted(row, world):
    """What no later reading can undo. An unreadable field proves nothing here."""
    problems = ["went offline"] if row.get("online") is False else []
    if row.get("world") and row["world"] != world:
        problems.append(f"world changed from {world} to {row['world']}")
    elapsed = number(row.get("elapsed"), "time since death")
    if elapsed < 9:
        problems += [f"{key} ended {elapsed:.1f}s after the death, expected at least 9s"
                     for key in ("down", "dead", "copy_dead") if row.get(key) is False]
    return problems


def held(row):
    problems = expected(row.get("online"), True, "online") + fallen(row)
    return problems + ([] if number(row.get("elapsed"), "elapsed") >= 6 else ["under six seconds"])


def watching(row, actor_layer, mode, scene=()):
    """The spectated player and the actor the camera follows are the same living player."""
    problems = expected(row.get("spectating"), require(row.get("player"), "watched player", int), "spectated player")
    view = require(row.get("camera"), "camera", dict)
    return problems + camera(view, actor_layer, mode, scene) + expected(
        view.get("following"), require(row.get("copy"), "watched copy", int), "followed actor")


def beside(row):
    gap = math.dist(point(row.get("player")), point(row.get("other")))
    problems = [f"players {gap:.1f} apart, limit 250"] if gap > 250 else []
    return problems + expected(row.get("spectating"), 0, "spectating")


def sword_recorded(row):
    """The player's own count, and the host's record of a guest, name the same swords."""
    counts = [number(n, f"swords by {who}") for who, n in row["carried"].items()]
    if min(counts) < 1 or len(set(counts)) > 1:
        return [f"swords carried {row['carried']}"]
    return []


def countdown(status):
    return [] if require(status, "status", str).startswith("You have fallen. Returning in ") else [
        f"expected respawn countdown, saw {status!r}"]


def magicka(value, before):
    return [] if abs(number(value, "magicka") - before) <= 1 else [f"magicka {value}, expected {before} within 1"]


def asleep(rows):
    problems = []
    for who, values in rows.items():
        if not values:
            raise Missing(f"[{who or 'host'}] no ragdoll bodies")
        awake = [i for i, value in enumerate(values) if require(value, "awake", bool)]
        if awake:
            problems.append(f"[{who or 'host'}] bodies {awake} awake")
    return problems


def one_winner(down):
    if sum(require(value, "down", bool) for value in down.values()) == 1:
        return []
    return ["both players died" if all(down.values()) else "nobody died"]


def both_up(down):
    return [p for game, value in down.items() for p in expected(value, False, f"{game or 'host'} down")]
