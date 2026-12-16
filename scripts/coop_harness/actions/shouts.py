"""Two shouts whose effect must cross games: Storm Call's lightning and a killing Unrelenting Force."""
from contextlib import contextmanager

from .combat import (
    black_book, disintegrates, knock_state, learn_force, measured, player_copy, restore_force, shout_settings, visibility,
)
from .magic import frame, lightning, selected, three_words
from ..checks import magic
from ..checks.combat import expected, frames
from ..common import INSTANCE, OUTDOOR_CELL, STORM_CALL, UNRELENTING_FORCE, UNRELENTING_FORCE_THREE
from ..errors import Inconclusive, cleanup
from ..evidence import until

STORM_CALL_WORDS, STORM_CALL_THREE = (0x6029A, 0x6029B, 0x6029C), 0x1860D


class Storm:
    """The lightning of one player's shout. Every bolt is launched on one game and shown again on the other."""

    def __init__(self, ctx, shouter):
        self.ctx, self.shouter = ctx, shouter
        self.before = lightning(ctx)

    def bolts(self):
        return {key: count - self.before[key] for key, count in lightning(self.ctx).items()}

    def expect_strikes(self, bolts):
        until(self.ctx, f"the {self.shouter}'s storm strikes {bolts} times", self.bolts,
              lambda row: magic.bolts(row, INSTANCE[self.shouter], bolts), 30)

    def passes(self):
        for who in INSTANCE:
            with cleanup(self.ctx):
                self.ctx.console_on(who, "set MAGProjectileStormVar to 0")

    def expect_every_bolt_on_both(self, bolts):
        until(self.ctx, "each game shows every bolt of the other once", self.bolts,
              lambda row: magic.bolts(row, INSTANCE[self.shouter], bolts, stopped=True), 8)


@contextmanager
def open_sky(ctx):
    """Both players stand outdoors in Riverwood."""
    try:
        ctx.scene(at=f"coc {OUTDOOR_CELL}")
        yield
    finally:
        with cleanup(ctx):
            ctx.unstage()


@contextmanager
def storm_called_by(ctx, shouter):
    """All three words of Storm Call, held through a full charge."""
    for word in STORM_CALL_WORDS:
        ctx.console_on(shouter, f"player.teachword {word:X}")
        ctx.console_on(shouter, f"player.unlockword {word:X}")
    for command in (f"addshout {STORM_CALL:X}", f"equipshout {STORM_CALL:X}", "setav shoutrecoverymult 0"):
        ctx.console_on(shouter, f"player.{command}")
    selected(ctx, INSTANCE[shouter], STORM_CALL, "Storm Call is equipped")
    storm = Storm(ctx, shouter)
    try:
        three_words(ctx, INSTANCE[shouter], STORM_CALL_THREE, f"the {shouter} shouts the three words of Storm Call")
        yield storm
    finally:
        storm.passes()


class LyingHost:
    """The host's player on the ground at ten health, within the guest's shout."""

    def __init__(self, ctx, hidden):
        self.ctx, self.hidden = ctx, hidden

    def hit_by_guests_shout(self):
        three_words(self.ctx, "client", UNRELENTING_FORCE_THREE, "the guest shouts the three words of Unrelenting Force")

    def expect_turns_to_ash(self):
        disintegrates(self.ctx, "")

    def expect_game_keeps_running(self):
        start = frame(self.ctx, "")
        until(self.ctx, "the host's game keeps running", lambda: frame(self.ctx, ""),
              lambda now: frames(now, start, 120), 10)

    def expect_comes_back_whole(self):
        until(self.ctx, "the host comes back with its body, opaque and shown as before",
              lambda: visibility(self.ctx.player_snapshot("")), lambda row: magic.opaque(row, self.hidden), 40)


@contextmanager
def host_lying_wounded(ctx):
    """The party has the Black Book reward which turns a weak victim of the shout to ash."""
    copy = player_copy(ctx, "client")
    saved = shout_settings(ctx, "client")
    had_reward = black_book(ctx, "")
    try:
        ctx.console_on("host", "set DLC2BlackBookReward3 to 1")
        until(ctx, "the guest holds the Black Book reward", lambda: black_book(ctx, "client"),
              lambda seen: expected(seen, True, "reward"), 5, setup=True)
        learn_force(ctx, "client")
        ctx.console_on("host", "player.restoreav health 10000")
        ctx.place_before("client", copy, 300, bearing=90)
        selected(ctx, "client", UNRELENTING_FORCE, "Unrelenting Force is equipped")
        knock_state(ctx, "", 0x14, "the host stands before its push", 25, lying=False, setup=True)
        ctx.console_on("host", "player.pushactoraway player 5")
        knock_state(ctx, "", 0x14, "the host lies in its ragdoll", 5, setup=True)
        knock_state(ctx, "client", copy, "the host's copy lies too", 5)
        player = ctx.player_snapshot("")
        hidden = (player.get("mod") or {}).get("body_hidden")
        if type(hidden) is not bool:
            raise Inconclusive("missing body visibility before the shout")
        health = measured((player.get("values") or {}).get("health"), "host health")
        ctx.console_on("host", f"player.damageav health {max(0.0, health - 10):g}")
        yield LyingHost(ctx, hidden)
    finally:
        if not had_reward:
            with cleanup(ctx):
                ctx.console_on("host", "set DLC2BlackBookReward3 to 0")
        restore_force(ctx, "client", saved)
