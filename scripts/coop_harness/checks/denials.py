"""What a refused swing and a lost race leave on each player's screen."""
from . import Missing, compare_each, mounts
from .combat import nearly_dead
from .exchanges import identity
from .inventory import point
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


def frozen(rows, wolf):
    guest = field(rows, "guest", dict)
    copy = field(guest, "victim", dict)
    attacker = field(guest, "attacker", dict)
    problems = differences(guest, dict(should_attack_kill=True, attack_target=field(copy, "form", int)), "[guest] ")
    problems += differences(attacker, dict(form=0x14, ground=True, attacking=False, equipping=False), "[guest] ")
    for who in ("host", "guest"):
        victim = field(rows.get(who), "victim", dict)
        problems += differences(victim, dict(life=wolf["life"], dead=False, process=who == "guest"), f"[{who}] wolf ")
        problems += [f"[{who}] {p}" for p in nearly_dead(victim.get("health"), 5, strict=True)]
    dz = point(attacker.get("position"), "attacker")[2] - point(copy.get("position"), "wolf")[2]
    if abs(dz) >= 10:
        problems.append(f"[guest] attacker {dz:+.1f} above wolf, need less than 10 apart")
    return problems


def plain_hit(events, attacker, wolf, weapon):
    hits = [e for e in events if e["kind"] == "hit" and field(e, "target", int) == wolf]
    if len(hits) != 1:
        return [f"[host] expected one hit on wolf {wolf:X}, got {len(hits)}"]
    return differences(hits[0], dict(cause=attacker, source=weapon, projectile=0), "[host] wolf hit ")


def recovered(rows, before, weapon_state):
    def game(who):
        row = field(rows, who, dict)
        start = before[who]
        controls = {key: field(start, key, int) for key in ("controls", "camera", "target")}
        problems = differences(row, dict(blocked=False, **controls), f"[{who}] ")
        expected = dict(instance=0, replaced=False, kill_actor=0, dying=1, deaths=1, settled=True)
        if who == "host":
            expected["killer"] = field(start["attacker"], "form", int)
        problems += differences(row.get("watch"), expected, f"[{who}] wolf ")
        for part in ("attacker", "victim"):
            initial = field(start, part, dict)
            clear = dict(form=field(initial, "form", int), life=field(initial, "life", int),
                         pair=False, flag=False, synced=False, queued=False, clip_death=False)
            if part == "victim":
                clear.update(dead=True, lying=True, deferred=0)
            else:
                clear.update(dead=False, deferred=field(initial, "deferred", int))
                if who == "guest":
                    clear.update(attacking=False, equipping=False, weapon_state=weapon_state)
            problems += differences(row.get(part), clear, f"[{who}] {part} ")
        return problems

    return compare_each(("host", "guest"), game)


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
