"""The guest's conversation and trade with Belethor in his shop."""
from contextlib import contextmanager

from .inventory import purses
from .menus import BARTER, buy_first, close, expect_speech, shop_menus, speech
from .physics import place_before
from ..checks import actors, dialogue, menus as rules
from ..checks.inventory import equals, menu_state
from ..common import HOME_CELL, TAB_KEY
from ..errors import cleanup
from ..evidence import check, until

STORE, BELETHOR = "WhiterunBelethorsGeneralGoods", 0x1A672


@contextmanager
def belethors_counter(ctx):
    """The guest stands before Belethor with gold to spend. Everyone's own gold returns at the end."""
    gold = None
    try:
        ctx.both_go(STORE)
        until(ctx, "Belethor is loaded", lambda: ctx.actor_state("host", BELETHOR).get("placement", {}).get("has_3d"),
              lambda value: equals(value, True, "merchant 3D"), 15, setup=True)
        subject = until(ctx, "Belethor has a session id", lambda: ctx.host_npc_state(BELETHOR).get("session_id"),
                        actors.assigned, 10, setup=True)
        copy = ctx.copy_of("guest", subject)
        gold = purses(ctx, setup=True)
        ctx.set_party_gold(max(gold[""], 10000))
        place_before(ctx, "guest", copy, 110)
        until(ctx, "Belethor has faded in", lambda: ctx.actor_state("guest", copy).get("mod", {}).get("fade_state"),
              lambda value: equals(value, 0, "fade state"), 10, setup=True)
        yield Counter(ctx, copy)
    finally:
        with cleanup(ctx):
            close(ctx, "guest", BARTER)
        with cleanup(ctx):
            ctx.close_dialogues()
        if gold is not None:
            with cleanup(ctx):
                ctx.set_golds(gold)
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


class Counter:
    def __init__(self, ctx, copy):
        self.ctx, self.copy = ctx, copy

    def guest_greets(self):
        self.ctx.activate_on("guest", self.copy)

    def guest_asks_to_trade(self):
        state = until(self.ctx, "Belethor offers his goods", lambda: self.ctx.dialogue("guest"),
                      lambda row: dialogue.talking(row, self.copy) + rules.merchant_offer(row), 30)
        self.speech = speech(self.ctx, "guest")
        topic = next(option["topic"] for option in state["options"] if "sale" in option["text"].lower())
        self.ctx.pick_with_keys("guest", topic)

    def menus(self):
        row = shop_menus(self.ctx, "guest")
        if isinstance(row["other"], list) and BARTER in row["other"]:
            check(self.ctx, "the other player opened barter", row["other"],
                  lambda names: menu_state(names, BARTER, False))
        return row

    def expect_only_guest_shops(self):
        until(self.ctx, "only the guest opens barter", self.menus, rules.merchant_menus, 15)

    def guest_buys(self):
        buy_first(self.ctx, "guest")

    def expect_only_guest_gains_speech(self):
        expect_speech(self.ctx, "guest", self.speech)

    def guest_closes_shop(self):
        self.ctx.tap_key("guest", TAB_KEY)
        until(self.ctx, "Tab leaves both barter menus closed", self.menus,
              lambda row: rules.menu_stacks(row, BARTER, {"trader": False, "other": False}), 10)

    def expect_conversation_continues(self):
        """The returned conversation is still Belethor's and takes another choice."""
        until(self.ctx, "the returned conversation takes another choice", lambda: self.ctx.dialogue("guest"),
              lambda row: dialogue.talking(row, self.copy) + dialogue.pick_ready(row), 15)

    def guest_says_goodbye(self):
        self.ctx.close_dialogues()

    def expect_same_scene(self):
        until(self.ctx, "Belethor's scene is the same on both games", self.scenes, rules.scenes, 5)

    def scenes(self):
        # Query 37247 resolves the scene in effect on a copy.
        def read(game, form):
            reply = self.ctx.game(game).rpc({"cmd": "actor", "actor": form}) or {}
            if reply.get("ok") is not True:
                return dict(error=reply.get("error", "actor unavailable"))
            actor = reply.get("actor") or {}
            return dict(scene=(actor.get("ai_state") or {}).get("scene"),
                        process=(actor.get("mod") or {}).get("process_level"))

        return dict(original=f"{BELETHOR:X}", copy=f"{self.copy:X}", owner=read("host", BELETHOR),
                    guest={f"{form:X}": read("guest", form) for form in sorted({BELETHOR, self.copy})})

    def expect_goodbye_finished(self):
        until(self.ctx, "Belethor finishes his goodbye on both games",
              lambda: {who: self.ctx.actor_state(who, form).get("ai", {}).get("talking")
                       for who, form in (("host", BELETHOR), ("guest", self.copy))}, rules.goodbye, 10)
