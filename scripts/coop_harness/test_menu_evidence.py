"""Offline counterexamples for native menu flags, clock, list and sale observations."""
import json
import unittest
from unittest.mock import Mock, call, patch

from .actions.dialogue import DialogueActions
from .checks import Missing, menus as rules
from .common import ACTIVATE_KEY, DOWN_KEY, MENU_RIGHT_KEY, TAB_KEY
from .errors import Inconclusive, TestFailure as Failure
from .scenarios import menus


def wait(label, poll, seconds, *, explain=None):
    if result := poll():
        return result
    raise Failure(f"{label} ({explain() if explain else seconds})")


def status(stamina, hour):
    return {"world": {"20": {"values": {"stamina": stamina}}}, "game": {"time": {"hour": hour}}}


class LiveMenu(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        self.host, self.guest = Mock(), Mock()
        self.ctx.game.side_effect = lambda game: self.guest if game else self.host
        self.ctx.menus.return_value = {"Journal Menu"}
        self.live = dict(flags=0, pauses=0)
        self.ctx.menu_flags.return_value = self.live

    def test_host_reads_stamina_and_time_in_one_status_per_poll(self):
        self.host.read_status.side_effect = [status(0, 23), status(5.1, 23), status(6, 0)]
        menus.assert_live(self.ctx, "", "Journal Menu")
        self.assertEqual(self.host.read_status.call_args_list, [call(live=True)] * 3)
        self.guest.read_status.assert_not_called()
        self.assertEqual(self.ctx.menu_flags.call_count, 3)
        row = self.ctx.observe.call_args.kwargs["row"]
        self.assertEqual(row, dict(self.live, stamina=6, hour=0))

    def test_guest_stamina_needs_the_host_clock_even_if_guest_time_advances(self):
        self.host.read_status.side_effect = [status(50, 9)] * 3
        self.guest.read_status.side_effect = [status(10, 11), status(16, 13), status(18, 14)]
        with self.assertRaisesRegex(Failure, "host clock"):
            menus.assert_live(self.ctx, "client", "Journal Menu")
        self.assertEqual(self.host.read_status.call_count, 3)
        self.assertEqual(self.guest.read_status.call_count, 3)

    def test_clock_wait_keeps_the_menu_live_and_stops_on_the_first_violation(self):
        for broken in (dict(flags=None, pauses=0), dict(flags=0, pauses=1), dict(flags=32, pauses=0)):
            with self.subTest(broken=broken):
                self.host.read_status.side_effect = [status(10, 10), status(20, 10), status(22, 11)]
                self.ctx.menu_flags.reset_mock()
                self.ctx.menu_flags.side_effect = [self.live, self.live, broken, self.live]
                with self.assertRaisesRegex(Failure, "closed|pauses") as failure:
                    menus.assert_live(self.ctx, "", "Journal Menu")
                self.assertNotIsInstance(failure.exception, Inconclusive)
                self.assertEqual(self.ctx.menu_flags.call_count, 3)
                self.assertTrue(any(event.kwargs.get("row") == broken for event in self.ctx.observe.call_args_list))

    def test_valid_five_point_gain_is_short_missing_stamina_is_inconclusive(self):
        self.host.read_status.side_effect = [status(10, 12), status(15, 13)]
        with self.assertRaisesRegex(Failure, "gain over 5") as result:
            menus.assert_live(self.ctx, "", "Journal Menu")
        self.assertNotIsInstance(result.exception, Inconclusive)
        self.host.read_status.side_effect = [status(10, 12), status(None, 13)]
        with self.assertRaisesRegex(Inconclusive, "stamina"):
            menus.assert_live(self.ctx, "", "Journal Menu")

    def test_every_freeze_bit_and_independent_pause_count_are_reported(self):
        self.assertEqual(len(rules.running(dict(flags=0x1000021, pauses=1))), 2)
        self.assertTrue(rules.running(dict(flags=None)))
        with self.assertRaises(Missing):
            rules.running(dict(pauses=0))
        with self.assertRaises(Missing):
            rules.running(dict(flags=0))
        self.assertFalse(rules.paused(dict(flags=1, pauses=1)))
        self.assertEqual(len(rules.paused(self.live)), 2)

    def test_both_difficulty_fields_are_judged_in_the_write_response(self):
        self.assertFalse(rules.difficulty(dict(difficulty=0, preference=0), 0))
        self.assertEqual(len(rules.difficulty(dict(difficulty=1, preference=2), 0)), 2)
        with self.assertRaises(Missing):
            rules.difficulty(dict(difficulty=0), 0)

    def test_map_requires_the_model_and_world_controls(self):
        self.assertFalse(rules.model(dict(camera=0, first_person_hidden=False), False))
        self.assertEqual(len(rules.model(dict(camera=8, first_person_hidden=True), False)), 2)
        with self.assertRaises(Missing):
            rules.model(dict(camera=0, first_person_hidden=None))
        self.assertFalse(rules.world_map(dict(local_map=False, takes_input=True)))
        self.assertEqual(len(rules.world_map(dict(local_map=True, takes_input=False))), 2)

    def test_world_view_uses_the_same_native_reply_for_view_and_controls(self):
        self.ctx.map_status.return_value = dict(ok=True, local_map=False, map_ready=True)
        self.host.read_status.return_value = dict(menus=["HUD Menu", "MapMenu", "Cursor Menu"])
        self.assertTrue(menus.world_map(self.ctx, ""))
        self.host.read_status.return_value = dict(menus=["MapMenu", "Fader Menu"])
        self.assertFalse(menus.world_map(self.ctx, ""))
        self.ctx.map_status.return_value = dict(ok=True, local_map=False)
        with self.assertRaisesRegex(Inconclusive, "map_ready"):
            menus.world_map(self.ctx, "")
        self.assertEqual(self.ctx.map_status.call_count, 3)
        self.ctx.map_takes_input.assert_not_called()

    def test_known_pause_or_closed_journal_wins_over_a_gap_in_the_other_field(self):
        self.assertTrue(rules.running(dict(flags=0x20)))
        self.assertTrue(rules.running(dict(pauses=1)))
        self.assertTrue(rules.journals(dict(host=None, guest=[])))
        self.assertTrue(rules.merchant_menus(dict(trader=None, other=["BarterMenu"])))

    def test_lock_and_journal_checks_need_both_readings(self):
        self.assertFalse(rules.locks(dict(host=dict(locked=False), guest=dict(locked=False)), False))
        with self.assertRaises(Missing):
            rules.locks(dict(host=dict(locked=False), guest=None), False)
        self.assertEqual(len(rules.locks(dict(guest=dict(has_lock=False, locked=False, lock_level=0)), True)), 3)
        self.assertFalse(rules.journals(dict(host=["Journal Menu"], guest=["Journal Menu"])))
        self.assertEqual(len(rules.journals(dict(host=[], guest=[]))), 2)
        self.assertFalse(rules.height(dict(position=[1, 0, 301]), 100, 200, falling=False))
        self.assertTrue(rules.height(dict(position=[1, 0, 180]), 100, 80, falling=True))

    def test_save_checks_include_overwrites_deletions_and_unrelated_files(self):
        before = {"old.ess": 11}
        self.assertFalse(rules.saves(dict(before=before, after=before), True))
        self.assertEqual(len(rules.saves(dict(before=before, after={"new.ess": 22}), True)), 2)
        host = dict(before=before, after={"old.ess": 12}, saved="old.ess")
        self.assertFalse(rules.saves(host, False))
        self.assertTrue(rules.saves(dict(host, saved="other.ess"), False))


class ShopAndChest(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
        self.host, self.guest = Mock(), Mock()
        self.ctx.game.side_effect = lambda game: self.guest if game else self.host

    @staticmethod
    def actor(scene, process=0):
        return dict(ok=True, actor=dict(ai_state=dict(scene=scene), mod=dict(process_level=process)))

    def test_guest_auto_close_precedes_enable_and_the_actual_lid_comparison(self):
        ctx = self.ctx
        ctx.menus.return_value = set()
        ctx.menu_var.return_value = 2
        ctx.ref_enabled.return_value = False
        self.guest.read_status.return_value = dict(menus=[])
        node = dict(position=[0, 0, 0], rotate=[1, 0, 0, 0, 1, 0, 0, 0, 1])
        chest = dict(has_3d=True, hidden=False, open_state=menus.DOOR_CLOSED, pose={"Lid": node})
        ajar = dict(chest, pose={"Lid": dict(node, rotate=[1, 0, 0, 0, .99, -.116, 0, .116, .99])})
        ctx.world_state.side_effect = [{menus.SMALL_CHEST: ref} for ref in (chest, ajar)]
        with self.assertRaisesRegex(Failure, "lid turned") as caught:
            menus.disable_open_chest(ctx, "client")
        self.assertNotIsInstance(caught.exception, Inconclusive)
        ctx.tap_key.assert_not_called()
        ctx.assert_has_calls([call.console_on("", "C2CE8.enable"), call.world_state("", [menus.SMALL_CHEST]),
                              call.world_state("client", [menus.SMALL_CHEST])])
        saved = json.loads(json.dumps(ctx.observe.call_args.kwargs))
        compare = lambda row: rules.chest_lid(row, menus.DOOR_CLOSED, menus.reference_differences, menus.pose_difference)
        self.assertEqual(compare(saved["row"]), saved["differences"])
        self.assertFalse(compare(dict(host=chest, guest=chest)))
        self.assertIn("guest chest absent", " ".join(compare(dict(host=chest, guest={"absent": True}))))
        with self.assertRaisesRegex(Missing, "guest chest pose"):
            compare(dict(host=chest, guest=dict(chest, pose={})))

    def test_chest_is_reenabled_even_when_the_guest_menu_does_not_close(self):
        ctx = self.ctx
        ctx.menus.return_value = set()
        ctx.menu_var.return_value = 2
        self.guest.read_status.return_value = dict(menus=["ContainerMenu"])
        with self.assertRaisesRegex(Failure, "when the chest is disabled"):
            menus.disable_open_chest(ctx, "client")
        self.assertEqual(ctx.console_on.call_args_list, [call("", "C2CE8.disable"), call("", "C2CE8.enable")])
        ctx.world_state.assert_not_called()

    def test_scene_uses_gameplay_on_owner_copy_and_original_once_per_form(self):
        self.host.rpc.return_value = self.actor(23)
        self.guest.rpc.side_effect = [self.actor(24), self.actor(25)]
        row = menus.merchant_scenes(self.ctx, 71, 72)
        self.host.rpc.assert_called_once_with({"cmd": "actor", "actor": 71})
        self.assertEqual(self.guest.rpc.call_args_list,
                         [call({"cmd": "actor", "actor": ref}) for ref in (71, 72)])
        self.assertEqual(len(rules.scenes(json.loads(json.dumps(row)))), 2)
        row["guest"]["47"]["scene"] = 23
        self.assertEqual(len(rules.scenes(row)), 1)
        row["guest"]["48"]["scene"] = 23
        self.assertFalse(rules.scenes(row))
        del row["guest"]["48"]
        with self.assertRaises(Missing):
            rules.scenes(row)
        row["guest"]["47"]["scene"] = 0
        self.assertTrue(rules.scenes(row))

    def test_real_zero_scene_is_distinct_from_lost_actor_process_or_reading(self):
        self.host.rpc.return_value = self.guest.rpc.return_value = self.actor(0)
        row = menus.merchant_scenes(self.ctx, 71, 71)
        self.assertFalse(rules.scenes(row))
        self.guest.rpc.assert_called_once_with({"cmd": "actor", "actor": 71})
        for reply in (None, dict(ok=False), self.actor(None), self.actor(0, -1),
                      dict(ok=True, actor=dict(mod=dict(runtime={}))), self.actor(False)):
            self.guest.rpc.return_value = reply
            with self.subTest(reply=reply), self.assertRaises(Missing):
                rules.scenes(menus.merchant_scenes(self.ctx, 71, 71))

    def test_returned_merchant_must_match_the_speaker_and_take_another_choice(self):
        state = dict(menu=True, speaker=71, swf=dict(state=1, allow_progress=1), speaker_talking=False)
        self.ctx.dialogue.return_value = state
        menus.merchant_return(self.ctx, "", 71)
        self.ctx.dialogue.return_value = dict(state, speaker=99, speaker_talking=True)
        with patch("coop_harness.scenarios.dialogue_repro.evidence_folder"), patch(
                "coop_harness.scenarios.dialogue_repro.capture", side_effect=OSError("capture")):
            with self.assertRaisesRegex(Failure, "speaker.*talking"):
                menus.merchant_return(self.ctx, "", 71)
        self.assertEqual(len(self.ctx.cleanup_errors), 1)

    def test_guest_purchase_press_and_quantity_confirmation_remain_separate(self):
        self.host.read_status.return_value = dict(menus=["HUD Menu"])
        self.guest.read_status.return_value = dict(menus=["BarterMenu"])
        for prompt in (True, False):
            self.ctx.tap_key.reset_mock()
            self.ctx.menu_var.side_effect = [1.0, 2.0, 7.0, prompt]
            self.ctx.skill.side_effect = [(20, 1), (31, 0)]
            menus.buy(self.ctx, "client", dict(trader=(30, 9), other=(20, 1)))
            keys = [MENU_RIGHT_KEY, ACTIVATE_KEY] + ([0x1C] if prompt else [])
            self.assertEqual(self.ctx.tap_key.call_args_list, [call("client", key) for key in keys])

    def test_wrong_player_or_vanished_shop_fails_before_a_second_purchase(self):
        self.assertEqual(len(rules.purchase(dict(trader=[1, 2], other=[1, 3]), dict(trader=[1, 2], other=[1, 2]))), 2)
        self.host.read_status.return_value = dict(menus=[])
        self.guest.read_status.return_value = dict(menus=["BarterMenu"])
        with self.assertRaisesRegex(Failure, "trader.*other player"):
            menus.buy(self.ctx, "", dict(trader=(30, 0), other=(20, 0)))
        self.ctx.tap_key.assert_not_called()
        self.assertEqual(self.host.read_status.call_count, 1)
        self.assertEqual(self.guest.read_status.call_count, 1)

    def test_missing_quantity_observation_cannot_dispatch_buy_again(self):
        self.host.read_status.return_value = dict(menus=["BarterMenu"])
        self.guest.read_status.return_value = dict(menus=[])
        self.ctx.menu_var.side_effect = [1, 2, 6, None]
        with self.assertRaises(Inconclusive):
            menus.buy(self.ctx, "", dict(trader=(30, 0), other=(20, 0)))
        self.assertEqual(self.ctx.tap_key.call_args_list, [call("", MENU_RIGHT_KEY), call("", ACTIVATE_KEY)])

    def test_highlight_must_move_to_the_named_row_before_the_next_input(self):
        start = [2.0, "Gold", "$Sweet Roll (2)", 0.0, "Gold"]
        self.ctx.menu_var.side_effect = [*start, 1.0, "$Sweet Roll (2)"]
        DialogueActions.select_entry(self.ctx, "client", "ContainerMenu", "items", "sweet roll")
        self.ctx.tap_key.assert_called_once_with("client", DOWN_KEY)
        self.ctx.menu_var.side_effect = [*start, None]
        self.ctx.tap_key.reset_mock()
        with self.assertRaises(Inconclusive):
            DialogueActions.select_entry(self.ctx, "client", "ContainerMenu", "items", "sweet roll")
        self.ctx.tap_key.assert_called_once_with("client", DOWN_KEY)
        self.ctx.menu_var.side_effect = [1, "Gold"]
        with self.assertRaisesRegex(Failure, "absent"):
            DialogueActions.select_entry(self.ctx, "client", "ContainerMenu", "items", "sweet roll")

    def test_live_chest_distinguishes_empty_missing_text_and_closed_menu(self):
        self.host.read_status.return_value = dict(menus=["ContainerMenu"])
        self.ctx.menu_var.side_effect = [1.0, "Sweet Roll (2)", 0, None, 1, None]
        self.assertTrue(menus.listed(self.ctx, "", "ContainerMenu", "Sweet Roll"))
        self.assertFalse(menus.listed(self.ctx, "", "ContainerMenu", "Sweet Roll"))
        for _ in range(2):
            with self.assertRaises(Inconclusive):
                menus.listed(self.ctx, "", "ContainerMenu", "Sweet Roll")
        self.host.read_status.return_value = dict(menus=[])
        with self.assertRaisesRegex(Failure, "closed"):
            menus.listed(self.ctx, "", "ContainerMenu", "Sweet Roll")

    def test_host_stay_and_reopen_guest_stay_and_guest_reopen(self):
        for game, then in (("", ("stay", "reopen")), ("client", ("stay",)), ("client", ("reopen",))):
            ctx = Mock(wait_for=wait, failure=Failure, cleanup_errors=[])
            ctx.actor_state.return_value = dict(placement=dict(has_3d=True), mod=dict(fade_state=0), ai=dict(talking=False))
            ctx.host_npc_state.return_value = dict(session_id=12)
            ctx.copy_of.return_value = 72
            ctx.party_gold.return_value = 10
            ctx.carried_gold.return_value = {"host player": 10, "client player": 10, "client copy": 10, "host copy": 10}
            ctx.dialogue.return_value = dict(speaker=72 if game else 0x1A672, menu=True, speaker_talking=False,
                                             swf=dict(state=1, allow_progress=1),
                                             options=[dict(topic=5, info=6, text="For sale")])
            ctx.menus.return_value = set()
            stacks = [dict(trader=["BarterMenu"], other=[]), dict(trader=[], other=[])]
            ctx.game.return_value.rpc.return_value = self.actor(0)
            with patch.object(menus, "shop_menus", side_effect=stacks * (1 + len(then))), \
                    patch.object(menus, "buy") as buy:
                menus.barter_speech(ctx, game, then)
            self.assertEqual(buy.call_count, len(then) + 1)
            self.assertEqual(ctx.activate_on.call_count, 1 + then.count("reopen"))
            self.assertEqual(ctx.pick_with_keys.call_count, 1 + len(then))
            self.assertEqual(ctx.tap_key.call_args_list, [call(game, TAB_KEY)] * (1 + len(then)))
            self.assertFalse(ctx.cleanup_errors)
