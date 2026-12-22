"""NPCs in both games' world snapshots, paired by the host's session id."""
import math

from . import Missing, compare_each
from .inventory import integer, point
from .session import differences, field

NEARBY = 4000
FURNITURE_FRAMES = 10
# Shaking is how far a copy steps back and forth, not how often: an owner's own turns backed up at most 1.05 units in
# any 60 frames, ordinary copies' 2.9 (sub-unit wiggles), a shaking copy 29 times 0.6 to 1.8 units after getting up,
# a one-frame pop 47 (chair-both-evidence 20261221-010420, docs/re/systems/actor-movement.md).
MOST_BACKTRACK = 10.0
SEATED = 3


def subject(actor):
    return integer(field(actor, "mod", dict).get("session_id"), "session id")


def shown(actor):
    return field(field(actor, "placement", dict), "has_3d", bool)


def hosts_npcs(world):
    if not world:
        raise Missing("[host] no world reading")
    return {form: actor for form, actor in world.items()
            if field(actor, "role", str) == "own" and not field(actor, "player", bool)}


def copies_of(world, number):
    if not world:
        raise Missing("[guest] no world reading")
    return [int(form) for form, actor in world.items() if field(actor, "role", str) == "copy" and subject(actor) == number]


def same_npcs(row):
    """Each of the host's NPCs has one copy with its name, level and race. At least one was rolled from a leveled list."""
    owners = hosts_npcs(row["host"])
    subjects = [subject(actor) for actor in owners.values()]
    if any(number < 0 for number in subjects) or len(set(subjects)) != len(subjects):
        raise Missing("[host] NPC session ids are missing or duplicated")
    if not any(field(field(actor, "identity", dict), "temporary_base", bool) for actor in owners.values()):
        raise Missing("[host] no leveled NPC nearby")

    def compare(item):
        return same_npc(row, int(item[0]))

    return compare_each(owners.items(), compare)


def same_npc(row, form):
    owner = row["host"].get(str(form))
    if owner is None:
        raise Missing(f"[host] {form:08X} is not loaded")
    identity = field(owner, "identity", dict)
    name = field(identity, "name", str)
    label = f"{name} {form:08X}"
    copies = copies_of(row["guest"], subject(owner))
    if len(copies) != 1:
        return [f"{label} has {len(copies)} guest copies"]
    copy = row["guest"][str(copies[0])]
    expected = dict(name=name, level=field(identity, "level", int), race=field(identity, "race", int))
    problems = differences(copy.get("identity"), expected, f"{label} copy ")
    if shown(owner) and not shown(copy):
        problems.append(f"{label} copy has no model")
    return problems


def sit_state(world, form, who):
    if "20" not in world:
        raise Missing(f"[{who}] no world reading")
    actor = world.get(str(form))
    return actor and field(field(actor, "state", dict), "sit_sleep", int)


def host_seated(row, form):
    state = sit_state(row["host"], form, "host")
    return [] if state == SEATED else [f"[host] {form:08X} sit state {state}"]


def seated(row, form):
    """The copy of an NPC that already sits on the host sits too."""
    if problems := host_seated(row, form):
        raise Missing(problems[0])
    if (state := sit_state(row["guest"], form, "guest")) is None:
        return [f"no guest copy of {form:08X}"]
    sits = {"guest": state}
    return (differences(sits, {"guest": SEATED}, "sit state ")
            + differences(row["guest"][str(form)], {"role": "copy"}, "seated guest "))


def steady_in_furniture(actors, names, frames):
    """Check the chair motion and any burst of shaking, including the transition into the walk."""
    watched = []

    def inspect(item):
        form, name = item
        actor = actors.get(str(form))
        if actor is None or not field(actor, "copy", bool) or field(actor, "frames", int) < frames // 2:
            return []
        if field(actor, "furniture", int) < FURNITURE_FRAMES or field(actor, "furniture_path", int, float) < 1:
            return []
        watched.append(name)
        total = field(field(actor, "place", dict), "reversals", int)

        def check_turns(measurement):
            key, units_key, when = measurement
            turns = field(actor, key, int)
            units = field(actor, units_key, int, float)
            if not 0 <= turns <= total or units < 0:
                raise Missing(f"{name} has {turns} turns {when} out of {total}, {units} units")
            if units > MOST_BACKTRACK:
                return [f"{name}'s copy stepped back {units:.1f} units {when} ({turns} turns), at most {MOST_BACKTRACK:.0f}"]
            return []

        return compare_each((("furniture_reversals", "furniture_backtrack", "in furniture"),
                             ("most_reversals_60", "most_backtrack_60", "in 60 frames")), check_turns)

    problems = compare_each(names.items(), inspect)
    if not watched:
        raise Missing(f"no copy moved in furniture: {', '.join(names.values())}")
    return problems


def chose_package(kind, idle):
    """-1 means the actor runs no package."""
    return [f"package type {kind} after release"] if integer(kind, "package type") in (-1, idle) else []


def unseen_by_guest(row, name):
    """The host's living NPCs of that name near its player, nearest first, that the guest does not show."""
    here = point(field(field(row["host"].get("20"), "placement", dict), "position", list), "host player")
    found = []
    for form, actor in hosts_npcs(row["host"]).items():
        if name.casefold() not in (field(actor, "identity", dict).get("name") or "").casefold() or not shown(actor):
            continue
        gap = math.dist(point(actor["placement"].get("position"), name)[:2], here[:2])
        copies = copies_of(row["guest"], subject(actor))
        if gap <= NEARBY and not any(shown(row["guest"][str(copy)]) for copy in copies):
            found.append((gap, dict(form=int(form), subject=subject(actor))))
    return [npc for _, npc in sorted(found, key=lambda item: item[0])]


def shown_to_guest(row, npc):
    owner = hosts_npcs(row["host"]).get(str(npc["form"]))
    if not owner or subject(owner) != npc["subject"] or not shown(owner):
        raise Missing(f"[host] lost {npc['form']:08X}")
    copies = copies_of(row["guest"], npc["subject"])
    if len(copies) != 1:
        return [f"{npc['form']:08X} has {len(copies)} guest copies"]
    return [] if shown(row["guest"][str(copies[0])]) else [f"guest copy {copies[0]:08X} has no model"]
