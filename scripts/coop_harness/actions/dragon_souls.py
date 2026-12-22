"""A dragon the party kills, whose soul goes to each of them."""
from contextlib import contextmanager

from .actors import discard_spawn, spawn_session
from .combat import actor_dead
from .party_aggro import player_on_host
from .pickup import PLAYERS
from .story import script_frames
from ..checks import story
from ..checks.story import expected
from ..common import ENC_DRAGON
from ..errors import Inconclusive
from ..evidence import check, until


@contextmanager
def grounded_dragon(ctx):
    """One dragon on the host, gone again afterwards. Skyrim puts off a flying dragon's death until it
    lands, so this one is placed disabled and grounded before its AI first runs."""
    placed = ctx.script_answer("host", "ObjectReference", "PlaceAtMe", [{"form": ENC_DRAGON}, 1, False, True], on=0x14)
    if not placed:
        raise Inconclusive("PlaceAtMe placed no dragon")
    npc = placed["form"]
    try:
        beast = Dragon(ctx, npc)
        for order in ("setallowflying 0", "enable"):
            ctx.console_on("host", f"{npc:08X}.{order}")
        yield beast
    finally:
        discard_spawn(ctx, npc)


class Dragon:
    def __init__(self, ctx, npc):
        self.ctx, self.npc = ctx, npc
        self.killer = self.copy = None
        self.before = self.souls()

    def souls(self):
        return {who: self.ctx.dragon_souls(who) for who in PLAYERS}

    def killed_by(self, who):
        """The kill names the player. Both then stand where its soul reaches."""
        self.killer = player_on_host(self.ctx, who)
        session = spawn_session(self.ctx, self.npc)
        self.ctx.script_call("host", "Actor", "Kill", [{"form": self.killer}], on=self.npc)
        actor_dead(self.ctx, "host", self.npc, "the dragon dies", 10)
        self.copy = self.ctx.copy_of("guest", session)
        self.ctx.place_before("host", self.npc, 400)
        self.ctx.place_before("guest", self.copy, 400)

    def expect_soul_for_both(self):
        """The light streams to the players on both screens, and each gains one soul in the end."""
        shown = {who: set() for who in PLAYERS}

        def during():
            shown["host"].update(art_objects(self.ctx, "host", {self.npc, 0x14, self.killer}))
            shown["guest"].update(art_objects(self.ctx, "guest", {self.copy, 0x14}))
            return dict(art={who: sorted(art) for who, art in shown.items()}, souls=self.souls())

        gained = until(self.ctx, "both players gain a soul", during, lambda row: story.souls(row["souls"], self.before), 60)
        until(self.ctx, "the dragon's death sequence ends",
              lambda: script_frames(self.ctx, "MQKillDragonScript.DeathSequence"),
              lambda frames: expected(frames, [], "death sequence frames"), 30)
        check(self.ctx, "each gained one soul and both screens showed the streams", dict(art=gained["art"], souls=self.souls()),
              lambda row: story.absorption(row, self.before, self.copy))


def art_objects(ctx, who, references):
    for ref in references:
        effects = ctx.player_command(who, {"cmd": "reference_effects", "form": ref}).get("effects")
        if not isinstance(effects, list):
            raise Inconclusive(f"no effects reading for {ref:X}")
        for effect in effects:
            if type(effect.get("shader")) is not bool:
                raise Inconclusive("unknown reference effect type")
            if not effect["shader"]:
                art = tuple(effect.get(key) for key in ("form", "target", "aim_target"))
                if any(type(field) is not int for field in art):
                    raise Inconclusive(f"incomplete absorb art {art}")
                yield art
