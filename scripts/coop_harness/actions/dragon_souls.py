"""A dragon the party kills, whose soul goes to each of them."""
from contextlib import contextmanager

from .actors import spawn_session
from .party_aggro import player_on_host
from .story import script_frames
from .physics import discard
from ..checks import PLAYERS, story
from ..checks.story import expected
from ..common import ENC_DRAGON
from ..errors import Inconclusive
from ..evidence import check, until


@contextmanager
def slain_dragon(ctx, killer):
    """One dragon that `killer` kills on the ground, gone again afterwards. Skyrim puts off a flying dragon's death until
    it lands, so this one is placed disabled and grounded before its AI first runs. One whose AI runs before its model is
    there takes off all the same (28890): another takes its place."""
    for _ in range(3):
        placed = ctx.script_answer("host", "ObjectReference", "PlaceAtMe", [{"form": ENC_DRAGON}, 1, False, True], on=0x14)
        if not placed:
            raise Inconclusive("PlaceAtMe placed no dragon")
        npc = placed["form"]
        try:
            for order in ("setallowflying 0", "enable"):
                ctx.console_on("host", f"{npc:08X}.{order}")
            beast = Dragon(ctx, npc, spawn_session(ctx, npc))
            if beast.dies_by(killer):
                yield beast
                return
        finally:
            discard(ctx, "", npc)
    raise Inconclusive("three dragons took off")


def flying(state1):
    """The fly state: bits 18 to 20 of ActorState's first flags (docs/re/systems/actor-state.md)."""
    return type(state1) is int and state1 >> 18 & 7 != 0


class Dragon:
    def __init__(self, ctx, npc, session):
        self.ctx, self.npc, self.session = ctx, npc, session
        self.killer = self.copy = None
        self.before = self.souls()

    def souls(self):
        return {who: self.ctx.dragon_souls(who) for who in PLAYERS}

    def dies_by(self, who):
        """The kill names the player. Both then stand where its soul reaches. False when it took off instead."""
        self.killer = player_on_host(self.ctx, who)
        self.ctx.script_call("host", "Actor", "Kill", [{"form": self.killer}], on=self.npc)

        def fate():
            row = self.ctx.actor_snapshot("host", self.npc)
            return dict(dead=(row.get("state") or {}).get("dead"),
                        state1=((row.get("mod") or {}).get("runtime") or {}).get("state1"))

        end = until(self.ctx, "the dragon dies", fate,
                    lambda row: [] if flying(row["state1"]) else expected(row["dead"], True, f"{self.npc:X} dead"), 10)
        if end["dead"] is not True:
            return False
        self.copy = self.ctx.copy_of("guest", self.session)
        self.ctx.place_before("host", self.npc, 400)
        self.ctx.place_before("guest", self.copy, 400)
        return True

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
