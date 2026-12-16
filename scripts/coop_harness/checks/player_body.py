"""A dead player's body under another player's crosshair."""
from .dialogue import after_frames
from .inventory import menu_state
from .session import differences, field


def copy_has(row, **expected):
    if not field(row, "copy", int):
        return ["host shows no guest copy"]
    return differences(row, expected, "guest copy ")


def no_loot(row):
    """Closed at this frame and for more than 60 frames since the body was activated."""
    if menu_state(row.get("menus"), "ContainerMenu", False):
        return ["the guest's body opened as loot"]
    return after_frames(field(row, "frame", int), field(row, "start", int), 60)
