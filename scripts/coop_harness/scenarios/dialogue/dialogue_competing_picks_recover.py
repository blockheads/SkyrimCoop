"""Both players click a different line of Brenuin's at the same moment, the guest with a double click.

He answers one of them, once. Both menus show that line, then the same usable list, and both players can leave.
"""
from ...actions.alms import beggar


# hand-written: both clicks have to land in the same moment, from pointers already on their lines
NAME = "dialogue-competing-picks-recover"
TAGS = ("dialogue", "restart")
FIXTURE = "baseline"
REQUIREMENTS = ("features/dialogue:R5", "general/own-game-first:R4", "general/once:R1")
TESTS = ("test_dialogue_evidence", "test_dialogue_drives")


def run(ctx):
    with beggar(ctx) as brenuin:
        brenuin.party_carries(10)
        before = brenuin.purses()
        brenuin.guest.talks()
        brenuin.host.talks()
        coin, other = brenuin.expect_coin_and_another_line()
        brenuin.guest_highlights(coin)

        step = brenuin.step()
        brenuin.players_click_together(host=other, guest=coin)
        winner = brenuin.expect_one_winner(step, host=other, guest=coin)
        brenuin.expect_recovered(step)
        brenuin.expect_paid_once(winner, before)
        brenuin.expect_recovered(step)
        brenuin.party_leaves()
