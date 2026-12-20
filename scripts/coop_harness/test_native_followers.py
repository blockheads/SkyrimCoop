"""Followers, shared conversations, gifts, arrests and prompts as their scenarios drive and judge them."""
from contextlib import contextmanager, nullcontext
import unittest
from unittest.mock import Mock, call, create_autospec, patch

from .actions import (arrest_repro, claw_talk, crosshairs, followers as anchored, native_followers, native_quests,
                      party_dialogue, talks)
from .checks import Missing, followers
from .checks.arrest import drawing
from .common import TAB_KEY
from .errors import Inconclusive, TestFailure
from .scenarios.dialogue import (
    dialogue_guest_leaves_mid_line, dialogue_hover_while_guest_picks, follower_anchor_dies, follower_travels_with_anchor,
    guest_crosshair_finds_leaning_npc, native_followers as companions, native_gift, no_prompt_over_players,
    npc_looks_at_guest_talker)
from .test_live_oracles import wait


def offline():
    return Mock(wait_for=wait, failure=TestFailure, cleanup_errors=[])


def steps(feature):
    return [name for name, _, _ in feature.mock_calls]


class Scenarios(unittest.TestCase):
    """The stories call real feature methods with arguments they take."""

    @contextmanager
    def staged(self, module, opener, feature):
        stand_in = create_autospec(feature, instance=True)
        made = stand_in if opener.startswith("meet_") else nullcontext(stand_in)
        with patch.object(module, opener, return_value=made):
            yield stand_in

    def play(self, module, opener, feature, run=None):
        with self.staged(module, opener, feature) as stand_in:
            (run or module.run)(offline())
        return steps(stand_in)

    def test_the_followers_story_dismisses_lydia_and_keeps_the_dog(self):
        with self.staged(companions, "meet_lydia", native_followers.Companion) as lydia, \
                self.staged(companions, "meet_dog", native_followers.Companion) as dog:
            lydia.guest_trades.return_value = nullcontext()
            companions.run(offline())
        self.assertEqual(lydia.tell.call_args_list, [call("guest", companions.RECRUIT), call("host", companions.WAIT),
                                                     call("host", companions.FOLLOW), call("guest", companions.DISMISS)])
        told = steps(lydia)
        self.assertLess(told.index("expect_conversation_over"), told.index("end_conversation"))
        self.assertEqual(dog.expect_follows.call_args_list, [call("guest")] * 3)

    def test_the_anchored_follower_stories(self):
        with patch.object(follower_anchor_dies, "guest_dies"), patch.object(follower_anchor_dies, "expect_guest_recovers"), \
                self.staged(follower_anchor_dies, "lydia_follows_guest", anchored.GuestsFollower) as lydia:
            follower_anchor_dies.run(offline())
        self.assertEqual(lydia.expect_follows.call_args_list, [call("guest"), call("host"), call("guest")])
        with patch.object(follower_travels_with_anchor, "guest_leads_party_outside"):
            self.assertIn("expect_still_recruited", self.play(
                follower_travels_with_anchor, "lydia_follows_guest", anchored.GuestsFollower))

    def test_the_conversation_stories(self):
        talk = party_dialogue.Conversation
        self.play(npc_looks_at_guest_talker, "conversation", talk)
        self.assertIn("pick_during_sweep", self.play(dialogue_hover_while_guest_picks, "conversation", talk))
        with self.staged(dialogue_guest_leaves_mid_line, "lucan_awaits_claw", claw_talk.ClawOwner) as lucan:
            lucan.host, lucan.guest = (create_autospec(talks.Talker, instance=True) for _ in range(2))
            left = self.play(dialogue_guest_leaves_mid_line, "conversation", talk)
        self.assertEqual(left.count("guest_leaves_session_mid_line"), 2)
        self.assertEqual(left.count("expect_no_overlapping_lines"), 2)
        self.assertEqual(steps(lucan).count("guest_leaves_and_returns"), 2)

    def test_the_rounds_with_their_own_launch(self):
        for part in dialogue_hover_while_guest_picks.ROUNDS:
            self.assertIn("guest_clicks", self.play(dialogue_hover_while_guest_picks, "ivarstead_theft",
                                                    arrest_repro.IvarsteadArrest, part.run))
        self.play(native_gift, "wounded_valdr", native_quests.PotionForValdr)
        self.play(native_gift, "alvor_offers_supplies", native_quests.SuppliesFromAlvor, native_gift.supplies)

    def test_the_crosshair_stories(self):
        self.play(guest_crosshair_finds_leaning_npc, "lucans_counter", crosshairs.Crosshairs)
        with self.staged(no_prompt_over_players, "players_face_to_face", crosshairs.Crosshairs) as players:
            players.sneaking.return_value = nullcontext()
            no_prompt_over_players.run(offline())
        self.assertEqual(players.expect_no_prompt.call_args_list, [
            call("host", "guest", "Talk"), call("guest", "host", "Talk"), call("guest", "host", "Pickpocket")])


class FollowerStatus(unittest.TestCase):
    def setUp(self):
        self.forms = {"host": 0xFF001223, "guest": 0xFF000009}
        shared = dict(ready=True, member=True, waiting=False, subject=234, life=3, leader=91)
        self.rows = {
            "host": dict(shared, player=90, human=self.forms["host"], teammate=True, wait_value=0, following=397),
            "guest": dict(shared, player=91),
        }

    def problems(self, leader="guest", target=397, **flags):
        return followers.agreement(self.rows, self.forms, "human", leader, target, **flags)

    def test_requires_native_target_and_both_copies_of_the_same_life(self):
        self.assertEqual(self.problems(), [])
        self.assertTrue(self.problems(target=14))
        self.rows["guest"]["life"] += 1
        self.assertTrue(self.problems())

    def test_wait_and_dismiss_are_distinct(self):
        for row in self.rows.values():
            row.update(leader=0, waiting=True)
        self.assertTrue(self.problems(None, None, waiting=True))
        self.rows["host"]["wait_value"] = 1
        self.assertEqual(self.problems(None, None, waiting=True), [])
        for row in self.rows.values():
            row.update(member=False, waiting=False)
        self.assertTrue(self.problems(None, None, dismissed=True))
        self.rows["host"].update(teammate=False, human=0)
        self.assertEqual(self.problems(None, None, dismissed=True), [])

    def test_idle_requires_the_actual_live_leader_beside_the_host_original(self):
        owner = dict(subject=234, position=[1, 2, 3], model=True, root=[1, 2, 3], dead=False, mode="local")
        guest = dict(owner, subject=91, mode="copy")
        self.assertTrue(followers.beside([owner, guest], 234, 91))
        self.assertFalse(followers.beside([owner, guest], 234, 90))
        self.assertFalse(followers.beside([owner, guest, guest], 234, 91))
        guest["position"] = [900, 2, 3]
        self.assertFalse(followers.beside([owner, guest], 234, 91))


class CompanionActions(unittest.TestCase):
    def setUp(self):
        self.ctx = offline()
        with patch.object(native_followers, "spawn", return_value={"host": 50, "guest": 60}):
            self.lydia = native_followers.Companion(self.ctx, 1, "human")

    def places(self, owner, copy):
        self.ctx.actor_state.side_effect = lambda who, form: {
            ("host", 50): dict(placement=dict(position=owner)), ("guest", 60): dict(placement=dict(position=copy))}[who, form]

    def test_walking_after_the_guest_needs_her_own_steps_and_her_copy_beside_them(self):
        self.ctx.my_position.return_value = [400, 0, 0]
        self.lydia.start = [0, 0, 0]
        self.places([200, 0, 0], [150, 0, 0])
        self.lydia.expect_walks_after_guest()
        for owner, copy, detail in (([100, 0, 0], [100, 0, 0], "moved 100.00"), ([200, 0, 0], [90, 0, 0], "copy 110.00")):
            self.places(owner, copy)
            with self.subTest(detail), self.assertRaisesRegex(TestFailure, detail):
                self.lydia.expect_walks_after_guest()
        self.places(None, [200, 0, 0])
        with self.assertRaises(Inconclusive):
            self.lydia.expect_walks_after_guest()

    def test_lydia_catches_up_on_a_short_walk_past_her(self):
        self.ctx.my_position.return_value = [-2068, 1893, 0]
        self.lydia.start = [-1728, 1731, 0]
        end = [-1876, 1727, 0]
        self.places(end, end)
        self.lydia.expect_walks_after_guest()
        for start, at, detail in ((200, 250, "closer"), (500, 301, "300")):
            self.ctx.my_position.return_value = [0, 0, 0]
            self.lydia.start = [start, 0, 0]
            self.places([0, at, 0], [0, at, 0])
            with self.subTest(detail), self.assertRaisesRegex(TestFailure, detail):
                self.lydia.expect_walks_after_guest()
        self.ctx.my_position.return_value = None
        with self.assertRaises(Inconclusive):
            self.lydia.expect_walks_after_guest()

    def test_the_pack_closes_once_even_when_the_host_sees_it_too(self):
        row = dict(ready=True, trade=60)
        menus = [{"ContainerMenu"}, {"ContainerMenu"}]
        self.ctx.menus.side_effect = lambda *_, **__: menus.pop(0) if menus else set()
        resumed = dict(speaker=self.lydia.forms["guest"], menu=True, speaker_talking=False,
                       swf=dict(state=1, allow_progress=1))
        self.ctx.dialogue.side_effect = [dict(resumed, menu=False), resumed]
        lists = [0, 2]
        self.ctx.menu_var.side_effect = lambda *_: lists.pop(0)
        self.ctx.tap_key.side_effect = lambda *_: self.assertEqual(lists, [], "Tab before the lists show")
        self.ctx.game.return_value.read_status.side_effect = [dict(menus=["ContainerMenu"]), dict(menus=[])]
        with patch.object(self.lydia, "tell") as tell, patch.object(self.lydia, "read", return_value=dict(
                host=dict(player=90, leader=90), guest=dict(row, leader=90))):
            with self.assertRaisesRegex(TestFailure, "ContainerMenu"):
                with self.lydia.guest_trades():
                    self.lydia.expect_pack_private_to_guest()
        tell.assert_called_once_with("guest", native_followers.TRADE)
        self.ctx.tap_key.assert_called_once_with("guest", TAB_KEY)

    def test_a_blocked_walk_presses_nothing(self):
        self.ctx.my_position.return_value = [0, 0, 0]
        self.ctx.clear_way.side_effect = TestFailure("wall")
        with self.assertRaisesRegex(Inconclusive, "blocked guest walk"):
            native_followers.walk_away(self.ctx)
        self.ctx.press.assert_not_called()

    def test_the_guest_lets_go_of_forward_when_it_cannot_move(self):
        self.ctx.my_position.return_value = [0, 0, 0]
        self.ctx.clear_way.return_value = 90
        with self.assertRaises(Inconclusive):
            native_followers.walk_away(self.ctx)
        self.ctx.release.assert_called_once_with("guest", "forward")


class AnchoredFollower(unittest.TestCase):
    def test_recovery_needs_a_living_guest(self):
        ctx = offline()
        ctx.is_dead.return_value = False
        anchored.expect_guest_recovers(ctx)
        ctx.is_dead.return_value = True
        with self.assertRaisesRegex(TestFailure, "guest dead"):
            anchored.expect_guest_recovers(ctx)
        ctx.is_dead.return_value = None
        with self.assertRaises(Inconclusive):
            anchored.expect_guest_recovers(ctx)

    def test_travel_cannot_lose_the_follower_alias(self):
        lydia = anchored.GuestsFollower(offline(), 50)
        with patch.object(anchored, "alias", return_value=50):
            lydia.expect_still_recruited()
        with patch.object(anchored, "alias", return_value=0), self.assertRaisesRegex(TestFailure, "alias"):
            lydia.expect_still_recruited()


class SharedConversation(unittest.TestCase):
    def setUp(self):
        self.ctx = offline()
        self.talk = party_dialogue.Conversation(self.ctx, 110)

    def test_both_players_leave_and_the_speaker_goes_when_the_story_fails(self):
        with self.assertRaisesRegex(TestFailure, "story"):
            with party_dialogue.conversation(self.ctx, party_dialogue.ANDURS):
                raise TestFailure("story")
        self.ctx.close_dialogues.assert_called_once_with()
        self.ctx.unstage.assert_called_once_with()

    def test_a_pick_marks_the_shown_list_before_one_press(self):
        with patch.object(party_dialogue.dialogue, "ready") as ready:
            self.talk.pick("guest")
        ready.assert_called_once_with(self.ctx, "guest", 15)
        self.assertEqual(self.ctx.mock_calls, [call.dialogue_mark(), call.dialogue_press("client")])

    def test_each_players_mouse_is_calibrated_once(self):
        with patch.object(party_dialogue.mouse, "calibrate", side_effect=[[1, 1], [2, 2]]) as calibrate, \
                patch.object(party_dialogue.mouse, "hover") as hover:
            for who, row in (("guest", 1), ("guest", 0), ("host", 2)):
                self.talk.hover(who, row)
        self.assertEqual(calibrate.call_args_list, [call(self.ctx, "client"), call(self.ctx, "")])
        self.assertEqual(hover.call_args_list, [call(self.ctx, "client", 1, [1, 1]), call(self.ctx, "client", 0, [1, 1]),
                                                call(self.ctx, "", 2, [2, 2])])

    def test_a_hover_that_moves_the_other_players_highlight_fails(self):
        row = lambda index: dict(menu=True, swf=dict(cursor_index=index))
        with patch.object(party_dialogue.dialogue, "pair", return_value=dict(host=row(0), guest=row(1))):
            self.talk.expect_highlight(host=0, guest=1)
            with self.assertRaisesRegex(TestFailure, "host highlight"):
                self.talk.expect_highlight(host=1, guest=1)
        with patch.object(party_dialogue.dialogue, "pair", return_value=dict(host=row(None), guest=row(1))), \
                self.assertRaises(Inconclusive):
            self.talk.expect_highlight(host=0, guest=1)

    def test_the_highlighted_row_renders_its_own_text(self):
        self.ctx.dialogue.return_value = dict(options=[dict(text="Rooms"), dict(text="Rumors")])
        with patch.object(party_dialogue.mouse, "value", return_value="Rumors") as value:
            self.talk.expect_rendered("guest", 1)
            value.assert_called_once_with(self.ctx, "client", "selectedEntry.text")
            with self.assertRaisesRegex(TestFailure, "highlighted text"):
                self.talk.expect_rendered("guest", 0)
            with self.assertRaisesRegex(TestFailure, "only 2 options"):
                self.talk.expect_rendered("guest", 2)
            value.return_value = None
            with self.assertRaises(Inconclusive):
                self.talk.expect_rendered("guest", 1)

    def test_lists_that_disagreed_at_any_moment_fail(self):
        self.ctx.check_dialogue_trace.return_value = []
        self.talk.expect_lists_agreed()
        self.ctx.check_dialogue_trace.return_value = ["options at +2.0s"]
        with self.assertRaisesRegex(TestFailure, "options at"):
            self.talk.expect_lists_agreed()

    def test_the_voice_watch_starts_before_the_guest_leaves(self):
        self.talk.guest_leaves_session_mid_line()
        self.assertEqual(self.ctx.mock_calls, [call.voice_mark("speaker"), call.guest_leaves_to_main_menu()])

    def test_a_line_voiced_more_often_by_the_copy_fails(self):
        lucan = claw_talk.ClawOwner(self.ctx, claw_talk.LUCAN, 60)
        starts = {"host": {"a.fuz": 1}, "guest": {"a.fuz": 1}}
        self.ctx.voice_starts.side_effect = lambda game, _: starts[game]
        with patch.object(claw_talk, "wait_claw_options"):
            lucan.expect_lines_voiced_once()
            starts["guest"] = {"a.fuz": 2}
            with self.assertRaisesRegex(TestFailure, "guest starts of a.fuz"):
                lucan.expect_lines_voiced_once()
            starts.update(host={}, guest={})
            with self.assertRaisesRegex(TestFailure, "host voiced no lines"):
                lucan.expect_lines_voiced_once()

    def test_the_claws_quest_advances_alike_on_both_games(self):
        lucan = claw_talk.ClawOwner(self.ctx, claw_talk.LUCAN, 60)
        for host, guest, passes in ((100, 100, True), (100, 60, False), (60, 60, False)):
            self.ctx.quest_stage.side_effect = lambda who, _: dict(host=host, guest=guest)[who]
            with self.subTest(host=host, guest=guest):
                if passes:
                    lucan.expect_quest_advanced()
                else:
                    with self.assertRaises(TestFailure):
                        lucan.expect_quest_advanced()


class IvarsteadMouse(unittest.TestCase):
    def arrive(self, outcome, *, cell=0x42245, sentence=0, faction=0):
        ctx = offline()
        ctx.crime_command.return_value = dict(sentence=sentence, faction=faction)
        arrest = arrest_repro.IvarsteadArrest(ctx, None)
        with patch.object(arrest_repro.crime, "follow_host", return_value=cell), patch.object(arrest_repro, "capture"):
            (arrest.expect_party_jailed if outcome == "jail" else arrest.expect_party_outside_jail)()

    def test_a_fine_never_starts_a_sentence_and_jail_always_does(self):
        self.arrive("fine")
        self.arrive("jail", sentence=3, faction=arrest_repro.RIFT)
        for outcome, wrong in (("fine", dict(sentence=1)), ("fine", dict(cell=7)),
                               ("jail", dict(faction=arrest_repro.RIFT)), ("jail", dict(sentence=3, faction=4))):
            with self.subTest(outcome, **wrong), self.assertRaises(TestFailure) as failure:
                self.arrive(outcome, **wrong)
            self.assertNotIsInstance(failure.exception, Inconclusive)

    def test_a_frozen_game_fails_and_an_unread_one_proves_nothing(self):
        before = dict(host=10, guest=10)
        self.assertEqual(drawing(dict(host=14, guest=14), before), [])
        self.assertEqual(len(drawing(dict(host=14, guest=13), before)), 1)
        with self.assertRaises(Missing):
            drawing(dict(host=14, guest=None), before)


class Gifts(unittest.TestCase):
    def setUp(self):
        self.ctx = offline()
        self.quest = dict(host=dict(done=[10, 20], fragments=1), guest=dict(done=[10, 20], fragments=0))

    def test_valdr_needs_the_guests_own_potion_and_the_hosts_record(self):
        valdr = native_quests.PotionForValdr(self.ctx, 60, (4, 2))
        with patch.object(native_quests, "journals", return_value=self.quest), \
                patch.object(native_quests, "potion_stock", return_value=dict(counts=(4, 1), recorded=1)) as stock:
            valdr.expect_healed_by_one_potion()
            for counts, recorded in (((3, 2), 2), ((4, 1), 2), ((4, 2), 2)):
                stock.return_value = dict(counts=counts, recorded=recorded)
                with self.subTest(counts=counts, recorded=recorded), self.assertRaises(TestFailure):
                    valdr.expect_healed_by_one_potion()

    def test_valdr_cannot_heal_before_the_choice(self):
        valdr = native_quests.PotionForValdr(self.ctx, 60, (4, 2))
        with patch.object(native_quests, "read", return_value=self.quest), self.assertRaises(TestFailure):
            valdr.expect_still_wounded()

    def test_alvors_stock_stays_put_until_the_guest_takes_one(self):
        alvor = native_quests.SuppliesFromAlvor(self.ctx, 60, (2, 5, 3))
        with patch.object(native_quests, "shop_stock", return_value=dict(counts=(2, 5, 3), copied=3)) as stock:
            alvor.expect_stock_unchanged()
            stock.return_value = dict(counts=(2, 5, 3), copied=2)
            with self.assertRaises(TestFailure):
                alvor.expect_stock_unchanged()
            stock.return_value = dict(counts=(2, 5, 3), copied=None)
            with self.assertRaises(Inconclusive):
                alvor.expect_stock_unchanged()

    def test_the_quest_probe_stops_when_the_gift_fails(self):
        with patch.object(native_quests, "prepare_valdr", return_value=(60, (4, 2))), \
                patch.object(native_quests, "read") as read, self.assertRaisesRegex(TestFailure, "story"):
            with native_quests.wounded_valdr(self.ctx):
                raise TestFailure("story")
        self.assertEqual(read.call_args_list, [call(self.ctx, native_quests.MOSS_MOTHER, arm=True),
                                               call(self.ctx, native_quests.MOSS_MOTHER, stop=True)])


class PlayerPrompts(unittest.TestCase):
    def test_a_sneaking_player_stands_up_when_its_check_fails(self):
        ctx = offline()
        with self.assertRaisesRegex(TestFailure, "prompt"):
            with crosshairs.Crosshairs(ctx).sneaking("guest"):
                raise TestFailure("prompt")
        self.assertEqual(ctx.sneak.call_args_list, [call("guest", True), call("guest", False)])

    def test_each_look_names_the_other_player_on_the_lookers_game(self):
        ctx = offline()
        players = crosshairs.Crosshairs(ctx)
        players.expect_finds_player("guest", "host")
        players.expect_no_prompt("guest", "host", "Talk")
        ctx.expect_crosshair.assert_called_once_with("host_player", "guest")
        ctx.expect_prompt_lacks.assert_called_once_with("guest", "host_player", "Talk")
