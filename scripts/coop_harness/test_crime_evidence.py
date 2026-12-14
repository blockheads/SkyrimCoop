"""Replay crime observations and exercise the registered inputs without either game."""
import json
import unittest
from contextlib import nullcontext
from unittest.mock import Mock, call, patch

from .checks import Missing, arrest, crime
from .errors import GameCrash, Inconclusive, TestFailure
from .scenarios import arrest_repro as inn, crime as story
from .session import Session


def twice(description, predicate, seconds, *, explain):
    if not predicate() and not predicate():
        raise TestFailure(f"{description} after {seconds}s: {explain()}")


def charge(violent=0, nonviolent=25, enemy=True):
    return dict(ok=True, bounty=[dict(faction=story.WHITERUN, violent=violent, nonviolent=nonviolent, enemy=enemy)])


def arrived(cell):
    return dict(cell=cell, others=["42"], has_3d=True, world_ready=True, player_id=1, menus=["HUD Menu"],
                kill_camera=False)


class CrimeEvidence(unittest.TestCase):
    def setUp(self):
        self.ctx = Session()
        self.addCleanup(self.ctx.close)
        for game in self.ctx.games:
            game.rpc = Mock(side_effect=AssertionError("unexpected RPC"))
            game.read_status = Mock(side_effect=AssertionError("unexpected status"))
        self.ctx.observe = Mock()
        self.ctx.wait_for = twice
        self.ctx.refresh_handles = Mock()
        self.ctx.resolve = Mock(side_effect=lambda name, who: {"npc": 99, "guest_player": 42, "host_player": 20}[name])

    def test_native_eyes_and_party_bounty_keep_the_recorded_shapes_and_reject_gaps(self):
        ctx = self.ctx
        meter = dict(ok=True, in_combat=True, level=-10, stealth=23.8, seeing=0, sources=[{}])
        ctx.host.rpc.side_effect = [meter, charge(5), dict(ok=True, bounty=[]), None, charge(False)]
        ctx.guest.rpc.side_effect = [dict(meter, in_combat=False, level=2), dict(ok=True, bounty=[]),
                                    dict(ok=False, error="unavailable")]
        self.assertEqual(ctx.eyes(), {
            "host": dict(level=-10, stealth=23.8, seeing=0, in_combat=True, shows=77),
            "guest": dict(level=2, stealth=23.8, seeing=0, in_combat=False, shows=100)})
        self.assertEqual(ctx.party_bounty(), {"host": {"267EA": [5, 25]}, "guest": {}})
        for read in (ctx.party_bounty, ctx.eyes, ctx.party_bounty):
            with self.assertRaises(Inconclusive):
                read()
        with self.assertRaises(Missing):
            crime.bounties(dict(bounty=charge()["bounty"] * 2))

    def test_matching_totals_do_not_prove_the_same_charges_or_a_seen_theft(self):
        rows = dict(host={"A": [1, 2], "B": [0, 0]}, guest={"A": [0, 3]})
        self.assertEqual(crime.party_minimum(rows, 3), [])
        self.assertEqual(len(crime.agreed(rows)), 2)
        self.assertEqual(len(crime.hold_amounts(rows, 10, (0, 0))), 2)
        rows["guest"] = rows["host"].copy()
        self.assertEqual(crime.agreed(rows), [])
        self.assertEqual(crime.one_fine(rows["guest"]), [])
        self.assertTrue(crime.one_fine({"A": [0, 2], "B": [4, 0]}))
        self.assertTrue(crime.agreed(dict(host={}, guest={})))
        self.assertEqual(crime.hold_amounts(dict(host={}, guest={}), 10, (0, 0)), [])

    def test_trespass_needs_both_flags_in_one_read_and_keeps_a_cleanup_failure_separate(self):
        ctx = self.ctx
        ctx.player_copy = Mock(return_value=42)
        ctx.crime_command = Mock(side_effect=[dict(owner=7), dict(flag=True, trespass=False),
                                             dict(flag=False, trespass=True)])
        ctx.player_command = Mock(side_effect=[{}, TestFailure("restore failed")])
        with self.assertRaisesRegex(TestFailure, "flag False") as outcome:
            story.guest_trespass_state(ctx)
        self.assertEqual(outcome.exception.verdict, "FAIL")
        self.assertEqual(ctx.crime_command.call_count, 3)
        saved = ctx.observe.call_args.kwargs
        self.assertEqual(crime.trespass(saved["row"], True), saved["differences"])
        self.assertEqual(str(ctx.cleanup_errors[0]), "restore failed")
        ctx.player_command.side_effect = None
        ctx.crime_command.side_effect = [dict(owner=40), dict(flag=True, trespass=True), dict(flag=False, trespass=False)]
        story.guest_trespass_state(ctx)
        self.assertEqual([c.args[1]["owner"] for c in ctx.player_command.call_args_list[-3:]], [story.ORGNAR, 7, 40])

    def test_enemy_flag_and_actor_reaction_are_independent_of_the_amount(self):
        self.assertEqual(crime.pardon(charge(0, 0), story.WHITERUN, True), [])
        self.assertEqual(crime.pardon(dict(bounty=[]), story.WHITERUN, False), [])
        self.assertEqual(len(crime.charged(charge(0, 0, False), story.WHITERUN, hostile=True)), 2)
        self.assertEqual(crime.charged(charge(10), story.WHITERUN, hostile=True), [])
        self.assertEqual(len(crime.enemy(dict(reaction=0, hostile=False))), 2)
        result = dict(reaction=1, hostile=True, crime_faction=story.WHITERUN)
        self.ctx.crime_command = Mock(side_effect=[dict(result, hostile=False), result])
        self.assertEqual(self.ctx.expect_enemy("npc"), result)
        self.assertEqual(self.ctx.crime_command.call_count, 2)

    def test_package_target_uses_the_same_snapshot_as_combat_and_no_actor_is_not_peace(self):
        ctx = self.ctx
        ctx.host.read_status.side_effect = [dict(world={"20": {}, "99": {"ai": dict(combat_target=0, package_target=42)}})]
        self.assertEqual(ctx.expect_target("npc"), {"target": 42})
        ctx.host.read_status.assert_called_once_with(live=True)
        self.assertTrue(crime.target(dict(absent=True), 0))
        with self.assertRaises(Missing):
            crime.target({}, 0)
        self.assertEqual(crime.target(dict(combat_target=0), 0), [])
        self.assertTrue(crime.target(dict(combat_target=20, package_target=42), 42))

    def test_warning_needs_real_counts_and_judges_the_bounty_immediately_after_return(self):
        ctx = self.ctx
        ctx.item_count = Mock(side_effect=[None, 1, None, 1])
        ctx.party_bounty = Mock(return_value={"host": {}, "guest": {}})
        with self.assertRaises(Inconclusive):
            ctx.expect_given_back("64B36", "npc")
        ctx.party_bounty.assert_not_called()
        ctx.item_count.side_effect = [1, 0, 0, 2]
        self.assertEqual(ctx.expect_given_back("64B36", "npc"), dict(carried=0, held=2))
        ctx.item_count.side_effect = [0, 1]
        ctx.party_bounty.return_value = {"host": {"A": [0, 3]}, "guest": {}}
        with self.assertRaisesRegex(TestFailure, "host bounty 3"):
            ctx.expect_given_back("64B36", "npc")

    def test_warning_timeout_never_reorders_the_read_or_replaces_a_crash(self):
        ctx = self.ctx
        ctx.crime_command = Mock(side_effect=[dict(warnings=0), dict(warnings=1), dict(warnings=2), GameCrash("lost")])
        with self.assertRaisesRegex(TestFailure, "warnings 1"):
            ctx.expect_warnings(2, 5)
        self.assertEqual(ctx.expect_warnings(2), {"warnings": 2})
        with self.assertRaises(GameCrash):
            ctx.expect_warnings(2, 5)

    def test_new_host_line_is_the_one_compared_even_when_more_messages_arrive(self):
        ctx = self.ctx
        line = "5 bounty added to Whiterun"
        ctx.player_command = Mock(side_effect=[dict(shown=2, messages=["old", line]),
                                               dict(shown=1, messages=[line]), dict(shown=2, messages=[line, line])])
        self.assertEqual(ctx.expect_bounty_message(dict(host=1, guest=1)), {"line": line})
        self.assertEqual([c.args[0] for c in ctx.player_command.call_args_list], ["", "client", "client"])
        with self.assertRaises(Missing):
            crime.new_lines({"shown": 4, "messages": []}, 1)

    def test_stop_scene_dispatched_once_and_each_papyrus_answer_read_once(self):
        ctx = self.ctx
        ctx.player_command = Mock(side_effect=[dict(id=1), dict(id=2), dict(id=3)])
        ctx.host.rpc.side_effect = [dict(ok=True, done=True, value=value) for value in (None, True, False)]
        self.assertEqual(ctx.stop_scene("BCF05"), {"scene": "BCF05", "playing": False})
        self.assertEqual([c.args[1]["function"] for c in ctx.player_command.call_args_list],
                         ["Stop", "IsPlaying", "IsPlaying"])
        self.assertEqual([c.args[0]["id"] for c in ctx.host.rpc.call_args_list], [1, 2, 3])

    def test_take_all_needs_an_actual_list_and_distinguishes_a_closed_menu_from_a_lost_read(self):
        ctx = self.ctx
        ctx.activate_on = Mock()
        ctx.tap_key = Mock()
        ctx.menu_var = Mock(side_effect=[None, None, None, None, 0, 2])
        ctx.guest.read_status.side_effect = [dict(menus=[]), dict(menus=[]), None, dict(menus=["ContainerMenu"])]
        with self.assertRaisesRegex(TestFailure, "ContainerMenu open") as closed:
            story.take_all(ctx, "client", "Take All")
        self.assertEqual(closed.exception.verdict, "FAIL")
        with self.assertRaises(Inconclusive):
            story.take_all(ctx, "client", "Take All")
        ctx.tap_key.assert_not_called()
        story.take_all(ctx, "client", "Take All")
        ctx.tap_key.assert_called_once_with("client", story.TAKE_ALL_KEY)
        self.assertEqual(ctx.activate_on.call_count, 3)

    def test_guest_take_all_separates_orgnars_split_stacks_from_the_legitimate_roll(self):
        ctx = self.ctx
        ctx.place_before, ctx.activate_ref, ctx.console_on, ctx.tap_key = Mock(), Mock(), Mock(), Mock()
        ctx.crime_command = Mock(return_value=dict(owner=story.ORGNAR, level=1))
        ctx.menu_var = Mock(return_value=2)
        ctx.container_items = Mock(return_value={story.SWEETROLL: 3})
        ctx.item_count = Mock(side_effect=[3, 1])
        ctx.guest.read_status.side_effect = [dict(session=dict(world_ready=True), player=dict(has_3d=True),
                                                  player_id=2, menus=[], kill_camera=False)]
        plain = dict(item=story.SWEETROLL, count=1, owner=0)
        stolen = dict(plain, owner=story.ORGNAR)
        ctx.item_stacks = Mock(side_effect=[[plain], [plain, stolen, dict(stolen, count=2)], [stolen]])
        with patch.object(story, "face_guest"):
            story.loot_chest(ctx, 99, 42, 0)
        ctx.activate_ref.assert_called_once_with("client", story.SMALL_CHEST, "chest")
        ctx.tap_key.assert_called_once_with("client", story.TAKE_ALL_KEY)
        self.assertEqual(ctx.item_stacks.call_args_list, [call("client", 0x14)] * 2)
        row = json.loads(json.dumps(ctx.observe.call_args.kwargs["row"]))
        self.assertFalse(crime.sweetrolls(row, 1, story.ORGNAR, 3))
        row[-1]["owner"] = 0xABCD
        self.assertIn("ABCD", " ".join(crime.sweetrolls(row, 1, story.ORGNAR, 3)))
        del row[-1]["owner"]
        with self.assertRaisesRegex(Missing, "owner"):
            crime.sweetrolls(row, 1, story.ORGNAR, 3)
        ctx.party_gold, ctx.set_party_gold, ctx.player_command = Mock(return_value=100), Mock(), Mock()
        ctx.party_bounty = Mock(return_value=dict(host={}, guest={}))
        with self.assertRaisesRegex(TestFailure, "only unowned.*13479") as caught:
            story.pay_for_loot(ctx, {"267EA": [0, 25]}, 0)
        self.assertEqual(caught.exception.verdict, "FAIL")
        ctx.player_command.assert_called_once_with("client", dict(cmd="crime", action="pay", faction=story.WHITERUN,
                                                                   stolen=True))

    def test_lock_wait_never_reissues_the_attempt_and_a_transient_second_charge_fails(self):
        ctx = self.ctx
        ctx.lock_on, ctx.place_before, ctx.activate_on = Mock(), Mock(), Mock()
        ctx.tap_key = Mock()
        ctx.cell_objects = Mock(return_value={story.SMALL_CHEST: dict(has_lock=True, locked=True, lock_level=25)})
        ctx.guest.read_status.side_effect = [dict(menus=[story.LOCK_MENU])]
        ctx.player_command = Mock(side_effect=[dict(caught=False), dict(caught=True), dict(caught=True)])
        ctx.crime_command = Mock(side_effect=[dict(level=1), charge(), charge(nonviolent=50), charge()])
        charged = crime.ledger(charge())
        ctx.party_bounty = Mock(side_effect=[{"host": charged, "guest": {}}, {"host": charged, "guest": charged}])
        with patch.object(story, "face_guest"), self.assertRaisesRegex(TestFailure, "charged only once"):
            story.pick_lock(ctx, 99, 42, 1)
        self.assertEqual(ctx.party_bounty.call_count, 2)
        self.assertEqual([c.args[1]["action"] for c in ctx.player_command.call_args_list], ["lock_check"] * 3)
        self.assertEqual(ctx.crime_command.call_count, 3)
        self.assertEqual(crime.uncharged({"A": [0, 0]}), [])
        self.assertTrue(crime.uncharged({"A": [1, 0]}))

    def test_guard_fine_uses_the_deciding_charge_and_only_the_offenders_purse(self):
        ctx = self.ctx
        ctx.crime_command = Mock(side_effect=[charge(5, 10), dict(sentence=0)])
        ctx.player_golds = Mock(return_value={"": 100, "client": 200})
        ctx.party_bounty = Mock(return_value={"host": {}, "guest": {}})
        ctx.wait_golds = Mock()
        ctx.pick_with_keys = Mock()
        ctx.player_cell = Mock(side_effect=[111, 222])
        options = [dict(topic=topic, info=1, text=name) for name, topic in story.TOPICS.items()]
        ctx.dialogue = Mock(side_effect=lambda game: dict(menu=True, speaker=2 if game else 1, options=options))
        ctx.voice = Mock(return_value=dict(callback=-1, seconds=0))
        with patch.object(story, "guard_fixture", return_value=nullcontext((1, 2, 42, 0, 111))), \
                patch.object(story, "steal_from_guard"), patch.object(story, "arrived_party", return_value={
                    "host": arrived(222), "guest": arrived(222)}):
            story.guest_guard_fine(ctx)
        ctx.pick_with_keys.assert_called_once_with("client", inn.FINE)
        self.assertEqual(ctx.wait_golds.call_args.args[1], {"": 100, "client": 185})
        self.assertEqual(ctx.player_cell.call_count, 2)
        self.assertEqual(len(arrest.choices([(inn.FINE, 1, "Pay")], story.TOPICS.values())), 2)

    def test_mouse_sweep_selects_the_rendered_topic_once_or_preserves_both_errors(self):
        ctx = self.ctx
        options = [dict(topic=topic, info=1, text=name) for name, topic in story.TOPICS.items()]
        state = dict(options=options, speaker_talking=False, swf=dict(state=1, allow_progress=1))
        selected = dict(swf=dict(cursor_index=0, cursor=inn.FINE))
        ctx.dialogue = Mock(side_effect=[state, selected, state, dict(swf=dict(cursor_index=0, cursor=inn.JAIL))])
        ctx.menu_var = Mock(side_effect=["fine", "jail"])
        ctx.click = Mock()
        with patch.object(inn.mouse, "calibrate", return_value=[1, 1]), patch.object(inn.mouse, "hover") as hover, \
                patch.object(inn, "capture"):
            inn.pick_mouse(ctx, inn.FINE, None, rapid=True)
            self.assertEqual(hover.call_args_list,
                             [call(ctx, "client", i, [1, 1], settle=False) for i in (2, 0, 1, 0)])
            with self.assertRaisesRegex(TestFailure, "highlighted topic.*rendered text"):
                inn.pick_mouse(ctx, inn.FINE, None)
            self.assertTrue(hover.call_args.kwargs["settle"])
        ctx.click.assert_called_once_with("client")
        saved = json.loads(json.dumps(ctx.observe.call_args.kwargs))
        self.assertEqual(arrest.highlight(saved["row"]), saved["differences"])

    def test_native_jail_fine_and_resistance_remain_distinct(self):
        row = dict(destination=0x4A376, state=dict(faction=story.WHITERUN, sentence=1))
        self.assertEqual(arrest.route(row, "jail", story.WHITERUN, cell=0x4A376), [])
        self.assertTrue(arrest.route(row, "resist", story.WHITERUN))
        self.assertEqual(len(arrest.route(row, "fine", inn.RIFT, cell=0x42245)), 2)
        row["state"]["sentence"] = 0
        self.assertEqual(arrest.route(row, "resist", story.WHITERUN), [])
        self.assertEqual(len(arrest.route(row, "jail", inn.RIFT)), 2)
        self.assertEqual(arrest.jailed(dict(host=[0, 0, 0], guest=[0, 0, 100])), [])
        self.assertTrue(arrest.jailed(dict(host=[0, 0, 0], guest=[0, 0, 101])))

    def test_travel_needs_copies_controls_new_frames_and_a_new_world_after_reload(self):
        pair = dict(host=arrived(10), guest=dict(arrived(9), others=[], menus=["Fader Menu"]))
        self.assertEqual(len(arrest.together(pair, 10)), 3)
        self.assertEqual(len(arrest.together(pair, 10, controls=False)), 2)
        pair["guest"] = arrived(10)
        self.assertEqual(arrest.released(dict(sentence=0, views=pair), 8), [])
        restored = dict(views=pair, worlds=dict(host=8, guest=9))
        self.assertEqual(len(arrest.restored(restored, 10, 8)), 2)
        restored["worlds"]["host"] = 9
        self.assertEqual(arrest.restored(restored, 10, 8), [])
        self.assertEqual(len(arrest.drawing(dict(host=4, guest=8), dict(host=1, guest=5))), 2)
        self.assertEqual(arrest.drawing(dict(host=5, guest=9), dict(host=1, guest=5)), [])
