"""Replay the two guest pickups and the late-save Take All without a game."""
import unittest
from unittest.mock import Mock, call, patch

from .actions.repro import ReproActions
from .checks import items
from .errors import Inconclusive, TestFailure as Failure
from .scenarios import party_items as party
from .test_live_oracles import wait


class PartyItems(unittest.TestCase):
    def test_host_removal_needs_a_second_pickup_and_four_real_zeroes(self):
        for remaining, verdict in ((0, "PASS"), (1, "FAIL"), (None, "INCONCLUSIVE")):
            ctx = Mock(failure=Failure, wait_for=wait, cleanup_errors=[])
            ctx.player_copy.return_value = 42

            def carried(game, holder, item):
                if ctx.console_on.called:
                    return remaining if game == "client" and holder == 42 else 0
                return int(ctx.player_command.call_count in (1, 3))

            ctx.item_count.side_effect = carried
            # The guest sees a new twin after the drop. The host sees the original reference.
            refs = [[], [], [61], [], [51], [62], [], [], []]
            with (self.subTest(remaining=remaining), patch.object(party, "alias_places", return_value=51),
                  patch.object(party, "loose_of", side_effect=refs)):
                if remaining == 0:
                    party.scenario_alias_item_guest_drops(ctx)
                else:
                    with self.assertRaisesRegex(Failure, "RemoveItem.*client copy") as caught:
                        party.scenario_alias_item_guest_drops(ctx)
                    self.assertEqual(caught.exception.verdict, verdict)
                self.assertEqual(ctx.player_command.call_args_list, [
                    call("client", {"cmd": "activate", "object": 61}),
                    call("client", {"cmd": "drop", "item": party.BUCKET}),
                    call("client", {"cmd": "activate", "object": 62})])
                self.assertEqual(ctx.console_on.call_args_list, [
                    call("", "player.removeitem 747FB 1"), call("", "resetquest 39645")])
                self.assertFalse(ctx.cleanup_errors)

    def test_an_unprepared_quest_stops_before_the_guest_loots(self):
        ctx = Mock(failure=Failure, wait_for=wait, cleanup_errors=[])
        ctx.expect = ReproActions.expect.__get__(ctx)
        ctx.item_count.return_value = 0
        ctx.quest_stage.return_value = 0
        with self.assertRaisesRegex(Inconclusive, "MS13 stage 10"):
            party.scenario_arvels_journal_guest_loots(ctx)
        ctx.take.assert_not_called()
        ctx.unstage.assert_called_once()

    def test_one_guest_take_advances_both_journals_and_tags_both_claws(self):
        for fault, message in (("", ""), ("stage", "guest.*30"), ("host", "host.*tagged"), ("guest", "guest.*tagged")):
            ctx = Mock(failure=Failure, wait_for=wait, cleanup_errors=[])
            ctx.expect = ReproActions.expect.__get__(ctx)
            ctx.quest_stage.side_effect = [10, 10, 30, 30] + [40, 30 if fault == "stage" else 40] * 3
            ctx.item_count.side_effect = lambda game, holder, item: int(ctx.take.called)
            ctx.item_stacks.return_value = [dict(item=0x39654, name="[Q] Arvel's Journal", count=1)]
            ctx.game.side_effect = {"": Mock(), "client": Mock()}.__getitem__
            for game, who in (("", "host"), ("client", "guest")):
                claw = dict(item=party.CLAW, name="" if fault == who else "[Q] Golden Claw", count=1)
                ctx.game(game).rpc.return_value = dict(ok=True, stacks=[claw])
            with self.subTest(fault=fault):
                if fault:
                    with self.assertRaisesRegex(Failure, message) as caught:
                        party.scenario_arvels_journal_guest_loots(ctx)
                    self.assertNotIsInstance(caught.exception, Inconclusive)
                else:
                    party.scenario_arvels_journal_guest_loots(ctx)
                ctx.take.assert_called_once_with("client", "arvel")
                ctx.unstage.assert_called_once()
                self.assertFalse(ctx.cleanup_errors)

    def test_wrong_journal_tag_survives_an_unreadable_other_bag(self):
        guest = dict(count=1, stacks=[dict(name="Arvel's Journal", count=1)])
        self.assertIn("guest journal stacks", " ".join(items.journal(dict(host=None, guest=guest))))
