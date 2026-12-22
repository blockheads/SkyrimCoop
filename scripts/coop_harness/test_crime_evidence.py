"""Replay crime observations and exercise the registered inputs without either game."""
import contextlib
import json
import unittest
from types import SimpleNamespace
from unittest.mock import Mock, call, patch

from .checks import Missing, arrest, crime
from .common import TAB_KEY
from .errors import GameCrash, Inconclusive, TestFailure
from .actions import arrest_repro as inn, assault, inn_theft, pickpocket, theft as story
from .offline import polls
from .scenarios.items import guest_lockpick_party_alarm as lockpick
from .session import Session

GUEST, NPC = 42, 99
HOLD = f"{story.WHITERUN:X}"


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
        self.ctx.wait_for = polls(2)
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
        self.assertEqual(len(crime.agreed(rows)), 2)
        self.assertEqual(len(crime.hold_amounts(rows, 10, (0, 0))), 2)
        rows["guest"] = rows["host"].copy()
        self.assertEqual(crime.agreed(rows), [])
        self.assertEqual(crime.one_fine(rows["guest"]), [])
        self.assertTrue(crime.one_fine({"A": [0, 2], "B": [4, 0]}))
        self.assertTrue(crime.agreed(dict(host={}, guest={})))
        self.assertEqual(crime.hold_amounts(dict(host={}, guest={}), 10, (0, 0)), [])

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

    def test_an_unrelated_number_duplicate_or_other_holds_bounty_is_no_match(self):
        wanted = "5 bounty added to Whiterun"
        self.assertFalse(crime.hud_line(["2 gold added", wanted], wanted))
        for lines in (["2 gold added"], [wanted, wanted], ["5 bounty added to The Rift"], ["5 bounty added to "]):
            with self.subTest(lines=lines):
                self.assertTrue(crime.hud_line(lines, wanted))
        self.assertTrue(crime.hud_line(["2 gold added"]))

    def test_stop_scene_dispatched_once_and_each_papyrus_answer_read_once(self):
        ctx = self.ctx
        ctx.player_command = Mock(side_effect=[dict(id=1), dict(id=2), dict(id=3)])
        ctx.host.rpc.side_effect = [dict(ok=True, done=True, value=value) for value in (None, True, False)]
        self.assertEqual(ctx.stop_scene("BCF05"), {"scene": "BCF05", "playing": False})
        self.assertEqual([c.args[1]["function"] for c in ctx.player_command.call_args_list],
                         ["Stop", "IsPlaying", "IsPlaying"])
        self.assertEqual([c.args[0]["id"] for c in ctx.host.rpc.call_args_list], [1, 2, 3])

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

    def test_ivarstead_thefts_stop_at_the_first_bounty(self):
        """Moving the guard once he comes to arrest ends his greeting, and he fights instead."""
        ctx = Mock()
        ctx.dialogue = Mock(return_value=dict(speaker=0, menu=False))  # his menu is not open yet
        bounty = dict(bounty=[dict(faction=inn.RIFT, violent=0, nonviolent=25)])
        ctx.crime_command = Mock(side_effect=lambda game, action, **_: (
            bounty if ctx.activate_on.call_count else dict(bounty=[])) if action == "read" else {})
        with patch.object(inn, "watch_guest") as watched, \
                patch.object(inn, "count_now", return_value=0), patch.object(inn, "until"), patch.object(inn, "capture"):
            inn.steal_until_arrest(ctx, None, 1)
        self.assertEqual(ctx.activate_on.call_count, 1)
        self.assertEqual(watched.call_count, 1)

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

    def test_hold_enemy_flag_and_actor_reaction_are_independent_of_the_amount(self):
        self.assertEqual(crime.flag_alone(charge(0, 0), story.WHITERUN, True), [])
        self.assertEqual(crime.flag_alone(dict(bounty=[]), story.WHITERUN, False), [])
        self.assertTrue(crime.flag_alone(charge(0, 5), story.WHITERUN, True))
        self.assertTrue(crime.charged(charge(0, 0), story.WHITERUN))
        self.assertTrue(crime.flagged(charge(10, enemy=False), story.WHITERUN))
        self.assertEqual(len(crime.enemy(dict(reaction=0, hostile=False))), 2)
        result = dict(reaction=1, hostile=True, crime_faction=story.WHITERUN)
        self.ctx.crime_command = Mock(side_effect=[dict(result, hostile=False), result])
        self.assertEqual(self.ctx.expect_enemy("npc"), result)

    def test_a_witness_without_a_detection_state_has_not_noticed_anyone(self):
        self.assertEqual(crime.unnoticed(dict(known=False)), [])
        self.assertEqual(crime.unnoticed(dict(known=True)), [])
        self.assertEqual(crime.unnoticed(dict(known=True, level=-5)), [])
        self.assertTrue(crime.unnoticed(dict(known=True, level=3)))
        with self.assertRaises(Missing):
            crime.unnoticed({})


class Story(unittest.TestCase):
    """The feature objects against scripted readings from both games."""

    def setUp(self):
        self.ctx = ctx = Mock(cleanup_errors=[])
        ctx.wait_for = polls(2)
        ctx.failure = TestFailure
        ctx.player_copy.return_value = GUEST
        self.clock = 0.0
        patcher = patch.object(story, "time", SimpleNamespace(monotonic=self.now, sleep=self.sleep))
        patcher.start()
        self.addCleanup(patcher.stop)

    def now(self):
        return self.clock

    def sleep(self, seconds):
        self.clock += seconds

    def bounties(self, *pairs):
        self.ctx.party_bounty.side_effect = [dict(host=host, guest=guest) for host, guest in pairs]

    def use_status(self, *worlds):
        self.ctx.game.return_value.read_status.side_effect = [dict(world=world) for world in worlds]

    def take_all_menus(self, *, rolls=0, after="HUD Menu", gold=True):
        entries = ["Gold", "Sweet Roll"] + ["Gold"] * gold + ["Sweet Roll"] * int(rolls > 0)
        self.ctx.menu_var.return_value = 2  # the lists shown
        self.ctx.game.return_value.rpc.return_value = dict(ok=True, value=entries)
        self.ctx.container_items.return_value = {story.SWEETROLL: story.ROLLS, story.GOLD: story.COINS}
        self.ctx.game.return_value.read_status.side_effect = [
            dict(menus=["ContainerMenu"]), dict(menus=["ContainerMenu"]), dict(menus=[after]),
            dict(session=dict(world_ready=True), player=dict(has_3d=True), player_id=1, menus=[], kill_camera=False)]

    def chest(self, rolls=0):
        return story.WatchedChest(self.ctx, NPC, GUEST, story.ORGNAR, rolls)

    def guard(self):
        return story.Arrest(self.ctx, NPC, 7, GUEST, 0, 111)


class Charges(Story):
    def test_the_fine_is_the_bounty_both_games_agree_on(self):
        chest = self.chest()
        self.bounties(({HOLD: [0, 50]}, {}), ({HOLD: [0, 52]}, {HOLD: [0, 52]}))
        self.assertEqual(chest.expect_party_charged(), 52)
        self.assertEqual(chest.hold, story.WHITERUN)

    def test_a_charge_that_never_reaches_the_guest_or_lands_in_two_holds_fails(self):
        self.bounties(*[({HOLD: [0, 50]}, {})] * 2)
        with self.assertRaisesRegex(TestFailure, "host -> guest"):
            self.chest().expect_party_charged()
        both = {HOLD: [0, 50], "2816B": [0, 5]}
        self.bounties((both, both))
        with self.assertRaisesRegex(TestFailure, "one charged faction"):
            self.chest().expect_party_charged()
        wrong = {"2816B": [0, 5]}
        self.bounties((wrong, wrong))
        with self.assertRaisesRegex(TestFailure, "Whiterun bounty") as caught:
            self.guard().expect_party_charged()
        self.assertEqual(caught.exception.verdict, "FAIL")

    def test_a_missing_charge_records_what_the_witness_saw_and_an_unreadable_one_is_a_gap(self):
        self.bounties(*[({}, {})] * 2)
        with patch.object(story, "sight", return_value={"seen": False}) as sight, \
                self.assertRaisesRegex(TestFailure, "host bounty 0") as caught:
            self.chest().expect_party_charged()
        self.assertEqual(caught.exception.verdict, "FAIL")
        sight.assert_called_with(self.ctx, NPC, GUEST)
        self.ctx.party_bounty.side_effect = Inconclusive("no bounty")
        with self.assertRaises(Inconclusive):
            self.chest().expect_party_charged()

    def test_a_charge_that_comes_and_goes_still_fails_and_a_lost_reading_proves_nothing(self):
        self.bounties(({}, {}), ({}, {HOLD: [0, 5]}), ({}, {}))
        with self.assertRaisesRegex(TestFailure, "guest charged"):
            self.chest().expect_no_charge()
        self.ctx.party_bounty.side_effect = [dict(host={}, guest={}), Inconclusive("lost")]
        with self.assertRaisesRegex(Inconclusive, "lost"):
            self.chest().expect_no_charge()
        self.ctx.party_bounty.side_effect = None
        self.ctx.party_bounty.return_value = dict(host={HOLD: [0, 0]}, guest={})
        start = self.clock
        self.chest().expect_no_charge()
        self.assertGreaterEqual(self.clock - start, 2)

    def test_each_player_pays_half_and_the_odd_coin_is_dropped(self):
        self.ctx.wait_golds = lambda *args: Session.wait_golds(self.ctx, *args)
        purses = {"": 500, "client": 600}
        paid = dict(host=474, guest=574, record=574)
        self.ctx.carried_gold.side_effect = [paid, paid]
        self.chest().expect_fine_split(purses, 53)
        self.ctx.screen_marker.assert_called_once_with("host", "guest")
        self.ctx.carried_gold.side_effect = [paid, dict(host=448, guest=548, record=548)]
        with self.assertRaisesRegex(TestFailure, "paid only once.*host purse 448"):
            self.chest().expect_fine_split(purses, 53)
        for wrong in (dict(paid, guest=547, record=547, host=500), dict(paid, record=600), dict(paid, host=448)):
            self.ctx.carried_gold.side_effect = [wrong] * 2
            with self.assertRaises(TestFailure) as caught:
                self.chest().expect_fine_split(purses, 53)
            self.assertEqual(caught.exception.verdict, "FAIL")
        self.ctx.carried_gold.side_effect = [dict(paid, host=None)] * 2
        with self.assertRaises(Inconclusive):
            self.chest().expect_fine_split(purses, 53)
        # One coin would split into nothing, and nobody paying would pass.
        with self.assertRaises(Inconclusive):
            self.chest().expect_fine_split(purses, 1)


class Chest(Story):
    def test_take_all_keeps_orgnars_split_stacks_apart_from_the_guests_own_roll(self):
        ctx = self.ctx
        plain = dict(item=story.SWEETROLL, count=1, owner=0)
        stolen = dict(plain, owner=story.ORGNAR)
        self.take_all_menus(rolls=1)
        ctx.item_count.return_value = 4
        ctx.player_command.return_value = dict(count=4)
        ctx.item_stacks.side_effect = [[plain], [plain, stolen, dict(stolen, count=2), dict(plain, item=1)]]
        self.chest(rolls=1).guest_takes_all()
        ctx.activate_ref.assert_called_once_with("client", story.SMALL_CHEST, "chest")
        ctx.tap_key.assert_called_once_with("client", story.TAKE_ALL_KEY)
        ctx.item_stacks.side_effect = [[plain, stolen]] * 2
        with self.assertRaisesRegex(TestFailure, "by owner.*13479") as caught:
            self.chest(rolls=1).expect_guest_rolls(stolen=0)
        self.assertEqual(caught.exception.verdict, "FAIL")
        with self.assertRaisesRegex(Missing, "owner"):
            crime.sweetrolls([dict(count=1)], 1, story.ORGNAR, 0)

    def test_a_guard_can_catch_a_guest_with_no_plain_roll_and_a_stale_bag_record_fails(self):
        ctx = self.ctx
        self.take_all_menus(after="Dialogue Menu")
        ctx.item_stacks.return_value = [dict(item=story.SWEETROLL, count=3, owner=story.GUARD)]
        ctx.item_count.return_value = 3
        ctx.player_command.return_value = dict(count=3)
        self.guard().guest_takes_all()
        ctx.tap_key.assert_called_once_with("client", story.TAKE_ALL_KEY)
        ctx.item_count.return_value = 1
        ctx.item_stacks.return_value = [dict(item=story.SWEETROLL, count=1, owner=0)]
        with self.assertRaisesRegex(TestFailure, "record 3, expected 1"):
            self.chest(rolls=1).expect_guest_rolls(stolen=0)

    def test_take_all_is_never_pressed_on_a_closed_or_unreadable_menu(self):
        ctx = self.ctx
        for menus, state, verdict in (([], None, "FAIL"), ([], 2, "FAIL"), (None, 2, "INCONCLUSIVE"),
                                      (["ContainerMenu"], None, "INCONCLUSIVE")):
            ctx.menu_var.return_value = state
            ctx.game.return_value.read_status.return_value = dict(menus=menus)
            with self.assertRaises(TestFailure) as caught:
                self.chest().guest_takes_all()
            self.assertEqual(caught.exception.verdict, verdict)
        ctx.tap_key.assert_not_called()

    def test_stock_checks_host_only_and_open_chest_requires_matching_contents_and_menu_rows(self):
        ctx = self.ctx
        stocked = {story.SWEETROLL: story.ROLLS, story.GOLD: story.COINS}
        # Closed guest chest does not sync until opened; stock() must wait on host only.
        ctx.item_count.side_effect = [story.ROLLS, story.COINS]
        ctx.container_items.side_effect = lambda game, _ref: stocked if game == "" else {}
        self.chest().stock()
        ctx.container_items.assert_not_called()

        # Opening the chest must fail before Take All if guest contents or menu rows disagree.
        ctx.game.return_value.read_status.return_value = dict(menus=["ContainerMenu"])
        ctx.menu_var.return_value = 2  # the lists shown
        ctx.game.return_value.rpc.return_value = dict(ok=True, value=["Gold", "Sweet Roll"])
        with self.assertRaisesRegex(TestFailure, "both games show the same chest"):
            self.chest().guest_takes_all()
        ctx.tap_key.assert_not_called()

        # Only the guest's purse appears. The chest's Gold row is missing.
        ctx.item_count.side_effect = None
        ctx.item_count.return_value = story.PURSE
        ctx.container_items.side_effect = lambda _game, _ref: stocked
        with self.assertRaisesRegex(TestFailure, "Gold listed stacks 1, expected 2"):
            self.chest().guest_takes_all()
        ctx.tap_key.assert_not_called()

    def test_an_empty_purse_cannot_explain_a_second_gold_row(self):
        self.take_all_menus()
        ctx = self.ctx
        ctx.game.return_value.read_status.side_effect = None
        ctx.game.return_value.read_status.return_value = dict(menus=["ContainerMenu"])
        ctx.item_count.return_value = 0
        with self.assertRaisesRegex(TestFailure, "Gold listed stacks 2, expected 1"):
            self.chest().guest_takes_all()
        ctx.item_count.assert_called_once_with("client", 0x14, story.GOLD)
        ctx.tap_key.assert_not_called()

    def test_both_players_are_known_criminals(self):
        self.ctx.crime_command.side_effect = [dict(known=True), dict(known=False)]
        with self.assertRaisesRegex(TestFailure, "guest False"):
            self.chest().expect_both_are_criminals()
        self.ctx.crime_command.side_effect = [dict(known=True), {}]
        with self.assertRaises(Inconclusive):
            self.chest().expect_both_are_criminals()

    def test_detection_comes_back_on_after_a_failure(self):
        self.ctx.party_bounty.return_value = dict(host={}, guest={})
        with patch.object(story, "restore") as restore, self.assertRaises(TestFailure):
            with self.chest().nobody_detecting():
                raise TestFailure("charged")
        restore.assert_called_once_with(self.ctx, {})
        self.assertEqual(self.ctx.console_on.call_args_list, [call("", "tdetect")] * 2)


class Lock(Story):
    def setUp(self):
        super().setUp()
        self.locked = {story.SMALL_CHEST: dict(has_lock=True, locked=True, lock_level=25)}
        self.ctx.cell_objects.side_effect = lambda game: self.locked if game else {
            story.SMALL_CHEST: dict(locked=False, lock_level=0)}
        self.ctx.item_count.return_value = 1
        self.ctx.menus.return_value = {"HUD Menu"}

    def menus(self, *rows):
        self.ctx.game.return_value.read_status.side_effect = [dict(menus=row) for row in rows]

    def test_each_try_asks_once_and_only_the_first_is_charged(self):
        chest = self.chest()
        self.menus([story.LOCK_MENU], [])
        self.ctx.crime_command.side_effect = [dict(caught=False), dict(caught=True), dict(caught=True)]
        charged = {HOLD: [0, 5]}
        self.ctx.party_bounty.return_value = dict(host=charged, guest=charged)
        with chest.guest_at_lock():
            chest.guest_tries_lock()
            chest.expect_party_charged()
            chest.expect_next_try_caught()
            chest.guest_tries_lock()
            chest.expect_no_second_charge()
        self.assertEqual(self.ctx.crime_command.call_args_list, [call("client", "lock_check")] * 3)
        self.ctx.tap_key.assert_called_once_with("client", story.ESCAPE_KEY)
        self.assertEqual(self.ctx.lock_on.call_args, call("", story.SMALL_CHEST, False, 0))

    def test_the_guest_waits_for_its_own_chest_to_unlock(self):
        lock = self.locked[story.SMALL_CHEST]
        with self.assertRaises(Inconclusive):
            self.chest().expect_unlocked_for_guest()
        lock.update(locked=False)
        self.chest().expect_unlocked_for_guest()

    def test_the_unseen_theft_requires_the_guest_to_receive_the_stolen_rolls(self):
        self.take_all_menus(gold=False)
        self.ctx.item_count.return_value = 0
        self.ctx.player_command.return_value = dict(count=0)
        self.ctx.item_stacks.return_value = []
        with patch.object(lockpick, "orgnars_chest") as scene:
            chest = scene.return_value.__enter__.return_value
            chest.guest_takes_all.side_effect = self.chest().guest_takes_all
            with self.assertRaisesRegex(TestFailure, "3 stolen ones"):
                lockpick.run(self.ctx)
            self.ctx.tap_key.assert_called_once_with("client", story.TAKE_ALL_KEY)
            chest.expect_no_charge.assert_not_called()

    def test_a_second_charge_fails_even_when_it_is_gone_again(self):
        chest = self.chest()
        chest.charged = {HOLD: [0, 5]}
        once, twice_ = {HOLD: [0, 5]}, {HOLD: [0, 10]}
        self.bounties((once, once), (twice_, once), (once, once))
        with self.assertRaisesRegex(TestFailure, "charged once.*host"):
            chest.expect_no_second_charge()

    def test_an_uncaught_answer_fails_and_a_missing_one_is_a_gap(self):
        self.ctx.crime_command.side_effect = [dict(caught=False), {}]
        with self.assertRaisesRegex(TestFailure, "caught False"):
            self.chest().expect_next_try_caught()
        with self.assertRaises(Inconclusive):
            self.chest().expect_next_try_caught()

    def test_a_menu_that_never_opens_still_gives_the_lock_back(self):
        self.menus([], [])
        self.ctx.menus.side_effect = Inconclusive("no menus")
        with self.assertRaisesRegex(TestFailure, "lock menu opens"):
            with self.chest().guest_at_lock():
                self.fail("the menu is closed")
        self.assertEqual(self.ctx.lock_on.call_args, call("", story.SMALL_CHEST, False, 0))
        self.assertEqual([str(e) for e in self.ctx.cleanup_errors], ["no menus"])


class Arrests(Story):
    def test_guard_choices_are_read_from_the_ready_host_menu(self):
        ctx = self.ctx
        with patch.object(story.dialogue, "wait_open"), patch.object(story.dialogue, "wait_voice"), \
                patch.object(story.dialogue, "ready") as ready:
            ctx.client_shows_hosts_list.side_effect = lambda desc: ready.called
            self.assertTrue(story.guard_dialogue(ctx, NPC, 7, "after greeting"))
            ready.assert_called_once_with(ctx, "")


    def test_assault_and_theft_pay_through_the_guards_shared_dialogue(self):
        for party in (self.chest(), assault.Assault(self.ctx, NPC, GUEST, [])):
            ctx = self.ctx
            ctx.reset_mock()
            ctx.player_cell.return_value = 111
            ctx.force_greet.return_value = True
            ctx.crime_command.return_value = dict(sentence=0)
            choices = [(t, 241070 if t == story.TOPICS["fine"] else 1, "choice") for t in story.TOPICS.values()]
            with patch.object(story, "spawn_npc", return_value=12), \
                    patch.object(story, "npc_copy", return_value=13), \
                    patch.object(assault, "spawn_npc", return_value=12), \
                    patch.object(assault, "npc_copy", return_value=13), \
                    patch.object(story, "guard_dialogue", return_value=choices) as talk, \
                    patch.object(story, "follow_host") as travel:
                party.guest_pays_fine()
            ctx.force_greet.assert_called_once_with("", 12)
            if isinstance(party, assault.Assault):
                ctx.put_player.assert_called_once_with("", ctx.stage_spot())
                ctx.place_before.assert_called_once_with("", 12, 120, bearing=20)
            talk.assert_called_once_with(ctx, 12, 13, "for the guard's arrest")
            ctx.pick_with_keys.assert_called_once_with("client", story.TOPICS["fine"])
            travel.assert_not_called()
            ctx.both_go.assert_not_called()
            ctx.expect_conversation_over.assert_called_once_with()
            ctx.crime_command.assert_not_called()


    def test_a_guard_who_recognizes_the_guest_requires_a_reply_before_payment(self):
        choices = [(t, 1, "choice") for t in story.TOPICS.values()]
        with patch.object(story, "guard_dialogue", side_effect=[
                [(0x2A37F, 213047, "You're making a mistake...")], choices]), \
                patch.object(story.dialogue, "option") as offered:
            self.guard().expect_dialogue_on_both()
        self.ctx.pick_with_keys.assert_called_once_with("client", 0x2A37F)
        offered.assert_called_once_with(self.ctx, "client", story.TOPICS["fine"])

    def test_the_guard_must_offer_every_choice_and_the_guest_picks_one(self):
        guard = self.guard()
        with patch.object(story, "guard_dialogue", side_effect=[[(t, 1, "x") for t in story.TOPICS.values()],
                                                                [(story.TOPICS["fine"], 1, "Pay")]]):
            guard.expect_dialogue_on_both()
            with self.assertRaisesRegex(TestFailure, "267DD.*267DC"):
                guard.expect_dialogue_on_both()
        guard.guest_picks("fine")
        self.ctx.pick_with_keys.assert_called_once_with("client", inn.FINE)

    def test_a_fine_moves_the_party_without_a_sentence(self):
        self.ctx.player_cell.side_effect = [111, 222]
        arrivals = dict(host=arrived(222), guest=arrived(222))
        self.ctx.crime_command.return_value = dict(sentence=0)
        with patch.object(story, "arrived_party", return_value=arrivals):
            self.guard().expect_party_released_by_guard()
            self.ctx.player_cell.side_effect = [222]
            self.ctx.crime_command.return_value = dict(sentence=1)
            with self.assertRaisesRegex(TestFailure, "nobody is sentenced"):
                self.guard().expect_party_released_by_guard()

    def test_jail_holds_both_players_and_lets_both_out(self):
        guard = self.guard()
        self.ctx.player_cell.side_effect = [story.WHITERUN_JAIL]
        self.ctx.crime_command.return_value = dict(sentence=1, faction=story.WHITERUN)
        self.ctx.local_player.return_value = dict(position=[0, 0, 0])
        inside = dict(host=arrived(story.WHITERUN_JAIL), guest=arrived(story.WHITERUN_JAIL))
        with patch.object(story, "arrived_party", return_value=inside):
            guard.expect_party_in_jail()
        guard.party_serves_sentence()
        self.ctx.console_on.assert_called_once_with("", "serveTime")
        self.ctx.crime_command.return_value = dict(sentence=0)
        outside = dict(inside, host=arrived(5))
        with patch.object(story, "arrived_party", side_effect=[outside, outside]), \
                self.assertRaisesRegex(TestFailure, "guest cell"):
            guard.expect_party_released()
        with patch.object(story, "arrived_party", return_value=dict(host=arrived(5), guest=arrived(5))):
            guard.expect_party_released()

    def test_prisoners_in_different_cells_fail(self):
        self.ctx.player_cell.side_effect = [story.WHITERUN_JAIL]
        self.ctx.crime_command.return_value = dict(sentence=1, faction=story.WHITERUN)
        self.ctx.local_player.side_effect = [dict(position=[0, 0, 0]), dict(position=[500, 0, 0])]
        inside = dict(host=arrived(story.WHITERUN_JAIL), guest=arrived(story.WHITERUN_JAIL))
        with patch.object(story, "arrived_party", return_value=inside), self.assertRaisesRegex(TestFailure, "500.0"):
            self.guard().expect_party_in_jail()

    def test_the_guard_goes_for_the_guest_before_the_host(self):
        def world(target):
            return {"20": {}, str(NPC): {"ai": dict(combat_target=target, package_target=0)}}

        self.use_status(world(0), world(GUEST))
        self.guard().expect_guard_fights_guest_first()
        # Settling on the guest afterwards does not undo a first attack on the host.
        self.use_status(world(0x14), {})
        with self.assertRaisesRegex(TestFailure, "first combat target 20"):
            self.guard().expect_guard_fights_guest_first()
        self.use_status({}, {})
        with self.assertRaises(Inconclusive):
            self.guard().expect_guard_fights_guest_first()

    def test_resisting_puts_both_players_in_the_fight(self):
        hostile, fighting = dict(hostile=True), dict(in_combat=True)
        self.ctx.crime_command.side_effect = [hostile, hostile, fighting, fighting]
        self.guard().expect_guard_against_both()
        self.ctx.crime_command.side_effect = [dict(hostile=False), hostile] * 2
        with self.assertRaisesRegex(TestFailure, "host False"):
            self.guard().expect_guard_against_both()
        self.ctx.crime_command.side_effect = [hostile, hostile] + [dict(in_combat=False), fighting] * 2
        with self.assertRaisesRegex(TestFailure, "host False"):
            self.guard().expect_guard_against_both()
        self.ctx.crime_command.side_effect = [hostile, hostile] + [{}, fighting] * 2
        with self.assertRaises(Inconclusive):
            self.guard().expect_guard_against_both()

    def test_a_host_nearer_the_guard_is_bad_staging(self):
        self.assertEqual(crime.nearest(dict(npc=[0, 0, 0], host=[400, 0, 0], guest=[0, 90, 300]), "guest"), [])
        self.assertTrue(crime.nearest(dict(npc=[0, 0, 0], host=[0, 80, 0], guest=[0, 90, 0]), "guest"))
        self.ctx.local_player.return_value = dict(position=[0, 0, 0])
        self.ctx.host_npc_state.return_value = {}
        with self.assertRaises(Inconclusive):
            self.guard().expect_guest_nearest()

    def test_only_a_protected_player_loses_its_protection(self):
        self.ctx.console_on.side_effect = [None, TestFailure("lost guest"), None]
        with self.assertRaisesRegex(TestFailure, "lost guest"):
            with story.unhurt_party(self.ctx):
                self.fail("the guest is not protected")
        self.assertEqual(self.ctx.console_on.call_args_list, [call("", "tgm"), call("client", "tgm"), call("", "tgm")])


class Spawn(Story):
    def test_spawn_waits_for_registration_within_the_original_placement_deadline(self):
        ctx = self.ctx
        def actor(sid):
            return dict(local_actors={str(0xFF000010): dict(identity=dict(base=story.ORGNAR), session_id=sid)})

        ctx.local_player.side_effect = [dict(local_actors={}), actor(-1), actor(0)]

        def wait(description, observe, timeout):
            self.assertEqual(timeout, 10)
            self.assertFalse(observe())
            return observe()

        ctx.wait_for = wait
        spawned = []
        self.assertEqual(story.spawn_npc(ctx, story.ORGNAR, spawned), 0xFF000010)
        self.assertEqual(spawned, [0xFF000010])
        ctx.console_on.assert_called_once_with("", "player.placeatme 13479 1")

    def spawn(self, *actors):
        ctx = self.ctx
        ctx.local_player.side_effect = [dict(local_actors={}), dict(local_actors={
            str(form): dict(identity=dict(base=base)) for form, base in actors})]
        ctx.wait_for = polls(1)
        self.spawned = []
        return story.spawn_npc(ctx, story.GUARD, self.spawned)

    def test_only_the_guards_own_leveled_template_identifies_the_new_guard(self):
        other, guard = 0xFF000010, 0xFF000011
        for template in (dict(original=story.GUARD), dict(forms=[dict(id=story.GUARD)])):
            self.ctx.player_command.side_effect = lambda game, request: (
                template if request["actor"] == guard else dict(original=12, forms=[dict(id=13)]))
            self.assertEqual(self.spawn((other, 0xFF000021), (guard, 0xFF000022)), guard)
            self.assertEqual(self.spawned, [guard])

    def test_an_unknown_base_does_not_steal_the_spawn(self):
        guard = 0xFF000011
        self.assertEqual(self.spawn((0xFF000010, None), (guard, story.GUARD)), guard)
        self.ctx.player_command.assert_not_called()

    def test_two_guards_are_still_ambiguous(self):
        self.ctx.player_command.return_value = dict(original=story.GUARD)
        with self.assertRaisesRegex(Inconclusive, "ambiguous spawn"):
            self.spawn((0xFF000010, story.GUARD), (0xFF000011, 0xFF000022))
        self.assertEqual(self.spawned, [])


class Room(Story):
    """The staged room goes back whatever happened in it."""

    def stage(self):
        ctx = self.ctx
        ctx.player_cell.return_value = 111
        ctx.crime_command.side_effect = lambda game, action, **_: dict(warnings=1, sentence=0, bounty=[])
        ctx.container_items.side_effect = lambda game, ref: {story.SWEETROLL: 2} if ref == 0x14 else {}
        ctx.player_golds.return_value = {"": 10, "client": 20}

        def command(game, request):
            if request["cmd"] == "world_state":
                return dict(references=[dict(id=story.SMALL_CHEST, owner=7)])
            return dict(level=0)

        ctx.player_command.side_effect = command

    def test_cleanup_does_not_mark_an_untouched_chest_owned(self):
        self.stage()
        with story.crime_scene(self.ctx):
            pass
        self.assertNotIn("set_owner", [c.args[1] for c in self.ctx.crime_command.call_args_list])

    def test_a_failed_step_and_a_failed_cleanup_are_both_kept(self):
        ctx = self.ctx
        self.stage()
        ctx.menu.side_effect = TestFailure("menu stuck")
        with self.assertRaisesRegex(TestFailure, "no charge"):
            with story.crime_scene(ctx) as scene:
                self.assertEqual((scene.home, scene.rolls), (111, 2))
                ctx.set_party_gold.assert_called_once_with(story.PURSE)
                scene.spawned.append(NPC)
                ctx.player_command.return_value = dict(references=[dict(id=story.SMALL_CHEST, owner=story.GUARD)])
                ctx.player_command.side_effect = None
                raise TestFailure("no charge")
        self.assertEqual([str(e) for e in ctx.cleanup_errors], ["menu stuck"])
        self.assertIn(call("", "set_owner", target=story.SMALL_CHEST, owner=7), ctx.crime_command.call_args_list)
        self.assertEqual([c.kwargs["warnings"] for c in ctx.crime_command.call_args_list if c.args[1] == "set_warnings"],
                         [2, 1])
        self.assertIn(call("", "00000063.disable"), ctx.console_on.call_args_list)
        ctx.set_golds.assert_called_once_with({"": 10, "client": 20}, wait=False)
        ctx.both_go.assert_not_called()

    def test_cleanup_reopens_a_stale_guest_chest_and_checks_the_original_contents(self):
        self.stage()
        ctx = self.ctx
        original = {12: 1}
        stale = {**original, story.GOLD: story.COINS, story.SWEETROLL: story.ROLLS}
        with patch("coop_harness.actions.chest.Chest.open") as opened:
            for refreshed in (original, stale):
                ctx.container_items.side_effect = lambda game, ref: (
                    original if not game else refreshed if opened.called else stale)
                with story.crime_scene(ctx):
                    pass
                opened.assert_called_once_with("guest")
                ctx.place_before.assert_has_calls([
                    call("host", story.SMALL_CHEST, 130, bearing=90),
                    call("guest", story.SMALL_CHEST, 130, bearing=270)])
                ctx.place_before.reset_mock()
                self.assertEqual(len(ctx.cleanup_errors), int(refreshed == stale))
                opened.reset_mock()

    def test_a_party_apart_cannot_start(self):
        self.ctx.player_cell.side_effect = [111, 112]
        with self.assertRaisesRegex(Inconclusive, "guest cell 112"):
            with story.crime_scene(self.ctx):
                self.fail("the players are apart")
        self.ctx.place_before.assert_not_called()


class InnThefts(Story):
    def setUp(self):
        super().setUp()
        self.ctx.resolve.side_effect = lambda name, who: {
            "orgnar": NPC, "delphine": 98, "guest_player": GUEST, "chest": inn_theft.ROOM_CHEST}[name]
        self.menus = set()
        self.ctx.use.side_effect = lambda game, ref: self.menus.add("ContainerMenu")
        self.ctx.tap_key.side_effect = lambda game, key: self.menus.clear()
        self.ctx.menus.side_effect = lambda game, **_: self.menus
        self.ctx.game.return_value.read_status.side_effect = lambda **_: dict(menus=sorted(self.menus))

    def people(self, delphine=0, orgnar=0):
        return {"20": {}, "98": {"ai": dict(combat_target=delphine)}, str(NPC): {"ai": dict(combat_target=orgnar)}}

    def test_one_witness_attacking_for_a_moment_is_the_playtests_bug(self):
        room = inn_theft.OrgnarsRoom(self.ctx)
        self.ctx.party_bounty.return_value = dict(host={}, guest={})
        calm = self.people()
        self.use_status(calm, calm, self.people(delphine=0x14), self.people(delphine=0x14), calm, calm)
        with self.assertRaisesRegex(TestFailure, "delphine: combat target 20"):
            room.expect_nobody_reacts(seconds=8)
        self.ctx.game.return_value.read_status.side_effect = None
        self.ctx.game.return_value.read_status.return_value = dict(world=calm)
        start = self.clock
        room.expect_nobody_reacts(seconds=8)
        self.assertGreaterEqual(self.clock - start, 8)

    def test_the_bar_waits_for_orgnar_to_see_the_guest_clearly(self):
        # 20261221-190201, -204804: Orgnar at detection 1 at the take, and the theft was charged, not warned.
        self.assertTrue(crime.detected(dict(level=1), at_least=inn_theft.CLEAR_SIGHT))
        self.assertFalse(crime.detected(dict(level=17), at_least=inn_theft.CLEAR_SIGHT))
        self.assertFalse(crime.detected(dict(level=1)))
        self.assertTrue(crime.detected(dict(level=1), seen=False))
        with patch.object(inn_theft, "sleeping_giant", return_value=contextlib.nullcontext()), \
                patch.object(inn_theft, "OrgnarsBar"), inn_theft.orgnars_bar(self.ctx, warnings_spent=0):
            pass
        self.ctx.wait_seen.assert_called_once_with("orgnar", "guest_player", 20, at_least=inn_theft.CLEAR_SIGHT)

    def test_each_open_shows_its_lists_before_its_close(self):
        # 20261221-185704, -215217: the Tab on the reopened chest went out while its lists slid in (state 3 to 5),
        # and the item menu dropped it (docs/re/systems/input.md).
        room = inn_theft.OrgnarsRoom(self.ctx)
        self.seen_at_take()
        self.chest()
        steps, sliding = [], [0]

        def use(game, ref):
            self.menus.add("ContainerMenu")
            sliding[0] = 1

        def lists(game, menu, path):
            state = 5 if sliding[0] else 1
            sliding[0] = max(0, sliding[0] - 1)
            steps.append("shown" if state == 1 else "sliding")
            return state

        self.ctx.menu_var.side_effect = lists
        self.ctx.use.side_effect = use

        def tab(game, key):
            self.menus.clear()
            steps.append("close")

        self.ctx.tap_key.side_effect = tab
        room.guest_empties_chest()
        closes = [i for i, step in enumerate(steps) if step == "close"]
        self.assertEqual(len(closes), 2)
        self.assertEqual([steps[i - 1] for i in closes], ["shown", "shown"])
        self.assertEqual(steps.count("sliding"), 2)

    def test_an_absent_witness_or_a_charge_is_not_calm(self):
        quiet = dict(host={}, guest={})
        self.assertTrue(crime.calm(dict(targets=dict(orgnar=dict(absent=True)), bounty=quiet)))
        self.assertTrue(crime.calm(dict(targets=dict(orgnar=dict(combat_target=0)), bounty=dict(quiet, guest={"A": [0, 1]}))))
        self.assertIn("combat target 20", " ".join(crime.calm(dict(targets=dict(orgnar=dict(combat_target=20))))))
        self.assertIn("spared player dead True", " ".join(crime.spares(dict(dead=True), 0x14)))
        for row in (dict(targets={}, bounty=quiet), dict(targets=dict(orgnar={}), bounty=quiet),
                    dict(targets=dict(orgnar=dict(combat_target=0)), bounty=dict(host={}))):
            with self.assertRaises(Missing):
                crime.calm(row)

    def seen_at_take(self, host=1, guest=-10):
        levels = {"host_player": host, "guest_player": guest}
        self.ctx.witness.side_effect = lambda npc, of: dict(known=True, level=levels[of])

    def chest(self, reopened=0, bag_gain=100):
        """The host's chest empties at the take; the guest's shows 100 until it opens a second time."""
        ctx = self.ctx
        ctx.crime_command.return_value = dict(stole_today=False)
        taken = lambda: ctx.take_from_open_container.called

        def gold(game, ref):
            if game == "client":
                return {story.GOLD: 100 if ctx.use.call_count < 2 else reopened} if ctx.use.called else {}
            return {} if taken() else {story.GOLD: 100}

        ctx.container_items.side_effect = gold
        ctx.menu_var.return_value = 1  # the menu's lists shown
        ctx.item_count.side_effect = lambda game, holder, item: 5 + (bag_gain if taken() else 0)

    def test_the_theft_is_taken_once_and_must_be_judged(self):
        room = inn_theft.OrgnarsRoom(self.ctx)
        self.seen_at_take()
        self.chest()
        room.guest_empties_chest()
        self.assertEqual(self.ctx.use.call_args_list, [call("client", "chest")] * 2)
        self.ctx.take_from_open_container.assert_called_once_with("client")
        self.assertEqual(self.ctx.tap_key.call_args_list, [call("client", TAB_KEY)] * 2)
        with self.assertRaisesRegex(TestFailure, "stole today False"):
            room.expect_theft_judged()

    def test_a_closed_chest_is_read_again_open_and_the_bag_must_gain_the_gold(self):
        for reopened, gain, wrong in ((100, 100, "guest 100, expected 0"), (0, 0, "bag 0, expected 100")):
            self.ctx.reset_mock()
            self.seen_at_take()
            self.chest(reopened, gain)
            with self.assertRaisesRegex(TestFailure, wrong):
                inn_theft.OrgnarsRoom(self.ctx).guest_empties_chest()

    def test_the_closed_door_can_hide_the_guest_after_the_witness_last_looked(self):
        self.ctx.door_state.return_value = inn_theft.DOOR_CLOSED
        self.ctx.witness.side_effect = [dict(known=True, level=2, age=0.485), dict(known=True, level=-5)]
        inn_theft.OrgnarsRoom(self.ctx).expect_only_host_seen()
        self.assertEqual(self.ctx.witness.call_count, 2)

    def test_the_take_waits_for_the_host_seen_and_the_guest_hidden_at_once(self):
        for host, guest, wrong in ((0, -10, "host: detection 0"), (1, 3, "guest: detection 3")):
            self.ctx.reset_mock()
            self.seen_at_take(host, guest)
            self.chest()
            with self.assertRaisesRegex(Inconclusive, wrong):
                inn_theft.OrgnarsRoom(self.ctx).guest_empties_chest()
            # Read with the chest open and its gold seen, just before Take All; the menu is closed again.
            self.ctx.take_from_open_container.assert_not_called()
            self.ctx.tap_key.assert_called_once_with("client", TAB_KEY)

    def test_a_chest_without_the_staged_gold_is_closed_without_taking(self):
        self.seen_at_take()
        self.chest()
        self.ctx.container_items.side_effect = None
        self.ctx.container_items.return_value = {}
        with self.assertRaisesRegex(Inconclusive, "chest gold"):
            inn_theft.OrgnarsRoom(self.ctx).guest_empties_chest()
        self.ctx.take_from_open_container.assert_not_called()
        self.ctx.tap_key.assert_called_once_with("client", TAB_KEY)

    def test_a_guest_in_sight_is_bad_staging(self):
        room = inn_theft.OrgnarsRoom(self.ctx)
        self.ctx.door_state.return_value = inn_theft.DOOR_CLOSED
        self.ctx.witness.return_value = dict(known=True, level=4)
        with self.assertRaises(Inconclusive):
            room.expect_only_host_seen()
        self.ctx.witness.return_value = dict(known=True, level=-20)
        room.expect_only_host_seen()
        self.ctx.door_state.return_value = 1
        with self.assertRaises(Inconclusive):
            room.expect_only_host_seen()

    def bar(self, *bottles):
        self.ctx.item_count.side_effect = [n for reading in bottles for n in reading]
        return inn_theft.OrgnarsBar(self.ctx, 0)

    def test_the_bottle_goes_to_the_guest_and_back_to_orgnar(self):
        bar = self.bar((1, 3, 0, 0), (1, 3, 0, 0), (2, 3, 0, 0), (2, 3, 0, 0), (1, 4, 0, 0))
        bar.guest_takes_bottle()
        bar.expect_warned()
        bar.expect_bottle_given_back()
        self.ctx.hold_key.assert_called_once_with("client", "e", 0.05)
        self.ctx.expect_warnings.assert_called_once_with(1, 5)

    def test_a_bottle_given_back_into_orgnar_s_merchant_chest_counts(self):
        # guest-theft-warned 20261219-180643: guest 0, Orgnar 0; 39673 put it in his vendor faction's chest 78C0F.
        bar = self.bar((0, 1, 0, 5), (0, 1, 0, 6))
        bar.expect_bottle_given_back()
        self.assertEqual(self.ctx.item_count.call_args_list[-1].args[1:], (inn_theft.INN_MERCHANT_CHEST, inn_theft.BOTTLE_ITEM))

    def test_a_bottle_delphine_takes_back_counts(self):
        # 20261220-105034: Orgnar sat, Delphine got the warning's package, walked up and took it (guest 0, Delphine 1).
        bar = self.bar((0, 0, 0, 0), (0, 0, 1, 0))
        bar.expect_bottle_given_back()
        self.assertEqual(self.ctx.item_count.call_args_list[2].args[1:], (98, inn_theft.BOTTLE_ITEM))

    def test_a_lost_bottle_is_not_given_back(self):
        # 20261220-101057: the bottle left the guest and no one at the inn showed it.
        bar = self.bar((0, 1, 0, 0), (0, 1, 0, 0), (0, 1, 0, 0))
        with self.assertRaisesRegex(TestFailure, "inn 1, expected 2"):
            bar.expect_bottle_given_back()
        bar = self.bar((0, 1, 0, 0), (0, 1, 0, None), (0, 1, 0, None))
        with self.assertRaises(Inconclusive):
            bar.expect_bottle_given_back()

    def test_orgnar_never_turns_on_the_host(self):
        bar = self.bar((0, 0, 0, 0))
        row = dict(combat_target=GUEST, package_target=0, dead=False)
        self.assertEqual(crime.spares(row, 0x14), [])
        self.assertTrue(crime.spares(dict(row, package_target=0x14), 0x14))
        self.assertTrue(crime.spares(dict(row, dead=True), 0x14))
        with self.assertRaises(Missing):
            crime.spares(dict(row, dead=None), 0x14)
        self.ctx.player_snapshot.return_value = dict(state=dict(dead=False))
        with patch.object(inn_theft, "targets", side_effect=[row, dict(row, combat_target=0x14), row]), \
                self.assertRaisesRegex(TestFailure, "combat target"):
            bar.expect_host_left_alone(seconds=8)


class PocketsAndAssault(Story):
    def test_the_hosts_guest_record_must_match_the_whole_inventory(self):
        ctx = self.ctx
        bag = {"0:64B3D": 1, "0:F": 50}
        ctx.player_record.return_value = dict(key="abc", items=bag)
        ctx.kept_records.return_value = {"abc": dict(items=bag)}
        pockets = pickpocket.Pockets(ctx)
        pockets.expect_guest_inventory_matches()
        # 20261221-185914: the record keeps a row at 0 for an item the guest no longer holds.
        ctx.kept_records.return_value = {"abc": dict(items={**bag, "0:2E4E2": 0})}
        pockets.expect_guest_inventory_matches()
        ctx.kept_records.return_value = {"abc": dict(items={"0:64B3D": 1})}
        with self.assertRaisesRegex(TestFailure, "0:F") as caught:
            pockets.expect_guest_inventory_matches()
        self.assertEqual(caught.exception.verdict, "FAIL")
        ctx.kept_records.return_value = {}
        with self.assertRaises(Inconclusive):
            pockets.expect_guest_inventory_matches()

    def test_the_same_single_roll_leaves_lucan_in_both_games(self):
        roll, other = pickpocket.SWEETROLL, 5
        before = {"host": {roll: 2, other: 1}, "guest": {roll: 2}, "guest bag": 1, "guest record": 1}
        taken = {"host": {roll: 1, other: 1}, "guest": {roll: 1}, "guest bag": 2, "guest record": 2}
        self.assertEqual(crime.pickpocketed(before, taken, roll, 1), [])
        self.assertEqual(crime.pickpocketed(before, before, roll, 0), [])
        self.assertTrue(crime.pickpocketed(before, taken, roll, 0))
        for wrong in ({"guest": {roll: 2}}, {"host": {roll: 1}}, {"guest record": 1}, {"guest bag": 3}):
            self.assertEqual(len(crime.pickpocketed(before, {**taken, **wrong}, roll, 1)), 1, wrong)
        with self.assertRaises(Missing):
            crime.pickpocketed(before, {**taken, "guest record": None}, roll, 1)
        # The copy before the guest opens its pockets is not filled yet (only a viewer gets a living NPC's contents).
        stale = {**before, "guest": {roll: 0}}
        self.assertEqual(crime.pickpocketed(stale, taken, roll, 1), [])
        # A confirmed duplicate is reported even when the record is unreadable.
        self.assertEqual(len(crime.pickpocketed(before, {**taken, "guest record": None, "guest bag": 3}, roll, 1)), 2)

    def test_lucan_is_restocked_and_pardoned_after_a_failure(self):
        ctx = self.ctx
        ctx.crime_command.return_value = dict(bounty=[])
        ctx.item_count.side_effect = [0, 1]
        ctx.resolve.side_effect = lambda name, who: GUEST if name == "guest_player" else pickpocket.LUCAN
        bags = [{}] + [{pickpocket.SWEETROLL: 2}] * 2 + [{pickpocket.SWEETROLL: 1}]
        ctx.container_items.side_effect = bags
        with self.assertRaisesRegex(TestFailure, "stop"):
            with pickpocket.lucans_pockets(ctx):
                raise TestFailure("stop")
        lines = [c.args for c in ctx.console_on.call_args_list]
        self.assertEqual(lines[1:], [("client", f"player.removeitem {pickpocket.SWEETROLL:X} 1"),
                                     ("", f"{pickpocket.LUCAN:X}.removeitem {pickpocket.SWEETROLL:X} 1")])
        ctx.unstage.assert_called_once_with()
        self.assertFalse(ctx.cleanup_errors)

    def assault(self):
        return assault.Assault(self.ctx, NPC, GUEST, [])

    def flags(self, *enemies):
        self.ctx.crime_command.side_effect = [
            dict(bounty=[dict(faction=assault.RIFT, violent=0, nonviolent=0, enemy=enemy)]) for enemy in enemies]

    def test_assault_keeps_players_alive_while_the_stranger_fights_until_payment(self):
        ctx = self.ctx
        with patch.object(assault, "crime_scene") as scene, patch.object(assault, "spawn_npc", return_value=12), \
                patch.object(assault, "npc_copy", return_value=13), patch.object(assault, "detection"):
            scene.return_value.__enter__.return_value = story.Scene(111, 0)
            with assault.orgnar_and_guest(ctx):
                self.assertIn(call("client", "tgm"), ctx.console_on.call_args_list)
        self.assertEqual(ctx.console_on.call_args_list.count(call("client", "tgm")), 2)

    def test_a_guests_pardon_that_reaches_the_host_fails(self):
        crimes = self.assault()
        self.assertIn("host 2816B enemy False", " ".join(crimes._flag(dict(host=dict(bounty=[]), guest={}), True)))
        self.flags(True, True, False)
        with self.assertRaisesRegex(TestFailure, "changes nothing"):
            crimes.expect_still_hold_enemy()
        self.flags(True, False, True, False)
        with self.assertRaisesRegex(TestFailure, "guest 2816B enemy False"):
            crimes.expect_hold_enemy(True)
        self.flags(True, False, True, True)
        crimes.expect_hold_enemy(True)

    def test_both_games_owe_the_assault_and_have_the_enemy_flag(self):
        crimes = self.assault()
        rows = {HOLD: [40, 0]}
        self.ctx.party_bounty.return_value = dict(host=rows, guest=rows)
        self.ctx.crime_command.side_effect = [charge(40, 0), charge(40, 0), dict(bounty=40), dict(bounty=40)]
        self.assertEqual(crimes.expect_party_criminal(), 40)
        self.ctx.crime_command.side_effect = [charge(40, 0), charge(40, 0), dict(bounty=0), dict(bounty=40)]
        with self.assertRaisesRegex(TestFailure, "host 0, expected 40"):
            crimes.expect_party_criminal()

    def test_the_stranger_fights_the_guest_and_calms_down(self):
        crimes = self.assault()
        crimes.stranger = 98

        def world(target):
            return {"20": {}, "98": {"ai": dict(combat_target=target)}}

        self.use_status(world(GUEST))
        self.ctx.crime_command.side_effect = [dict(hostile=True), dict(bounty=0)]
        crimes.expect_stranger_attacks_guest()
        self.use_status(world(0))
        self.ctx.crime_command.side_effect = [dict(hostile=False), dict(bounty=0)]
        crimes.expect_stranger_calms_down()
        self.use_status(world(GUEST), world(GUEST))
        with self.assertRaisesRegex(TestFailure, "stops fighting"):
            crimes.expect_stranger_calms_down()
