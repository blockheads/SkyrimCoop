"""The host drops a dagger beside Orgnar, and the quest a drop starts takes it (inventory-changes.md, "A player's drop
a quest takes")."""
from contextlib import contextmanager

from .inventory import bags
from .party_items import expect_once, leave_behind, stacks
from ..checks import items as rules
from ..checks.inventory import equals
from ..common import BASELINE_SAVE
from ..errors import cleanup
from ..evidence import check, sample, until

ORGNAR, DAGGER = "13479", 0x1397E
HAND_BACK, OTHER = 0x18965, 0x35B67  # WIRemoveItem02, whose script returns the item, and 05


@contextmanager
def orgnar_notices_drops(ctx):
    """Orgnar beside the host, sure to notice a drop. Neither player carries a dagger."""
    ctx.retry(BASELINE_SAVE)  # a drop quest that ran waits 288 game hours, and the baseline has run none
    try:
        ctx.name_players()
        leave_behind(ctx, DAGGER)
        ctx.console_on("host", "set WIEventChance to 100")
        ctx.console_on("host", "set WINextRemoveItem to 0")
        ctx.stage({"npcs": [{"name": "orgnar", "base": ORGNAR, "frozen": False}]})
        ctx.stage({"players": {"host": {"near": "orgnar", "gap": 150}}})
        yield Bystander(ctx)
    finally:
        with cleanup(ctx):
            ctx.unstage()
        for quest in (HAND_BACK, OTHER):
            with cleanup(ctx):
                ctx.console_on("host", f"stopquest {quest:X}")
        with cleanup(ctx):
            ctx.console_on("host", "set WIEventChance to 30")
        with cleanup(ctx):
            leave_behind(ctx, DAGGER)


class Bystander:
    def __init__(self, ctx):
        self.ctx = ctx
        self.quest = None

    def host_drops_dagger(self):
        """The drop's own quest holds the dagger: the case in which it once became the party's."""
        dagger = self.ctx.drop_item("host", f"{DAGGER:X}", "dagger")["host"]

        def aliases():
            return {str(quest): [list(row) for row in self.ctx.quest_snapshot("host", quest)["aliases"].values()]
                    for quest in (HAND_BACK, OTHER)}

        row = until(self.ctx, f"a drop quest takes the dagger {dagger:X}", aliases,
                    lambda row: rules.holds_drop(row, dagger), 10, setup=True)
        self.quest = rules.drop_quest(row, dagger)

    def stands_still(self):
        self.ctx.freeze("host", "orgnar")

    def expect_handed_back(self):
        """Orgnar picks the dagger up and gives it to the host, on his own."""
        check(self.ctx, "the drop started the quest that hands it back", self.quest,
              lambda quest: equals(quest, HAND_BACK, "drop quest"), setup=True)
        until(self.ctx, "Orgnar gives the dagger back to the host", lambda: self.ctx.item_count("host", 0x14, DAGGER),
              lambda count: equals(count, 1, "host daggers"), 30)

    def guest_picks_it_up(self):
        self.ctx.stage({"players": {"guest": {"near": "dagger", "gap": 100}}})
        pressed = self.ctx.use("client", "dagger")
        lies = {who: self.ctx.world_state(who, [ref := self.ctx.resolve("dagger", who)]).get(ref) for who in ("host", "guest")}
        sample(self.ctx, "the guest's press, and the dagger still in the world", dict(pressed=pressed, lies=lies))

    def expect_owner(self, owner):
        """One player has the dagger, as an ordinary item. The other gets no copy, at once or as a story's gift."""
        expect_once(self.ctx, f"the dagger is the {owner}'s alone", lambda: bags(self.ctx, DAGGER),
                    lambda row: rules.held(row, host=int(owner == "host"), guest=int(owner == "guest")), 10)
        check(self.ctx, "no player carries it as the party's", stacks(self.ctx, DAGGER), rules.unmarked)
