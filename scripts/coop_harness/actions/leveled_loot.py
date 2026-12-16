"""What the host's game rolled: a container's contents, and which item a placed leveled item became."""
from contextlib import contextmanager

from .inventory import chest_list, guest_record
from .physics import GAMES, place_before
from ..checks import bodies, chest
from ..common import BASE_PICKED, CREATED_ID, FORM_DISABLED, HOME_CELL, INN, SINKHOLE
from ..errors import Inconclusive, cleanup
from ..evidence import check, until


@contextmanager
def party_in(ctx, cell):
    try:
        ctx.both_go(cell)
        yield
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


@contextmanager
def leveled_container(ctx):
    """The guest beside the Sleeping Giant's container with the most leveled entries it can reach."""
    with party_in(ctx, INN):
        yield LeveledContainer(ctx, reachable_roll(ctx))


@contextmanager
def placed_leveled_items(ctx):
    """Soljund's Sinkhole, where the host's game picked what lies about."""
    with party_in(ctx, SINKHOLE):
        picked = sorted(i for i, r in ctx.world_state("").items()
                        if (r.get("changes") or 0) & BASE_PICKED and i < CREATED_ID)
        if not picked:
            raise Inconclusive(f"[host] nothing in {SINKHOLE} picked its base")
        yield PlacedItems(ctx, picked)


def reachable_roll(ctx):
    rolled = [r for r in ctx.world_state("").values()
              if r.get("leveled") and r["has_3d"] and not r["flags"] & FORM_DISABLED and r.get("items")]
    unreachable = []
    for container in sorted(rolled, key=lambda r: (-r["leveled"], r["id"])):
        try:
            place_before(ctx, "client", container["id"], 100)
            return container["id"]
        except Inconclusive as error:
            unreachable.append(str(error))
    raise Inconclusive(f"no reachable container with a leveled roll in the inn: {unreachable}")


class LeveledContainer:
    def __init__(self, ctx, ref):
        self.ctx, self.ref = ctx, ref
        self.roll = check(ctx, f"[host] {ref:X} leveled roll", ctx.container_items("", ref), bodies.roll, setup=True)
        self.before = check(ctx, "both bags before the loot", self.bags(), bodies.bag_counts, setup=True)

    def bags(self):
        """Each bag on its own game, and the host's record of the guest's."""
        return {"host": {item: self.ctx.item_count("", 0x14, item) for item in self.roll},
                "guest": {item: self.ctx.item_count("client", 0x14, item) for item in self.roll},
                "guest record": {item: guest_record(self.ctx, item) for item in self.roll}}

    def guest_opens(self):
        self.ctx.activate_on("client", self.ref)
        chest_list(self.ctx, "client")

    def expect_guest_sees_hosts_roll(self):
        check(self.ctx, f"[guest] {self.ref:X} opened with the host's roll",
              dict(host=self.roll, guest=self.ctx.container_items("client", self.ref)), chest.agreement)

    def guest_takes_all(self):
        self.ctx.take_from_open_container("client")

    def expect_only_guest_gained_it(self):
        until(self.ctx, "the guest alone gains the host's roll",
              lambda: dict(before=self.before, after=self.bags(), roll=self.roll), bodies.looted, 10)

    def expect_empty(self):
        until(self.ctx, f"[host] {self.ref:X} is empty", lambda: self.ctx.container_items("", self.ref),
              lambda items: chest.item_differences(items, {}, "host", "expected"), 10)


class PlacedItems:
    def __init__(self, ctx, picked):
        self.ctx, self.picked = ctx, picked

    def expect_same_items_on_guest(self):
        """The same base, shown or hidden alike, with the same model."""
        def read():
            host, guest = (self.ctx.world_state(game, self.picked) for game in GAMES)
            return {f"{ref:X}": dict(host=model(host.get(ref)), guest=model(guest.get(ref))) for ref in self.picked}

        until(self.ctx, f"[guest] {len(self.picked)} picked bases as the host's", read, bodies.picked_bases, 5)


def model(ref):
    if ref is None:
        return None
    return dict(base=ref.get("base"), has_3d=ref.get("has_3d"), hidden=ref.get("hidden"),
                nodes=sorted(ref.get("pose", {})))
