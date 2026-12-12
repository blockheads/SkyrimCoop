"""Guest creation observations without a running game."""
import unittest
from unittest.mock import Mock, call, patch

from .common import FINISH_NAMING_OK, KHAJIIT_RACE, NAME_ACCEPT, NEW_CHARACTER_NAME, RACE_MENU_DONE_KEY
from .scenarios import create_guest


class CreateGuest(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock()
        self.ctx.failure = AssertionError
        self.ctx.wait_for.side_effect = self.observe
        self.ctx.console_number.return_value = 1
        self.pending = dict(request="abc create 2468", state="creating")
        self.ready = dict(self.pending, world=17, state="ready", transfer=True)
        self.made = dict(ok=True, installed=False, name=NEW_CHARACTER_NAME, race=KHAJIIT_RACE, level=1,
                         gold=0, worn=2, stacks=2, skills="khajiit", perks=[[0x0200D83A, 1]], spells=[0x02012CCC])
        self.joined = dict(self.made, installed=True)

    @staticmethod
    def observe(label, predicate, timeout, **kwargs):
        for _ in range(3):
            if result := predicate():
                return result
        raise AssertionError(label)

    def test_name_and_finish_the_pending_join_without_a_second_request(self):
        ctx = self.ctx
        ctx.start_session.side_effect = [dict(port=2468, world=17), self.pending]
        ctx.menus.return_value = {"HUD Menu"}
        ctx.takes_input.return_value = True
        ctx.race_panel.return_value = 0
        ctx.menu_var.side_effect = [True, 0]
        ctx.selects_race.side_effect = lambda race, identity: self.assertEqual(identity()["race"], race)
        ctx.guest.rpc.side_effect = [dict(race=KHAJIIT_RACE), dict(self.made, perks=[]), self.made]
        creating = dict(session=self.pending, menus=[])
        ctx.player_command.side_effect = [dict(ok=True), creating, creating, dict(session=self.ready), self.joined]
        with patch.object(create_guest.population, "fresh"), \
                patch.object(create_guest.native_save, "wait_world", return_value=17), \
                patch.object(create_guest.arrival, "healthy") as healthy:
            self.assertEqual(create_guest.run(ctx), self.joined)
        self.assertEqual(ctx.start_session.call_args_list, [
            call("", _game=ctx.host), call("create 2468", _game=ctx.guest, until="creating")])
        self.assertEqual(ctx.selects_race.call_args.args[0], KHAJIIT_RACE)
        ctx.tap_key.assert_called_once_with("guest", RACE_MENU_DONE_KEY)
        self.assertEqual(ctx.clicks_box_button.call_args.args[1], FINISH_NAMING_OK)
        ctx.player_command.assert_any_call("guest", {"cmd": "char", "text": NEW_CHARACTER_NAME})
        ctx.move_cursor.assert_called_once_with("guest", NAME_ACCEPT)
        ctx.click.assert_called_once_with("guest")
        self.assertEqual(ctx.console_number.call_args_list, [
            call("guest", "player.getitemcount 3C9FE"), call("guest", "player.getitemcount 3CA00")])
        healthy.assert_called_once_with(ctx)

    def test_host_grants_after_transfer_cannot_complete_creation(self):
        self.ctx.player_command.side_effect = [dict(session=self.pending, menus=[]), dict(session=self.ready, menus=[])]
        self.ctx.guest.rpc.side_effect = [dict(self.made, spells=[]), self.joined]
        with self.assertRaisesRegex(AssertionError, "before observing DLC1Init"):
            create_guest.created(self.ctx, self.pending["request"])

    def test_installed_character_must_retain_both_exact_grants_and_the_created_sheet(self):
        for change in (dict(perks=[[0x0200D83A, 2]]), dict(perks=[[0x0200D83B, 1]]), dict(spells=[0x02012CCD]),
                       dict(name="Prisoner"), dict(race=0x13746), dict(level=2), dict(skills="host"),
                       dict(worn=1), dict(stacks=3)):
            with self.subTest(change=change), self.assertRaises(AssertionError):
                create_guest.check_guest(self.ctx, self.made, self.joined | change)

    def test_two_other_worn_pieces_or_duplicate_shoes_do_not_pass(self):
        for counts in ([0, 0], [1, 2]):
            self.ctx.console_number.side_effect = counts
            with self.subTest(counts=counts), self.assertRaisesRegex(AssertionError, "starter item"):
                create_guest.check_guest(self.ctx, self.made, self.joined)
