"""What a refused swing and a lost race leave on each player's screen."""
from . import Missing, compare_each, mounts
from .exchanges import identity
from .session import differences, field


def target(actors):
    """Both local forms must represent one host NPC before the action."""
    def life(who):
        mod = field(actors.get(who), "mod", dict)
        return identity(dict(actor=mod.get("session_id"), life=mod.get("life")))

    owner = life("host")
    problems = differences(life("guest"), owner, "[guest] NPC ")
    for who, role in (("host", "own"), ("guest", "copy")):
        problems += differences(actors[who], dict(player=False, role=role), f"[{who}] NPC ")
    if problems:
        raise Missing(" | ".join(problems))
    return owner


def ready_to_race(rows):
    problems = mounts.seat_problems(rows)
    for who in mounts.PLAYERS:
        problems += mounts.approach_problems(rows, who)
    return problems


def race_result(rows, initial, *, riding=True):
    problems = mounts.replacements(initial, rows)
    problems += mounts.seat_problems(rows, mounts.PLAYERS["host"] if riding else None)
    guest = rows["guest"]["riders"].get(mounts.PLAYERS["guest"])
    if guest:
        problems += differences(guest, dict(grounded=True), "[guest] losing rider ")
    return problems


def standing(rows, low, high, floor_limit):
    """The get-on can leave a crouched skeleton even with a cleared seat and sit state."""
    def body(who):
        actor = field(rows, who, dict)
        label = f"[{who}] guest "
        problems = differences(actor, dict(player=True, role="own" if who == "guest" else "copy"), label)
        problems += differences(actor.get("state"), dict(dead=False, knock=0, sit_sleep=0, sneaking=False), label)
        problems += differences(actor.get("placement"), dict(riding=False, getting_on_off=False), label)
        problems += differences(actor.get("mod", {}).get("water"), dict(swimming=False), label)
        pose = field(actor, "pose", dict)
        gap = field(pose, "floor_gap", int, float)
        height = field(pose, "pelvis", int, float) - gap
        if abs(gap) > floor_limit:
            problems.append(f"{label}feet {gap:+.1f} from floor, limit {floor_limit:g}")
        if not low <= height <= high:
            problems.append(f"{label}pelvis {height:.1f} above feet, expected {low:g} to {high:g}")
        if actor.get("ragdoll") is not None:
            problems += differences(actor["ragdoll"], dict(in_world=0), label + "ragdoll ")
        return problems

    return compare_each(mounts.PLAYERS, body)
