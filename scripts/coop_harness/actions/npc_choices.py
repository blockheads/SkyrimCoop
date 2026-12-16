"""Onmund's enchanted robes, worn by the host's NPC and by the guest's copy of him."""
from contextlib import contextmanager

from .actors import bodies_loaded
from ..checks import Missing, actors
from ..common import ONMUND
from ..errors import cleanup
from ..evidence import check, until

MAGICKA = 25  # ActorValue kMagicka (ActorPools.h)


@contextmanager
def restrained_onmund(ctx):
    """The host's Onmund stands still in his own outfit, in view of both players."""
    npc, _, copy = ctx.spawn_host_npc(ONMUND, restrained=True)
    try:
        bodies_loaded(ctx, npc, copy, "Onmund and his copy finish loading")
        yield Onmund(ctx, npc, copy)
    finally:
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


class Onmund:
    def __init__(self, ctx, npc, copy):
        self.ctx, self.npc, self.copy = ctx, npc, copy

    def expect_robes_fortify_magicka(self):
        until(self.ctx, "[host] Onmund's outfit fortifies his magicka", lambda: magicka(self.ctx, "", self.npc),
              actors.fortified, 10, setup=True)

    def expect_same_magicka(self):
        until(self.ctx, "the copy's permanent and temporary magicka match Onmund's",
              lambda: dict(host=magicka(self.ctx, "", self.npc), guest=magicka(self.ctx, "client", self.copy)),
              actors.magicka, 5)

    def expect_games_agree(self):
        check(self.ctx, "Onmund and his copy agree", self.ctx.check_desync(), lambda problems: problems)


def magicka(ctx, game, actor):
    reply = ctx.game(game).rpc({"cmd": "actor_pools", "actor": actor}) or {}
    pools = reply.get("pools")
    if not reply.get("ok") or not isinstance(pools, list):
        raise Missing(f"[{game or 'host'}] no actor pools for {actor:X}")
    found = [pool for pool in pools if isinstance(pool, dict) and pool.get("index") == MAGICKA]
    if len(found) != 1:
        raise Missing(f"[{game or 'host'}] expected one magicka reading, got {len(found)}")
    return found[0]
