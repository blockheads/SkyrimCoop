"""A guest's NPC copy that keeps an interrupted package while a quest alias and the session hold it."""
from contextlib import contextmanager

from ..checks import dialogue as rules
from ..common import HOME_CELL, OUTDOOR_CELL
from ..errors import cleanup
from ..evidence import check, until

ALIAS_OWNER = 0x14  # any form can stand in for the quest that owns the alias's hold
RABBIT, OTHER_RABBIT = 0x105A25, 0x6E297  # placed by Riverwood; only a quest alias keeps one in memory


@contextmanager
def riverwood_copy_with_stored_package(ctx):
    """The guest joins while a conversation interrupts one of the host's animals, and gets its stored package."""
    ctx.both_go(OUTDOOR_CELL)
    npc = HeldCopy(ctx, RABBIT)
    try:
        with frozen_on_host(ctx, RABBIT, OTHER_RABBIT):  # outside a scene, either one's next AI update ends the talk
            # InitiateDialogue (37548) stores the running package. The host's own talk would block the save a join needs.
            ctx.console_on("host", f"{RABBIT:X}.StartConversation {OTHER_RABBIT:X}")
            npc.has_stored_package("host")
            ctx.rejoin_client()
            npc.has_stored_package("host")  # so the save had it too
        npc.has_stored_package("client")
        yield npc
    finally:
        if npc.alias_holds:
            with cleanup(ctx):
                npc.quest_alias_lets_go()
        if npc.in_riverwood:
            with cleanup(ctx):
                npc.party_leaves_riverwood()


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
        self.in_riverwood, self.alias_holds, self.unloaded = True, False, None

    def runtime(self, instance):
        return self.ctx.actor_on(instance, self.form).get("mod", {}).get("runtime")

    def has_stored_package(self, instance):
        until(self.ctx, f"[{instance}] {self.form:X} has its interrupted package stored with its data",
              lambda: self.runtime(instance), rules.stored_pair, 10, setup=True)

    def takes_do_nothing_package(self):
        self.ctx.player_command("client", {"cmd": "copy_do_nothing", "actor": self.form})

    def quest_alias_holds_it(self):
        self.alias_holds = True
        self.ctx.player_command("client", {"cmd": "promote_reference", "ref": self.form, "owner": ALIAS_OWNER})

    def quest_alias_lets_go(self):
        self.ctx.player_command("client", {"cmd": "demote_reference", "ref": self.form, "owner": ALIAS_OWNER})
        self.alias_holds = False

    def party_leaves_riverwood(self):
        """The guest's game then drops every cell it no longer needs."""
        self.ctx.both_go(HOME_CELL)
        self.in_riverwood = False
        self.ctx.console_on("client", "pcb")

    def expect_stored_package_kept(self):
        runtime = until(self.ctx, f"guest copy {self.form:X} is held",
                        lambda: self.runtime("client"),
                        lambda row: rules.expect("persistent", row.get("persistent"), True), 5)
        check(self.ctx, "the stored package and its data survived", runtime, rules.stored_pair)

    def expect_guest_game_can_save_it(self):
        saved = self.ctx.game("client").rpc({"cmd": "form_save", "form": self.form})
        check(self.ctx, f"save changes to {self.form:X}", saved, lambda row: rules.expect("saved", row.get("ok"), True))

    def expect_held_with_its_cell_unloaded(self):
        self.unloaded = until(self.ctx, f"guest holds {self.form:X} with its cell unloaded",
                              lambda: self.ctx.actor_place("client", self.form), rules.held, 10)

    def expect_guest_game_goes_on(self):
        """The alias was its only hold, so Skyrim saves and collects it. The guest's game answers afterwards."""
        check(self.ctx, f"the guest's game goes on after the alias lets go of {self.form:X}",
              self.ctx.actor_place("client", self.form), rules.let_go)
