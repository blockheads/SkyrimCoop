"""Every name a player sees, against the character or NPC that owns it."""
from . import Missing, compare_each, difference
from .actors import names_wrong
from .inventory import equals


def agree(names, *, panels, guest=None):
    """Copies, rosters and panels match their owners. `guest` is the name the guest's character must have."""
    rules = [lambda: names_wrong(names, panels=panels)]
    if guest is not None:
        rules.append(lambda: equals(names["guest"].get("character"), guest, "the guest's character"))
    return compare_each(rules, lambda rule: rule())


def npc_named(names, npc, expected):
    """The NPC reads the same given name on both games."""
    shown = names["npcs"].get(f"{npc:08X}")
    if shown is None:
        raise Missing(f"NPC {npc:X} has no copy to compare")
    return difference(f"NPC {npc:X} on host and guest", shown, [expected, expected])
