"""The host loads its game in every way a player can, with a guest in and the follower it recruited."""
import time
from contextlib import contextmanager

from . import followers
from .dialogue import frame
from .magic import status
from .travel import starting_cell
from ..checks import death, reloads as rules
from ..checks.actors import guest_copy
from ..checks.followers import same_cell
from ..checks.session import differences
from ..common import INN, INN_DOOR_INSIDE, WOLF
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from ..observations import check_lock_orders
from ..utilities import log


@contextmanager
def guests_follower(ctx):
    with followers.recruited(ctx) as (npc, _, _):
        yield Party(ctx, npc)


def expect_normal_speed(ctx, after):
    """Nothing slows time after a load: the death camera's 0.8 ends with the old world."""
    until(ctx, f"both clocks run at normal speed after the {after}",
          lambda: dict(host=ctx.clock_speed(""), guest=ctx.clock_speed("client")), rules.normal_speed, 10)


class Party:
    def __init__(self, ctx, npc):
        self.ctx = ctx
        self.npc = npc
        self.last = "recruiting"

    # Loads. Each one rolls both players back past a level and five hours.

    def host_quickloads(self):
        self._loading("quickload")
        self.ctx.host_loads_party(True)

    def host_loads_from_menu(self):
        self._loading("Load menu")
        self.ctx.host_loads_party(False, menu=True)

    def host_loads_by_name(self):
        self._loading("named load")
        self.ctx.host_loads_party(False)

    def host_loads_after_wipe(self):
        """Both players die. The party stays down until the host loads its save in the Journal."""
        self._loading("party wipe")
        ctx, level = self.ctx, self._guest_level()
        ctx.console_on("", "set gamehour to 12")
        ctx.journal_new_save("")
        ctx.moves_past_save(level)
        for game in ("client", ""):
            ctx.console_on(game, "player.kill")
        until(ctx, "both players see the wipe",
              lambda: {who: ctx.game(who).rpc({"cmd": "death_status"}) for who in rules.PLAYERS}, death.wiped, 15)
        ctx.load_latest_from_menu("")
        ctx.party_restored(level)

    def host_loads_door_autosave(self):
        """Take the inn's load door and load the autosave it wrote. The party comes back outside."""
        self._loading("door autosave")
        ctx, level = self.ctx, self._guest_level()
        self._goes_to_inn()
        ctx.console_on("", "set gamehour to 12")
        before, guest_cell = ctx.save_files(""), starting_cell(ctx, "client")
        ctx.travel("", lambda: ctx.activate_on("", INN_DOOR_INSIDE), starting_cell(ctx, ""))
        ctx.follows("client", guest_cell)
        saves = until(ctx, "the load door autosaves the host's game",
                      lambda: sorted(n for n in ctx.save_files("") - before if n.startswith("Autosave")),
                      lambda names: [] if names else ["no new autosave"], 30)
        ctx.wait_for("the autosave and its co-save are written",
                     ctx.saves_written(ctx.save_file("", saves[0][:-4])), 15)
        outside = starting_cell(ctx, "")
        self.expect_follower_with_guest()
        ctx.moves_past_save(level)
        ctx.load_latest_from_menu("")
        ctx.party_restored(level)
        check(ctx, "the door's autosave restores the party outside the inn",
              dict(host=ctx.player_cell(""), guest=ctx.player_cell("client")),
              lambda pair: differences(pair, dict(host=outside, guest=outside)))

    # What has to hold after each one.

    def expect_normal_speed(self):
        expect_normal_speed(self.ctx, self.last)

    def expect_follower_with_guest(self, seconds=15):
        """Still recruited, not waiting, following the guest's copy of this session and in its cell."""
        ctx, npc = self.ctx, self.npc
        log(f"=== reloads: the follower after the {self.last}")
        until(ctx, "the follower is still in the follower slot, not waiting",
              lambda: dict(slot=followers.alias(ctx), wait=ctx.actor_value("", npc, 95)),
              lambda row: differences(row, dict(slot=npc, wait=0.0)), 30)
        followers.follows(ctx, npc, "guest", seconds)

        def locations():
            world = status(ctx, "").get("world")
            copy, _ = guest_copy(world)
            return dict(copy=copy, ai=(world.get(str(npc)) or {}).get("ai"), follower=ctx.actor_place("", npc),
                        guest=ctx.actor_place("", copy) if copy else {})

        until(ctx, "the follower is with its guest", locations, rules.beside_guest, 30)

    def expect_fight_runs(self, seconds=60):
        """A wolf attacks the guest for a minute. Neither game freezes and no locks cross."""
        ctx = self.ctx
        known = ctx.lock_order_reports()
        wolf = ctx.spawn_beside_host(WOLF)
        try:
            ctx.console_on("", f"{wolf:X}.startcombat {ctx.client_on_host():X}")
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                for game in ("", "client"):
                    ctx.console_on(game, "player.restoreav health 10000")
                before = self._frames()
                until(ctx, f"[both] keep playing after the {self.last}",
                      lambda: dict(before=before, now=self._frames()), rules.progress, 20)
                orders = ctx.new_lock_orders(known)
                sample(ctx, f"new lock orders after the {self.last}", orders)
                check_lock_orders(ctx, orders)
        finally:
            with cleanup(ctx):
                ctx.console_on("", f"{wolf:X}.kill")
            with cleanup(ctx):
                ctx.remove_host_npc(wolf)

    def expect_same_world(self):
        if problems := self.ctx.check_desync():
            raise self.ctx.failure(f"desync after the {self.last}: " + " | ".join(problems))

    def inventories(self):
        """Each player's bag on its own game."""
        return {who: self.ctx.player_record(who).get("items") for who in rules.PLAYERS}

    def expect_inventories(self, before):
        check(self.ctx, f"players kept their items after the {self.last}", dict(before=before, after=self.inventories()),
              rules.inventory)

    def _loading(self, how):
        self.last = how
        log(f"=== reloads: {how}")

    def _guest_level(self):
        level = self.ctx.player_record("client").get("level")
        if type(level) is not int:
            raise Inconclusive(f"missing guest level before the {self.last}")
        return level

    def _frames(self):
        return dict(host=frame(self.ctx, ""), guest=frame(self.ctx, "client"))

    def _goes_to_inn(self):
        """The harness's coc leaves followers behind. Move this one beside the guest."""
        ctx, npc = self.ctx, self.npc
        ctx.both_go(INN)
        ctx.player_command("", {"cmd": "move_actor", "actor": npc, "position": ctx.my_position("client")})

        def placed():
            actor = ctx.actor_place("", npc)
            return dict(absent=not actor, follower_cell=actor.get("cell"), player_cell=ctx.player_cell(""))

        until(ctx, "the follower is beside the party", placed, same_cell, 15, setup=True)
