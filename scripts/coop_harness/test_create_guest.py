"""Guest creation observations without a running game."""
import unittest
from unittest.mock import Mock, call, patch

from .common import FINISH_NAMING_OK, KHAJIIT_RACE, NAME_ACCEPT, NEW_CHARACTER_NAME, RACE_MENU_DONE_KEY
from .actions import create_guest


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

    def join(self, *, session=None, offered=(), key="000000000000000b"):
        """Pick New character with nothing but the rendered creator answering."""
        ctx = self.ctx
        ctx.takes_input.return_value = True
        ctx.race_panel.return_value = 0
        ctx.menu_var.side_effect = [True, 0]
        ctx.selects_race.side_effect = lambda race, identity: self.assertEqual(identity()["race"], race)
        ctx.guest.rpc.side_effect = [dict(race=KHAJIIT_RACE), dict(self.made, perks=[]), self.made]
        ctx.player_record.return_value = dict(key=key)
        creating = dict(session=self.pending, menus=[])
        ctx.player_command.side_effect = [dict(ok=True), creating, creating, dict(session=session or self.ready)]
        with patch.object(create_guest, "_begin_join", return_value=(self.pending["request"], 2468)) as begin, \
                patch.object(create_guest, "_pick_visible", return_value=(dict(kind="new"), list(offered))) as pick, \
                patch.object(create_guest.native_save, "wait_world", return_value=17) as world:
            made = create_guest.joins_as_new_character(ctx)
        # The session's earlier joins took seat two: this admission's seat is whichever the host gives.
        world.assert_called_once_with(ctx, seat=None)
        begin.assert_called_once_with(ctx, choose=True)
        self.assertEqual(pick.call_args.args[3], "new")
        return made

    def test_name_and_finish_the_pending_join_without_a_second_request(self):
        ctx = self.ctx
        self.assertEqual(self.join(), self.made)
        ctx.start_session.assert_not_called()
        self.assertEqual(ctx.selects_race.call_args.args[0], KHAJIIT_RACE)
        ctx.tap_key.assert_called_once_with("guest", RACE_MENU_DONE_KEY)
        self.assertEqual(ctx.clicks_box_button.call_args.args[1], FINISH_NAMING_OK)
        ctx.player_command.assert_any_call("guest", {"cmd": "char", "text": NEW_CHARACTER_NAME})
        ctx.move_cursor.assert_called_once_with("guest", NAME_ACCEPT)
        ctx.click.assert_called_once_with("guest")

    def test_a_replaced_admission_another_world_or_no_transfer_is_not_this_join(self):
        for change in (dict(request="old create 2468"), dict(world=18), dict(transfer=False)):
            with self.subTest(change=change), self.assertRaisesRegex(AssertionError, next(iter(change))):
                self.join(session=self.ready | change)

    def test_the_created_character_cannot_take_an_offered_id(self):
        with self.assertRaisesRegex(AssertionError, "offered key"):
            self.join(offered=[dict(kind="kept", key="000000000000000b")])

    def entered(self, joined):
        self.ctx.player_command.side_effect = [joined]
        with patch.object(create_guest.arrival, "healthy") as healthy:
            create_guest.expect_entered_as_made(self.ctx, self.made)
        healthy.assert_called_once_with(self.ctx)

    def test_both_players_animate_once_the_created_sheet_and_clothes_arrive(self):
        self.entered(self.joined)
        self.assertEqual(self.ctx.console_number.call_args_list, [
            call("guest", "player.getitemcount 3C9FE"), call("guest", "player.getitemcount 3CA00")])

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
                self.entered(self.joined | change)

    def test_two_other_worn_pieces_or_duplicate_shoes_do_not_pass(self):
        for counts in ([0, 0], [1, 2]):
            self.ctx.console_number.side_effect = counts
            with self.subTest(counts=counts), self.assertRaisesRegex(AssertionError, "starter item"):
                self.entered(self.joined)
