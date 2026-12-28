"""One enchanted, tempered and renamed sword, dropped by one player and picked up by the other."""
from contextlib import contextmanager
import math
import time

from .inventory import guest_record
from ..checks import PLAYERS, compare_each, inventory as rules, Missing
from ..checks.inventory import counts, equals
from ..common import HEIRLOOM, INSTANCE, IRON_SWORD
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..pace import PACE, played

WATCH_SECONDS = 10


@contextmanager
def enchanted_sword(ctx, *, carried_by):
    """The player carries the sword. Swords made here leave both bags and both worlds at the end."""
    start = ctx.heirloom_start()
    try:
        sword = EnchantedSword(ctx, carried_by, *start)
        ctx.player_command(carried_by, {"cmd": "give_item", **HEIRLOOM})
        sword.expect_carried_by(carried_by, setup=True)
        yield sword
    finally:
        with cleanup(ctx):
            ctx.put_back_heirlooms(*start)


class EnchantedSword:
    def __init__(self, ctx, dropper, loose, swords, heirlooms):
        self.ctx = ctx
        self.dropper, self.other = dropper, "guest" if dropper == "host" else "host"
        self.loose = {who: loose[INSTANCE[who]] for who in PLAYERS}
        self.carried = {who: heirlooms[INSTANCE[who]] for who in PLAYERS}
        # The host's record counts every iron sword in the guest's bag.
        self.recorded = until(ctx, "the host's record agrees with the guest's swords",
                              lambda: guest_record(ctx, IRON_SWORD),
                              lambda n: equals(n, swords["client"], "guest record"), 10, setup=True)
        self.refs = {}

    def expect_carried_by(self, holder, *, setup=False):
        """Each player's bag on its own game, and the host's record of the guest's."""
        expected = {who: self.carried[who] + (who == holder) for who in PLAYERS}
        expected["record"] = self.recorded + (holder == "guest")
        until(self.ctx, f"the sword is carried by {holder or 'nobody'}", self._bags,
              lambda row: counts(row, expected), 10, setup=setup)

    def _bags(self):
        return dict({who: self.ctx.heirlooms(who) for who in PLAYERS}, record=guest_record(self.ctx, IRON_SWORD))

    def drop(self):
        ref = self.ctx.player_command(self.dropper, {"cmd": "drop", "item": IRON_SWORD}).get("object")
        if type(ref) is not int or not ref:
            raise Inconclusive("drop returned no sword reference")
        self.refs = {self.dropper: ref}
        check(self.ctx, f"[{self.dropper}] the dropped sword kept its extra data",
              self.ctx.item_stacks(self.dropper, ref), lambda row: rules.dropped(row, HEIRLOOM))

    def expect_one_in_each_world(self):
        """The dropper keeps its own, the other game makes one, and both keep the enchantment, temper and name."""
        ctx = self.ctx

        def appeared():
            ref = ctx.new_loose_sword(self.other, self.loose[self.other])
            return [] if ref is None else [ref]

        self.refs[self.other] = until(ctx, f"[{self.other}] one new iron sword lies in the world", appeared,
                                      rules.has_ref, 10)[0]
        for who in PLAYERS:
            until(ctx, f"[{who}] the sword is still enchanted, tempered and named",
                  lambda: ctx.item_stacks(who, self.refs[who]), lambda row: rules.dropped(row, HEIRLOOM), 5)
        # A duplicate could follow the answer to the drop.
        ctx.settled(self.refs["host"])
        check(ctx, "one dropped sword in each world", self._new_swords(),
              lambda row: compare_each(PLAYERS, lambda who: equals(row[who], [self.refs[who]], f"{who} new swords")))

    def _new_swords(self):
        return {who: sorted(set(self.ctx.loose_swords(who)) - self.loose[who]) for who in PLAYERS}

    def expect_rests_in_the_same_place(self):
        """Keep the two extremes of a ten second watch, including any fall followed by a snap back."""
        ctx, other = self.ctx, self.other
        rest = until(ctx, f"[{self.dropper}] the sword rests",
                     lambda: ctx.body_of(self.dropper, self.refs[self.dropper]), rules.resting, 10)["position"]
        until(ctx, f"[{other}] shows it where it rests", lambda: ctx.body_of(other, self.refs[other]),
              lambda body: rules.near_rest(body, rest), 10)
        watch = dict(rest=rest, farthest=rest, lowest=rest, at=0, samples=0)
        start = played()
        while True:
            elapsed = played() - start
            try:
                body = ctx.body_of(other, self.refs[other])
                position = rules.point((body or {}).get("position"), "sword position")
            except (Missing, Inconclusive) as error:
                check(ctx, "the sword stayed put before the lost reading", watch, rules.drift)
                raise Inconclusive(f"lost the sword at {elapsed:.1f}s: {error}") from error
            watch["samples"] += 1
            if position[2] < watch["lowest"][2]:
                watch["lowest"] = position
            if math.dist(position, rest) > math.dist(watch["farthest"], rest):
                watch.update(farthest=position, at=elapsed)
            if elapsed >= WATCH_SECONDS:
                break
            PACE.watch(ctx.games)
            time.sleep(min(0.1, WATCH_SECONDS - elapsed))
        check(ctx, f"[{other}] the sword stayed at rest for {WATCH_SECONDS} s", watch, rules.drift)

    def pick_up(self, taker):
        self.ctx.activate_on(taker, self.refs[taker])

    def expect_gone_from_both_worlds(self):
        until(self.ctx, "no dropped sword is left in either world", self._new_swords,
              lambda row: compare_each(PLAYERS, lambda who: equals(row[who], [], f"{who} new swords")), 10)
