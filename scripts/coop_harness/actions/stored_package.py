"""A guest's NPC copy that keeps an interrupted package while a quest alias and the session hold it."""
from contextlib import contextmanager

from ..checks import dialogue as rules
from ..common import CREATED_ID, HOME_CELL, OUTDOOR_CELL
from ..errors import Inconclusive, cleanup
from ..evidence import check, until

ALIAS_OWNER = 0x14  # any form can stand in for the quest that owns the alias's hold


@contextmanager
def riverwood_copy_with_stored_package(ctx):
    """One of Riverwood's NPC copies on the guest, with an interrupted package and its data stored on it."""
    ctx.both_go(OUTDOOR_CELL)
    npc = None
    try:
        npc = HeldCopy(ctx, store_package(ctx))
        yield npc
    finally:
        if npc and npc.alias_holds:
            with cleanup(ctx):
                npc.quest_alias_lets_go()
        if npc is None:
            with cleanup(ctx):
                ctx.both_go(HOME_CELL)
        elif npc.in_riverwood:
            with cleanup(ctx):
                npc.party_leaves_riverwood()


def store_package(ctx):
    def candidates():
        world = (ctx.game("client").read_status(live=True) or {}).get("world")
        if world is not None:
            return [int(form) for form, actor in world.items() if actor.get("role") == "copy" and int(form) < CREATED_ID
                    and actor.get("mod", {}).get("runtime", {}).get("persistent") is False]

    npcs = until(ctx, "a nonpersistent NPC copy", candidates,
                 lambda refs: [] if refs else ["no eligible actor"], 30, setup=True)
    # Each candidate gets one request. A copy runs no package of its own, so the harness starts one of the NPC's own
    # that Skyrim gives data ("own"), the one it ran when it loaded from the host's image, and stores that.
    refused = {}
    for npc in npcs:
        result = ctx.game("client").rpc({"cmd": "store_package_in_extra", "actor": npc, "own": True})
        if not result:
            raise Inconclusive(f"no response while storing the package for {npc:X}")
        if result.get("ok"):
            # The reply names the package and where it came from: its running one, or one from its own list.
            check(ctx, f"guest copy {npc:X} stores a package with its data", result,
                  lambda row: rules.expect("stored", row.get("ok"), True), setup=True)
            return npc
        running = ctx.actor_on("client", npc).get("mod", {}).get("package_type")
        refused.setdefault(result.get("error") or "no reason given", []).append(f"{npc:X} (package type {running})")
    raise Inconclusive("no package stored with its data: "
                       + "; ".join(f"{reason} for {', '.join(refs)}" for reason, refs in refused.items()))


class HeldCopy:
    def __init__(self, ctx, form):
        self.ctx, self.form = ctx, form
        self.in_riverwood, self.alias_holds, self.unloaded = True, False, None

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
                        lambda: self.ctx.actor_on("client", self.form).get("mod", {}).get("runtime"),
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
