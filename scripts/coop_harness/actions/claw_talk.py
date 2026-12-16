"""Lucan asks for his golden claw. Only the player who carries it can hand it in."""
from contextlib import contextmanager

from . import dialogue as talk
from .inventory import purses, remove_surplus
from .talks import Speaker
from ..checks import dialogue as rules, inventory
from ..common import (CLAW_FOUND_LINES, CLAW_TOPIC, GOLDEN_CLAW, GOLDEN_CLAW_QUEST, LUCAN, LUCAN_TROUBLE_TOPIC,
                      NO_CLAW_LINE)
from ..errors import cleanup
from ..evidence import check, until

PLAYER = 0x14


class ClawOwner(Speaker):
    LONGEST_LINE = 90

    def guest_asks_about_trouble(self):
        """He starts his long answer. Every line he and his copy start is counted from here."""
        self.ctx.voice_log_mark()
        self.guest.picks(LUCAN_TROUBLE_TOPIC)
        until(self.ctx, "Lucan answers", lambda: self.ctx.dialogue("host"),
              lambda state: [] if rules.field(state, "current_info") else ["no current INFO"], 10)

    def guest_leaves_and_returns(self):
        self.guest.leaves()
        talk.activate(self.ctx, "guest", self.copy)

    def expect_lines_voiced_once(self):
        """Once his answer is over, the copy has started every voice file exactly as often as the host's Lucan."""
        wait_claw_options(self.ctx)
        starts = {who: dict(self.ctx.voice_starts(who, form)) for who, form in (("host", LUCAN), ("guest", self.copy))}
        check(self.ctx, "Lucan's copy starts every voice file exactly as often as the host", starts, rules.voice_starts)

    def guest_returns_claw(self):
        self.guest.picks(CLAW_TOPIC, found_line(wait_claw_options(self.ctx)))

    def expect_quest_advanced(self):
        until(self.ctx, "both games move MS13 past stage 60",
              lambda: {who: self.ctx.quest_stage(who, GOLDEN_CLAW_QUEST) for who in ("host", "guest")},
              rules.stages, 20)

    def expect_both_answers(self):
        """Both menus list the claw holder's answer and the empty-handed one. Returns those lines in that order."""
        wait_claw_options(self.ctx, both=True)
        state = check(self.ctx, "both answers are on the shared list", self.expect_same_list(),
                      lambda row: rules.claw_offers(row, CLAW_TOPIC, CLAW_FOUND_LINES, NO_CLAW_LINE))
        return found_line(state), NO_CLAW_LINE

    def expect_says_for_guest(self, info, before):
        _, line = self.guest.row(info)
        number, _ = self.guest_player()
        self.expect_winner(before, {number: line})

    def expect_guest_keeps_claw(self):
        check(self.ctx, "the guest still carries the claw", claws(self.ctx),
              lambda row: inventory.counts(row, {"host": 0, "guest": 1}))

    def expect_claw_handed_in(self):
        until(self.ctx, "the claw leaves the guest's bag and the host gets none", lambda: claws(self.ctx),
              lambda row: inventory.counts(row, {"guest": 0, "host": 0}), 20)


def claws(ctx):
    return {who: ctx.item_count(who, PLAYER, GOLDEN_CLAW) for who in ("host", "guest")}


def expect_claw_lines(ctx, holder=None):
    """Read personal goods on their owners. Judge both candidates on the host using live forms."""
    copy = ctx.client_on_host()

    def read():
        return {who: dict(count=ctx.item_count(who, PLAYER, GOLDEN_CLAW),
                          info=ctx.judged_line("host", CLAW_TOPIC, LUCAN, player))
                for who, player in (("host", PLAYER), ("guest", copy))}

    until(ctx, f"both bags and Lucan's lines agree on the claw holder ({holder})", read,
          lambda rows: rules.claw_lines(rows, holder, CLAW_FOUND_LINES, NO_CLAW_LINE), 10)


@contextmanager
def lucan_awaits_claw(ctx):
    """Lucan on the stage, with the quest at his question and the claw in the guest's bag alone."""
    golds = purses(ctx, setup=True)
    check(ctx, "start without a golden claw", claws(ctx),
          lambda row: inventory.counts(row, {"host": 0, "guest": 0}), setup=True)
    copy = ctx.stage_host_npc(LUCAN)
    try:
        ctx.console_on("host", f"{LUCAN:08X}.setrestrained 1")
        ctx.freeze("host", LUCAN, False)
        if not ctx.quest_running("host", GOLDEN_CLAW_QUEST):
            talk.start_claw(ctx, GOLDEN_CLAW_QUEST)
        ctx.console_on("host", "setstage MS13 60")
        ctx.console_on("guest", f"player.additem {GOLDEN_CLAW:X} 1")
        expect_claw_lines(ctx, "guest")
        yield ClawOwner(ctx, LUCAN, copy)
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
        with cleanup(ctx):
            ctx.console_on("host", f"{LUCAN:08X}.setrestrained 0")
        with cleanup(ctx):
            ctx.release_host_npc(LUCAN)
        for who in ("host", "guest"):
            with cleanup(ctx):
                remove_surplus(ctx, who, GOLDEN_CLAW)
        with cleanup(ctx):
            ctx.console_on("host", "stopquest MS13")
        with cleanup(ctx):
            ctx.set_golds(golds, wait=False)


def wait_claw_options(ctx, *, both=False):
    return until(ctx, "Lucan offers both claw lines" if both else "Lucan offers a turn-in line",
                 lambda: ctx.dialogue("client"),
                 lambda r: rules.claw_offers(r, CLAW_TOPIC, CLAW_FOUND_LINES, NO_CLAW_LINE if both else None), 90)


def found_line(row):
    return next(o["info"] for o in row["options"] if o["topic"] == CLAW_TOPIC and o["info"] in CLAW_FOUND_LINES)
