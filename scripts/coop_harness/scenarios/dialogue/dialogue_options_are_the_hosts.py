"""The guest can give Brenuin a coin while the party has gold, and neither player can once both purses are empty.

Both menus show the same list and both chats name the guest with its words. The party pays the coin together.
"""
from ...actions.alms import beggar
from ...common import GIVE_COIN_TOPIC


# hand-written: both purses are set to exact amounts, which no recorded play holds
NAME = "dialogue-options-are-the-hosts"
TAGS = ("dialogue", "known-gap", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("features/dialogue:R3", "features/dialogue:R4", "features/dialogue:R6", "party/who-the-player-is:R2", "party/party-payment:R1", "party/party-payment:R4")
TESTS = ("test_dialogue_evidence", "test_dialogue_drives")


def run(ctx):
    with beggar(ctx) as brenuin:
        guest_gives_a_coin(brenuin)
        empty_purses_take_the_coin_off_the_list(brenuin)


def guest_gives_a_coin(brenuin):
    brenuin.party_carries(10)
    before = brenuin.purses()
    brenuin.guest.talks()
    brenuin.guest.expect_offered(GIVE_COIN_TOPIC)
    brenuin.expect_same_list()
    words = brenuin.guest_gives_coin()
    brenuin.expect_heard_by_both()
    brenuin.expect_chat_names_guest(words)
    brenuin.expect_only_guest_blessed()
    brenuin.party_leaves()
    brenuin.expect_party_paid(before)


def empty_purses_take_the_coin_off_the_list(brenuin):
    brenuin.hours_pass()
    brenuin.party_carries(0)
    brenuin.guest.talks()
    brenuin.guest.expect_not_offered(GIVE_COIN_TOPIC)
    brenuin.expect_same_list()
