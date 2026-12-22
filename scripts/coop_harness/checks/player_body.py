"""A dead player's body under another player's crosshair."""
from .dialogue import after_frames
from .inventory import menu_state
from .magic import event_problems
from .session import differences, field


def copy_has(row, **expected):
    if not field(row, "copy", int):
        return ["host shows no guest copy"]
    return differences(row, expected, "guest copy ")


def never_activated(row, copy):
    """Our game takes the press before ActivateRef 19796, so no script hears of one (between-players R4)."""
    return [] if event_problems(row, "activate", dict(object=copy)) else ["the guest's body was activated"]


def no_loot(row):
    """Closed at this frame and for more than 60 frames since the body was activated."""
    if menu_state(row.get("menus"), "ContainerMenu", False):
        return ["the guest's body opened as loot"]
    return after_frames(field(row, "frame", int), field(row, "start", int), 60)


# A copy's base is a fresh NPC given its owner's looks (Appearance: name, sex, race, weight, face, tints). Its base
# data, AI data and skills are that NPC's own: the owner's game runs the character, and a copy runs no AI.
OWN_STATS = ("0x2", "0x10", "0x200")


def looks_of(base):
    """The base sections a player can see on the copy."""
    return {flag: sides for flag, sides in base.items() if flag not in OWN_STATS}
