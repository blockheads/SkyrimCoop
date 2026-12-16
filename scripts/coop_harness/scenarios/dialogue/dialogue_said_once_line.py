"""Hulda says each of her College lines once, so the party is offered the other one the next time.

Brenuin takes one coin and asks for no other until hours have passed.
"""
from ...actions.alms import beggar
from ...actions.spoken_lines import hulda_on_the_college
from ...common import GIVE_COIN_TOPIC


# hand-written: both lines have to be unsaid on both games before the first question
NAME = "dialogue-said-once-line"
TAGS = ("dialogue", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("features/dialogue:R3",)
TESTS = ("test_dialogue_evidence", "test_dialogue_drives")


def run(ctx):
    college_line_is_said_once(ctx)
    coin_line_waits_for_hours(ctx)


def college_line_is_said_once(ctx):
    with hulda_on_the_college(ctx) as hulda:
        hulda.host.stands_far()
        hulda.guest.talks()
        said = hulda.guest_asks_about_college()
        hulda.expect_marked_said(said)
        hulda.expect_same_words(said)
        hulda.party_leaves()

        hulda.guest.talks()
        hulda.host.talks()
        hulda.expect_other_college_line(said)


def coin_line_waits_for_hours(ctx):
    with beggar(ctx) as brenuin:
        brenuin.party_carries(10)
        brenuin.host.stands_far()
        brenuin.guest.talks()
        brenuin.guest_gives_coin()
        brenuin.party_leaves()

        brenuin.guest.talks()
        brenuin.guest.expect_not_offered(GIVE_COIN_TOPIC)
