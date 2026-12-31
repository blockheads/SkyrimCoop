"""A guest's NPC copy that keeps an interrupted package while a quest alias holds it."""
from contextlib import contextmanager

from .quest_references import quest_lets_go, wait_forgotten
from ..checks import dialogue as rules
from ..checks.inventory import equals
from ..common import HOME_CELL, OUTDOOR_CELL
from ..errors import cleanup
from ..evidence import check, until

ALIAS_OWNER = 0x14  # any form can stand in for the quest that owns the alias's hold
RABBIT, OTHER_RABBIT = 0x6E296, 0x6E297  # placed by Riverwood with a fixed base; only a quest alias keeps one in memory


@contextmanager
def riverwood_copy_with_stored_package(ctx):
    """The guest joins while a conversation interrupts one of the host's animals, and gets its stored package."""
    ctx.both_go(OUTDOOR_CELL)
    for rabbit in (RABBIT, OTHER_RABBIT):
        living(ctx, rabbit)
    npc = HeldCopy(ctx, RABBIT)
    try:
        with frozen_on_host(ctx, RABBIT, OTHER_RABBIT):  # outside a scene, either one's next AI update ends the talk
            # InitiateDialogue (37548) stores the running package. The host's own talk would block the save a join needs.
            ctx.console_on("host", f"{RABBIT:X}.StartConversation {OTHER_RABBIT:X}")
            npc.is_interrupted_on_host()
            ctx.rejoin_client()
            npc.is_interrupted_on_host()  # so the save had it too
        npc.came_interrupted()
        yield npc
    finally:
        if npc.alias_holds:
            with cleanup(ctx):
                npc.quest_alias_lets_go()
        if npc.in_riverwood:
            with cleanup(ctx):
                npc.party_leaves_riverwood()


def living(ctx, form):
    """Riverwood's wild kills its rabbits while earlier flows play."""
    dead = lambda: (ctx.actor_on("host", form).get("state") or {}).get("dead")
    if dead():
        ctx.console_on("host", f"{form:X}.resurrect")
        until(ctx, f"[host] {form:X} lives again", dead, lambda value: equals(value, False, "dead"), 10, setup=True)


@contextmanager
def frozen_on_host(ctx, *npcs):
    try:
        for npc in npcs:
            ctx.freeze("", npc)
        yield
    finally:
        for npc in npcs:
            with cleanup(ctx):
                ctx.freeze("", npc, False)


class HeldCopy:
    def __init__(self, ctx, form):
        self.ctx, self.form = ctx, form
        self.in_riverwood, self.alias_holds = True, False

    def runtime(self, who):
        return self.ctx.actor_on(who, self.form).get("mod", {}).get("runtime")

    def is_interrupted_on_host(self):
        until(self.ctx, f"[host] {self.form:X} has its interrupted package stored with its data",
              lambda: self.runtime("host"), rules.stored_pair, 10, setup=True)

    def came_interrupted(self):
        until(self.ctx, f"[guest] the copy of {self.form:X} came interrupted and held by nothing",
              lambda: self.ctx.actor_on("guest", self.form), rules.came_interrupted, 10, setup=True)

    def takes_do_nothing_package(self):
        self.ctx.player_command("guest", {"cmd": "copy_do_nothing", "actor": self.form})

    def quest_alias_holds_it(self):
        self.alias_holds = True
        self.ctx.player_command("guest", {"cmd": "promote_reference", "ref": self.form, "owner": ALIAS_OWNER})

    def quest_alias_lets_go(self):
        self.alias_holds = False
        quest_lets_go(self.ctx, "guest", self.form, ALIAS_OWNER)

    def party_leaves_riverwood(self):
        """The guest's game then drops every cell it no longer needs."""
        self.ctx.both_go(HOME_CELL)
        self.in_riverwood = False
        self.ctx.console_on("guest", "pcb")

    def expect_stored_package_kept(self):
        runtime = until(self.ctx, f"guest copy {self.form:X} is held",
                        lambda: self.runtime("guest"),
                        lambda row: rules.expect("persistent", row.get("persistent"), True), 5)
        check(self.ctx, "the stored package and its data survived", runtime, rules.stored_pair)

    def expect_guest_game_can_save_it(self):
        saved = self.ctx.game("guest").rpc({"cmd": "form_save", "form": self.form})
        check(self.ctx, f"save changes to {self.form:X}", saved, lambda row: rules.expect("saved", row.get("ok"), True))

    def expect_held_with_its_cell_unloaded(self):
        until(self.ctx, f"guest holds {self.form:X} with its cell unloaded",
              lambda: self.ctx.actor_place("guest", self.form), rules.held, 10)

    def expect_guest_game_goes_on(self):
        """The alias was its only hold. A lone ExtraPackageData crashed the save that comes before the collection."""
        wait_forgotten(self.ctx, "guest", self.form)
