"""Every kind of change the host can make to a reference in the cell, compared on both games and put back."""
from contextlib import contextmanager

from .physics import compare_worlds, describe_fields
from ..common import WORLD_CHANGES
from ..errors import Inconclusive
from ..evidence import sample

CHANGES = {name: row for name, *row in WORLD_CHANGES}


@contextmanager
def shared_world(ctx):
    """A change that fails does not stop the others. All of them are judged at the end."""
    world = SharedWorld(ctx)
    yield world
    world.report()


class SharedWorld:
    def __init__(self, ctx):
        self.ctx = ctx
        self.refs = ctx.world_state("")
        self.problems, self.gaps = [], []

    def expect_same(self, when):
        """Every reference in the loaded cells, as both games have it."""
        try:
            self.problems += [f"{when}: {line}" for line in compare_worlds(self.ctx, when)]
        except Inconclusive as error:
            self.gaps.append(f"{when}: {error}")

    def expect_reaches_guest(self, change):
        """The changed field, its events in order, and again once the host has put it back."""
        try:
            fields = self.ctx.world_change_reaches_guest(change, *CHANGES[change], self.refs)
        except Inconclusive as error:
            self.gaps.append(f"{change}: {error}")
            return
        for field, text in fields.items():
            # A change the host could not stage or show says nothing about the guest.
            found = self.gaps if field in ("stage", "test", "gap") else self.problems
            found.append(f"{change}: {field} {text}")
        sample(self.ctx, f"world change: {change}", dict(fields=fields), [describe_fields(fields)] if fields else [])

    def expect_new_object_reaches_guest(self):
        try:
            base = self.refs[self.ctx.pick_reference(self.refs, "MISC")]["base"]
            if fields := self.ctx.created_reaches_guest(self.refs, base):
                self.problems.append(f"create: {describe_fields(fields)}")
        except Inconclusive as error:
            self.gaps.append(f"create: {error}")

    def report(self):
        message = "shared world: " + " | ".join(self.problems + self.gaps)
        if self.problems:
            raise self.ctx.failure(message)
        if self.gaps:
            raise Inconclusive(message)
