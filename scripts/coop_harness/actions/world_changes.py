"""Every kind of change the host can make to a reference in the cell, compared on both games and put back."""
from contextlib import contextmanager

from .inventory import chest_list
from .physics import compare_worlds, describe_fields
from ..checks import Missing, menus as rules
from ..common import GOLD, ITEM_LISTS, TAB_KEY, WORLD_CHANGES
from ..errors import Inconclusive, cleanup
from ..evidence import until, sample

CHANGES = {name: row for name, *row in WORLD_CHANGES}
# A container's contents reach a guest who has it open (HostHolders::Refresh): the guest watches the coins come and go.
VIEWED = {"add items": (GOLD, "Gold")}


@contextmanager
def shared_world(ctx):
    """A change that fails does not stop the others. All of them are judged at the end."""
    world = SharedWorld(ctx)
    yield world
    world.report()


# The pickpocket verb's ContainerMenu list path (ItemsListHolder.List_mc answers the same, 20261220-0449).
ITEM_NAMES = ITEM_LISTS + ".ItemsList.entryList"


def list_texts(ctx, game, menu):
    """An open menu's entry texts in one request (harness menu_texts): one request an entry, the player's own
    inventory too, outlasted the check's 3 s (20261219-193827)."""
    reply = ctx.game(game).rpc({"cmd": "menu_texts", "menu": menu, "path": ITEM_NAMES}) or {}
    if reply.get("ok") is not True or not isinstance(reply.get("value"), list):
        raise Missing(f"[{game or 'host'}] {menu} entries unreadable ({reply.get('error', reply.get('value'))!r})")
    return reply["value"]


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
            # As the cell is now: a door an earlier change locked has lock data since.
            refs = self.ctx.world_state("")
            if change not in VIEWED:
                fields = self.ctx.world_change_reaches_guest(change, *CHANGES[change], refs)
            else:
                with self.guest_views(self.ctx.pick_reference(refs, *CHANGES[change][0]), *VIEWED[change]) as shown:
                    fields = shown("before")
                    fields.update(self.ctx.world_change_reaches_guest(change, *CHANGES[change], refs,
                                                                      during=lambda: shown("after the change")))
                    fields.update(shown("put back"))
        except Inconclusive as error:
            self.gaps.append(f"{change}: {error}")
            return
        for field, text in fields.items():
            # A change the host could not stage or show says nothing about the guest.
            found = self.gaps if field in ("stage", "test", "gap") else self.problems
            found.append(f"{change}: {field} {text}")
        sample(self.ctx, f"world change: {change}", dict(fields=fields), [describe_fields(fields)] if fields else [])

    @contextmanager
    def guest_views(self, ref, item, name):
        """The guest has `ref` open; each reading compares the list's stacks of `item` (`name` there) with the guest's own and its
        copy's counts."""
        ctx = self.ctx

        def shown(when):
            # One reading, taken once the guest holds the agreed contents: no retry of a stale list.
            label = f"[guest] {ref:X}'s open list {when}"
            try:
                entries = list_texts(ctx, "client", "ContainerMenu")
                # The text is the bare name: each stack's count is its own field, read for these entries only.
                named = [i for i, text in enumerate(entries) if rules.entry_matches(text, name)]
                row = dict(named=named,
                           counts=[ctx.menu_var("client", "ContainerMenu", f"{ITEM_NAMES}.{i}.count") for i in named],
                           held=dict(player=ctx.item_count("client", 0x14, item),
                                     container=ctx.container_items("client", ref).get(item, 0)))
                problems = rules.stacks_shown(row, name)
            except Missing as error:
                raise Inconclusive(f"{label}: {error}") from error
            sample(ctx, label, row, problems)
            return {f"menu {when}": "; ".join(problems)} if problems else {}

        try:
            ctx.activate_on("client", ref)
            chest_list(ctx, "client")
            # The list state reads 2 before its entries can be read (20261220-042804, 044312: no length 0.1 s
            # later). Wait for a readable list, not for any contents; each comparison is still one reading.
            until(ctx, "[guest] the chest's entries can be read", lambda: list_texts(ctx, "client", "ContainerMenu"),
                  lambda entries: [], 5)
            yield shown
        finally:
            with cleanup(ctx):
                # Only an open ContainerMenu: Tab with none open would open the journal.
                if "ContainerMenu" in ctx.menus("client"):
                    ctx.tap_key("client", TAB_KEY)
                    until(ctx, "[guest] the container's menu closes",
                          lambda: "ContainerMenu" not in ctx.menus("client"), lambda shut: [] if shut else ["still open"], 5)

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
