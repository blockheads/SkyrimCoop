"""The guest buys from Belethor twice in one conversation, says goodbye and comes back for more.

Only the guest shops and learns Speech. The conversation goes on after each visit to his goods.
"""
from ...actions.belethor import belethors_counter


# hand-written: real keys carry one live conversation through barter and back
NAME = "dialogue-guest-barter-return-accepts-choice"
TAGS = ("barter", "dialogue", "gate", "inventory", "menus", "restart")
FIXTURE = "baseline"
REQUIREMENTS = ("features/dialogue:R5", "party/each-players-own:R5", "party/each-players-own:R8", "features/dialogue:R1")
TESTS = ("test_menu_evidence",)


def run(ctx):
    with belethors_counter(ctx) as counter:
        counter.guest_greets()
        guest_buys_something(counter)
        counter.expect_conversation_continues()
        guest_buys_something(counter)
        guest_leaves(counter)

        counter.expect_goodbye_finished()
        counter.guest_greets()
        guest_buys_something(counter)
        guest_leaves(counter)


def guest_buys_something(counter):
    counter.guest_asks_to_trade()
    counter.expect_only_guest_shops()
    counter.guest_buys()
    counter.expect_only_guest_gains_speech()
    counter.guest_closes_shop()


def guest_leaves(counter):
    counter.guest_says_goodbye()
    counter.expect_same_scene()
