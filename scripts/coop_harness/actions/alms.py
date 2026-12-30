"""Brenuin asks the party for a coin. The player who gives it receives the Gift of Charity."""
from contextlib import contextmanager

from . import dialogue as talk
from .inventory import purses
from .story import active_spells
from .talks import Speaker, click_together, speaker
from ..checks import dialogue as rules
from ..checks.inventory import after_payment
from ..common import BASELINE_SAVE, BRENUIN, GIFT_OF_CHARITY, GIVE_COIN_INFO, GIVE_COIN_TOPIC
from ..errors import cleanup
from ..evidence import check, until

COIN = 1  # the price of the line


class Beggar(Speaker):
    def party_carries(self, gold):
        self.ctx.set_party_gold(gold)

    def day_passes(self):
        """The coin line waits four hours before it is offered again. A day, as the baseline puts the hour back (reset_world)."""
        self.ctx.console_on("host", "set gamehour to gamehour + 24")

    def purses(self):
        return self.ctx.player_golds()

    def guest_gives_coin(self):
        """Returns the words the guest picks."""
        text = self.guest.expect_offered(GIVE_COIN_TOPIC)["text"]
        self.guest.picks(GIVE_COIN_TOPIC)
        self.expect_says(GIVE_COIN_INFO)
        return text

    def expect_only_guest_blessed(self):
        """The coin's script has run, for the player who gave it."""
        until(self.ctx, "only the guest receives the Gift of Charity",
              lambda: {who: list(active_spells(self.ctx, who)) for who in ("host", "guest")},
              lambda spells: rules.blessed(spells, GIFT_OF_CHARITY, "guest"), 10)

    def expect_party_paid(self, before, price=COIN):
        """The story's price is split between the players. The coin it cannot split is dropped."""
        self.ctx.wait_golds(f"the party pays {price} gold together", after_payment(before, price))

    def expect_chat_names_guest(self, text):
        _, name = self.guest_player()
        for who in ("host", "guest"):
            until(self.ctx, f"[{who}] the chat shows {name} saying {text!r}", lambda: self.ctx.chat(who).get("lines"),
                  lambda lines: rules.spoken(lines, name, text), 5)

    def expect_coin_and_another_line(self):
        rows = check(self.ctx, "Brenuin offers the coin and another line", self.wait_for_both_to_choose(),
                     lambda state: rules.request_options(state, GIVE_COIN_TOPIC), setup=True)["options"]
        return (next(row for row in rows if row["topic"] == GIVE_COIN_TOPIC),
                next(row for row in rows if row["topic"] != GIVE_COIN_TOPIC))

    def guest_highlights(self, line):
        index, _ = self.guest.row(line["info"])
        talk.highlight(self.ctx, "guest", index)
        until(self.ctx, "both players see the same line highlighted", lambda: talk.pair(self.ctx),
              lambda rows: rules.highlights(rows, {"host": index, "guest": index}), 5)

    def players_click_together(self, *, host, guest):
        click_together([(self.host, host["info"], 1), (self.guest, guest["info"], 2)])

    def expect_one_winner(self, before, *, host, guest):
        """Either click may arrive first. Both menus show the line that won."""
        number, _ = self.guest_player()
        won = self.expect_winner(before, {1: host, number: guest})
        until(self.ctx, "both menus show the winning line",
              lambda: {talker.who: talker.clicked_text() for talker in (self.host, self.guest)},
              lambda shown: rules.rendered(shown, won["picked"]), 3)
        return guest if won["target"] == number else host

    def expect_recovered(self, before):
        self.expect_both_can_choose(before, steps=1, seconds=45)

    def expect_paid_once(self, winner, before):
        """The coin costs the party its price. The other line is free."""
        given = winner["topic"] == GIVE_COIN_TOPIC
        if given:
            self.expect_only_guest_blessed()
        self.expect_party_paid(before, COIN if given else 0)


@contextmanager
def beggar(ctx):
    """Brenuin, ready to ask for a coin. The players get their own gold back and lose his blessing."""
    ctx.retry(BASELINE_SAVE)  # the coin waits four hours after an earlier flow gave it, and that clock is put back
    golds = purses(ctx, setup=True)
    try:
        with speaker(ctx, BRENUIN, Beggar) as brenuin:
            yield brenuin
    finally:
        for who in ("host", "guest"):
            with cleanup(ctx):
                ctx.console_on(who, f"player.dispel {GIFT_OF_CHARITY:X}")
        with cleanup(ctx):
            ctx.set_golds(golds, wait=False)
