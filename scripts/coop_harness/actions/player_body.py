"""A named guest lies dead beside the host, who tries to loot it."""
from contextlib import contextmanager

from .corpses import BELETHOR, slain
from .dialogue import input_state
from .inventory import chest_list, count_now, guest_record
from .magic import event_mark, events_since, status
from ..checks import death, player_body as rules
from ..checks.actors import guest_copy
from ..checks.dialogue import input_problems
from ..checks.inventory import counts, equals, menu_state
from ..common import IRON_SWORD, TAB_KEY
from ..errors import Inconclusive, cleanup
from ..evidence import check, until

NAME = "Fallen"


@contextmanager
def named_guest(ctx):
    """ActivateRef 19796 ignores a nameless character, so the guest names its own in the race menu.

    Its game starts again afterwards and rejoins with the character it had."""
    load_order = ctx.load_order_file(_game=ctx.game("client")).read_bytes()
    try:
        ctx.console_on("client", "showracemenu")
        until(ctx, "[guest] the race menu opens", lambda: ctx.race_panel("_SubList2.selectedIndex"),
              lambda index: [] if type(index) in (int, float) else [f"slider selection {index}"], 30, setup=True)
        ctx.finishes_race_menu("names the character", NAME)
        until(ctx, "[guest] plays on with the race menu closed", lambda: input_state(ctx, "client"),
              input_problems, 30, setup=True)
        until(ctx, "[host] its copy of the guest carries the name", lambda: guest_on_host(ctx),
              lambda row: rules.copy_has(row, name=NAME), 30)
        yield Guest(ctx)
    finally:
        with cleanup(ctx):
            ctx.restart_client(load_order, dropped=bool(ctx.game_state("client").get("online")))
            ctx.rejoin_client()


def comes_to_rest(ctx, body, label):
    """TESNPC::Activate 24715 needs a dead actor whose ragdoll has settled."""
    until(ctx, f"[host] {label} comes to rest",
          lambda: {"host": [part.get("awake") for part in ctx.ragdoll_of("", body)]}, death.asleep, 9.5)


def press_activate(ctx, body, label):
    """The host stands over the body, aims until the crosshair is on it and presses the real key once."""
    ctx.place_before("", body, 100)
    mark = event_mark(ctx, "")
    ctx.activate_ref("", body, label)
    return mark


class Guest:
    def __init__(self, ctx):
        self.ctx = ctx

    def carries_sword(self):
        self.ctx.give_sword("client")

    def expect_press_opens_npc_loot(self):
        """The control: this press loots a dead NPC. A menu that stays shut over the guest was refused, not missed."""
        ctx = self.ctx
        loot = lambda: status(ctx, "").get("menus")
        with slain(ctx, BELETHOR, restrained=True) as corpse:
            corpse.kill()
            corpse.expect_dead_on_both()
            comes_to_rest(ctx, corpse.npc, "the dead NPC")
            press_activate(ctx, corpse.npc, "the dead NPC")
            until(ctx, "[host] the press opens the dead NPC's loot", loot,
                  lambda menus: menu_state(menus, "ContainerMenu", True), 5)
            chest_list(ctx, "")  # an opening menu drops the key
            ctx.tap_key("", TAB_KEY)
            until(ctx, "[host] the NPC's loot closes", loot, lambda menus: menu_state(menus, "ContainerMenu", False), 5)

    @contextmanager
    def lies_dead(self):
        """Combat holds the recovery timer while the ragdoll settles and the host tries to loot it."""
        ctx = self.ctx
        holder = ctx.hold_respawn(standing="")
        try:
            yield Body(ctx)
        finally:
            for command in (f"{holder:X}.disable", f"{holder:X}.markfordelete", "player.stopcombat"):
                with cleanup(ctx):
                    ctx.console_on("", command)
            with cleanup(ctx):
                if "ContainerMenu" in ctx.menus("", required=True):
                    ctx.tap_key("", TAB_KEY)

    def expect_respawned(self):
        until(self.ctx, "[guest] respawns beside the host", lambda: self.ctx.death_state("client").get("down"),
              lambda down: equals(down, False, "down"), 30)


class Body:
    """The host's copy of the dead guest, at rest."""

    def __init__(self, ctx):
        self.ctx = ctx
        self.before = self._swords()
        if self.before["guest"] <= 0:
            raise Inconclusive("guest has no iron sword to check after activation")
        ctx.console_on("client", "player.kill")
        self.copy = until(ctx, "[host] the guest's body is dead, past dying", lambda: guest_on_host(ctx),
                          lambda row: rules.copy_has(row, life_state=2), 10)["copy"]
        comes_to_rest(ctx, self.copy, "the guest's body")

    def host_activates(self):
        self.activated = press_activate(self.ctx, self.copy, "the guest's body")

    def expect_no_loot_menu(self):
        """Every reading counts: a menu that opens and closes again is still a failure."""
        ctx = self.ctx

        def watch(start):
            seen = status(ctx, "")
            row = dict(start=start, frame=(seen.get("frames") or {}).get("frames"), menus=seen.get("menus"))
            if isinstance(row["menus"], list) and "ContainerMenu" in row["menus"]:
                check(ctx, "[host] no loot menu opens", row, rules.no_loot)
            return row

        first = watch(None)
        if type(first["frame"]) is not int or not isinstance(first["menus"], list):
            raise Inconclusive("missing host frame or menus at body activation")
        until(ctx, "[host] no loot menu opens", lambda: watch(first["frame"]), rules.no_loot, 10)
        check(ctx, "[host] the guest's body was never activated", events_since(ctx, "", self.activated, "activate", "object"),
              lambda row: rules.never_activated(row, self.copy))

    def expect_nothing_taken(self):
        check(self.ctx, "both players and the host's record keep their iron swords", self._swords(),
              lambda row: counts(row, self.before))

    def _swords(self):
        record = guest_record(self.ctx, IRON_SWORD)
        if type(record) is not int:
            raise Inconclusive(f"unreadable host record of the guest's iron swords {record!r}")
        return dict(guest=count_now(self.ctx, "client", 0x14, IRON_SWORD), host=count_now(self.ctx, "", 0x14, IRON_SWORD),
                    record=record)


def guest_on_host(ctx):
    copy, actor = guest_copy(status(ctx, "").get("world"))
    return dict(copy=copy, name=(actor.get("identity") or {}).get("name"),
                life_state=((actor.get("mod") or {}).get("runtime") or {}).get("life_state"))
