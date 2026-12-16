"""A locked door in the party's cell that either player can pick."""
from contextlib import contextmanager

from .inventory import count_now
from .menus import OpenMenu, opened
from .physics import place_before
from ..checks import menus as rules
from ..common import DOOR_CLOSED
from ..errors import cleanup
from ..evidence import observing, until

PICKING, LOCKPICK = "Lockpicking Menu", 0xA
PLAYERS = ("host", "guest")


@contextmanager
def locked_door(ctx):
    """A shut door with a level 25 lock. Its own lock returns at the end."""
    door = LockedDoor(ctx, ctx.inner_door())
    locked, level = ctx.door_lock("host", door.ref)
    door.shut()
    try:
        ctx.lock_on("host", door.ref, True, 25)
        yield door
    finally:
        with cleanup(ctx):
            ctx.lock_on("host", door.ref, locked, level or 0)


class LockedDoor:
    def __init__(self, ctx, ref):
        self.ctx, self.ref = ctx, ref

    def read(self):
        return {who: self.ctx.cell_objects(who).get(self.ref) for who in PLAYERS}

    def shut(self):
        for who in PLAYERS:
            if self.ctx.door_state(who, self.ref) != DOOR_CLOSED:
                self.ctx.object_command(who, {"cmd": "door_open", "object": self.ref, "open": False})
        until(self.ctx, "the door is shut on both games", self.read,
              lambda rows: rules.doors_shut(rows, DOOR_CLOSED), 5, setup=True)

    def expect_locked(self):
        until(self.ctx, "the door is locked on both games", self.read, lambda rows: rules.locks(rows, True), 10)

    def expect_unlocked(self):
        until(self.ctx, "the door is unlocked on both games", self.read, lambda rows: rules.locks(rows, False), 10)

    @contextmanager
    def picking(self, player):
        """The player aims at the door and presses Activate with a lockpick in the bag."""
        ctx = self.ctx
        had_pick = count_now(ctx, player, 0x14, LOCKPICK)
        try:
            if not had_pick:
                ctx.console_on(player, f"player.additem {LOCKPICK:X} 1")
            place_before(ctx, player, self.ref, 100)
            with observing(f"[{player}] aiming at the locked door"):
                ctx.activate_ref(player, self.ref, "the locked door")
            with opened(ctx, player, PICKING, LockMenu, seconds=5) as menu:
                yield menu
        finally:
            if not had_pick:
                with cleanup(ctx):
                    ctx.console_on(player, f"player.removeitem {LOCKPICK:X} 1")


class LockMenu(OpenMenu):
    def expect_lock_built(self):
        self.ctx.wait_for_lockpick(self.player)

    def pick(self):
        """The pick succeeds through Skyrim's own unlock."""
        self.ctx.player_command(self.player, {"cmd": "crime", "action": "lock_unlock"})
