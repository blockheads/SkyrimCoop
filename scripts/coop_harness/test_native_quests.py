"""Exercise the quest scenarios with observations from their existing command boundaries."""
import unittest
from unittest.mock import Mock, call, patch

from .errors import TestFailure as Failure
from .scenarios import native_quests, party_items
from .test_live_oracles import wait


def arrival(handle, location, *, visited=False, started=False, guest=0, done=True):
    return dict(handle=handle, location=location, visited=visited, started=started, guest=guest, done=done)


class NativeQuests(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=Failure, wait_for=wait)
        self.ctx.game.return_value.read_status.return_value = {"session": {"world_ready": True}}

    def test_pick_line_waits_for_the_next_list_even_when_the_last_one_takes_input(self):
        def visible(info):
            return dict(menu=True, speaker=31, speaker_talking=False, options=[dict(topic=20, info=info)],
                        swf=dict(state=1, allow_progress=1, cursor=20, cursor_index=0))
        followers = native_quests.native_followers
        with patch.object(followers, "dialog", side_effect=[visible(11), visible(12), visible(12)]) as read:
            followers.pick_line(self.ctx, "guest", 31, 20, 12)
        self.assertEqual(read.call_count, 3)
        self.ctx.tap_key.assert_called_once_with("guest", native_quests.ACTIVATE_KEY)

    def test_valdr_must_be_the_host_quest_speaker_before_admission(self):
        host = dict(flags=1, native_roles=[[3, False, native_quests.VALDR]], stage=10, done=[10],
                    player_location=0x1927E)
        with (patch.object(native_quests.population, "fresh"),
              patch.object(native_quests, "guest_speaker") as join,
              patch.object(native_quests, "read") as quests):
            for change in (dict(flags=0), dict(native_roles=[]), dict(native_roles=[[4, False, native_quests.VALDR]]),
                           dict(player_location=0), dict(stage=0), dict(done=[]), dict(done=[10, 20])):
                with self.subTest(change=change), self.assertRaisesRegex(Failure, "host"):
                    quests.return_value = dict(host=host | change, guest=host)
                    native_quests.prepare_valdr(self.ctx, "guest")
                join.assert_not_called()

    def test_valdr_staging_waits_for_the_quest_role_and_the_new_stage(self):
        first = dict(flags=1, native_roles=[], stage=0, done=[], player_location=0x1927E)
        ready = first | dict(native_roles=[[3, False, native_quests.VALDR]])
        staged = ready | dict(stage=10, done=[10])
        home = staged | dict(player_location=0)
        rows = [dict(host=row, guest=first) for row in (first, ready, staged, home | dict(stage=0), home)]
        rows.append(dict(host=home, guest=home))
        with (patch.object(native_quests.population, "fresh"),
              patch.object(native_quests, "guest_speaker", return_value=99),
              patch.object(native_quests, "read", side_effect=rows),
              patch.object(native_quests, "potions", side_effect=[(1, 2), (1, 3)]),
              patch.object(native_quests, "guest_record", return_value=3)):
            self.assertEqual(native_quests.prepare_valdr(self.ctx, "guest"), (99, (1, 3)))
        self.assertEqual(self.ctx.console_on.call_args_list[:3],
                         [call("host", "player.moveto 411B9"), call("host", "coc QASmoke"),
                          call("host", "setstage 376EE 10")])

    def test_alvors_line_requires_the_right_active_alias_and_the_original_offer(self):
        good = dict(flags=1, done=[40], native_roles=[[3, False, native_quests.ALVOR]])
        self.assertTrue(native_quests.supplies_ready(good))
        for changed in (dict(flags=0), dict(done=[]), dict(done=[40, 50]), dict(native_roles=[]),
                        dict(native_roles=[[4, False, native_quests.ALVOR]]),
                        dict(native_roles=[[3, True, native_quests.ALVOR]])):
            self.assertFalse(native_quests.supplies_ready(good | changed))

    def test_guest_choice_follows_the_host_stack_id_after_the_native_frame_returns(self):
        waiting = dict(id=17, state=3, frames=["Actor.ShowGiftMenu", "tif__000d2325.Fragment_1"])
        returning = dict(waiting, state=5, frames=waiting["frames"][1:])
        other = dict(id=23, state=3, frames=["Utility.Wait", "TIF__00001111.Fragment_0"])
        self.ctx.player_command.side_effect = [
            dict(name="Sweet Roll"), dict(stacks=[other, waiting], truncated=False),
            dict(stacks=[returning, other], truncated=False), dict(stacks=[other], truncated=False)]
        self.ctx.menus.side_effect = [{"GiftMenu"}, set()]
        native_quests.choose_gift(self.ctx, native_quests.SWEETROLL)
        self.assertEqual(self.ctx.player_command.call_args_list, [
            call("guest", {"cmd": "form", "form": native_quests.SWEETROLL})]
            + [call("host", {"cmd": "script_stacks"})] * 3)
        self.assertEqual(self.ctx.tap_key.call_args_list, [
            call("guest", native_quests.ACTIVATE_KEY), call("guest", native_quests.TAB_KEY)])

    def test_gift_stack_identity_is_independent_of_the_dialogue_script_name(self):
        gift = dict(id=17, frames=["Actor.ShowGiftMenu", "CustomQuest.GiveSupplies"])
        other = dict(id=23, frames=["TIF__0002C44F.Fragment_1"])
        self.ctx.player_command.return_value = dict(stacks=[other, gift], truncated=False)
        self.assertEqual(native_quests.host_gift_stack(self.ctx), 17)

    def test_gift_requires_one_identifiable_host_call_before_the_guest_confirms(self):
        gift = dict(id=17, state=3, frames=["Actor.ShowGiftMenu", "TIF__0002C44F.Fragment_1"])
        for rows, truncated, detail in (
                ([], False, "0 stacks"),
                ([dict(gift, id=0)], False, "TIF__0002C44F"),
                ([gift, dict(gift, id=23)], False, "2 stacks"),
                ([gift], True, "truncated=True")):
            self.ctx.player_command.side_effect = [dict(name="Sweet Roll"), dict(stacks=rows, truncated=truncated)]
            with self.subTest(rows=rows), self.assertRaisesRegex(Failure, detail):
                native_quests.choose_gift(self.ctx, native_quests.SWEETROLL)
        self.ctx.tap_key.assert_not_called()

    def test_closed_menu_cannot_hide_a_stranded_host_fragment(self):
        gift = dict(id=31, state=3, frames=["actor.showgiftmenu", "TIF__00040F7E.Fragment_0"])
        stuck = dict(gift, state=5, frames=gift["frames"][1:])
        self.ctx.player_command.side_effect = [dict(name="Potion"), dict(stacks=[gift], truncated=False)] + [
            dict(stacks=[stuck], truncated=False)] * 3
        self.ctx.menus.return_value = set()
        with self.assertRaisesRegex(Failure, "host gift stack 31.*TIF__00040F7E"):
            native_quests.choose_gift(self.ctx, native_quests.HEALING)
        self.ctx.tap_key.assert_called_once_with("guest", native_quests.ACTIVATE_KEY)

    def test_forced_greeting_checks_the_real_script_and_both_menus(self):
        waiting = dict(id=17, frames=["Actor.ShowGiftMenu", "TIF__00040F7E.Fragment_0"])
        self.ctx.player_command.side_effect = [dict(stacks=[waiting], truncated=False),
                                              dict(stacks=[], truncated=False)]
        self.ctx.force_greet.return_value = True
        self.ctx.menus.return_value = set()
        self.ctx.talking_to.return_value = True
        native_quests.interrupt_picker(self.ctx, {"host": 41, "guest": 57})
        self.ctx.force_greet.assert_called_once_with("host", 41)
        self.ctx.talking_to.assert_has_calls([call("host", 41), call("guest", 57)])
        self.ctx.tap_key.assert_not_called()

    def test_losing_the_movie_does_not_complete_an_interrupted_script(self):
        stack = dict(id=17, frames=["Actor.ShowGiftMenu", "TIF__00040F7E.Fragment_0"])
        self.ctx.player_command.return_value = dict(stacks=[stack], truncated=False)
        self.ctx.force_greet.return_value = True
        self.ctx.menus.return_value = set()
        self.ctx.talking_to.return_value = True
        with self.assertRaisesRegex(Failure, "host gift stack 17"):
            native_quests.interrupt_picker(self.ctx, {"host": 41, "guest": 57})

    def test_the_supplies_line_needs_a_transfer_even_when_its_begin_fragment_ran(self):
        host = dict(done=[40, 47], fragments=1)
        guest = dict(done=[40, 47], fragments=0)
        before, after = (2, 5, 3), (2, 6, 2)
        self.assertTrue(native_quests.supplies_finished(host, guest, before, after, 6, 2))
        self.assertTrue(native_quests.supplies_finished(host, guest, (2, 5, 1), (2, 6, 0), 6, 0))
        self.assertFalse(native_quests.supplies_finished(host, guest, before, after, 5, 2))
        for copied in (None, 0, 3):
            self.assertFalse(native_quests.supplies_finished(host, guest, before, after, 6, copied))
        for wrong in (before, (3, 5, 2), (2, 6, 3), (2, 7, 2), (2, 6, None)):
            self.assertFalse(native_quests.supplies_finished(host, guest, before, wrong, 6, wrong[2]))
        for changed in (dict(done=[40]), dict(fragments=1)):
            self.assertFalse(native_quests.supplies_finished(host, guest | changed, before, after, 6, 2))
        self.assertFalse(native_quests.supplies_finished(host | dict(done=[40]), guest, before, after, 6, 2))

    def test_guest_gift_requires_one_potion_and_the_host_to_finish_the_line(self):
        before = (4, 2)
        host = dict(done=[10, 20], fragments=1)
        guest = dict(done=[10, 20], fragments=0)
        self.assertTrue(native_quests.gift_finished(host, guest, before, (4, 1), 1))
        self.assertFalse(native_quests.gift_finished(host, guest, before, (4, 1), 2))
        for after in ((3, 2), (3, 1), (4, 2), (4, 0), (4, None)):
            with self.subTest(after=after):
                self.assertFalse(native_quests.gift_finished(host, guest, before, after, 1))
        for changed in (dict(done=[10]), dict(fragments=1)):
            self.assertFalse(native_quests.gift_finished(host, guest | changed, before, (4, 1), 1))
        self.assertFalse(native_quests.gift_finished(host | dict(done=[10]), guest, before, (4, 1), 1))

    def test_quiet_admission_requires_stage_15_in_both_the_current_stage_and_done_list(self):
        before = {"host": dict(stage=15, done=[15], stages=1), "guest": dict(stage=0, done=[])}
        for stage, done in ((0, []), (15, []), (0, [15])):
            with self.subTest(stage=stage, done=done):
                row = dict(stage=stage, done=done, snapshot_pages=1, stages=0, fragments=0,
                           flags=1, objectives=[], roles=[], history=[])
                joined = dict(host=row, guest=row)
                self.ctx.player_command.side_effect = AssertionError("Reached the census without stage 15")
                with (patch.object(native_quests.population, "fresh"), patch.object(native_quests.pickup, "connect"),
                      patch.object(native_quests, "read", side_effect=[{}, before, joined, joined, joined, {}])):
                    with self.assertRaisesRegex(Failure, "guest loads stage 15"):
                        native_quests.run(self.ctx)

    def test_the_current_stage_must_match_the_live_objective(self):
        self.assertTrue(native_quests.at_stage(dict(stage=20, done=[15, 20]), 20))
        self.assertFalse(native_quests.at_stage(dict(stage=15, done=[15, 20]), 20))
        self.assertFalse(native_quests.at_stage(dict(stage=20, done=[15]), 20))

    def story(self, home, away, *, host_location=80, guest_location=80, origin=0):
        rows = {"host": dict(player_handle=11, copies=[22], player_location=host_location, arrivals=home),
                "guest": dict(player_handle=33, player_location=guest_location, arrivals=away)}
        self.ctx.player_command.return_value = {"player_id": 2}
        armed = {who: dict(player_location=origin) for who in rows}
        with (patch.object(native_quests.population, "fresh"), patch.object(native_quests.pickup, "connect"),
              patch.object(native_quests, "read", side_effect=[armed, rows, rows, rows, {}])):
            native_quests.arrivals(self.ctx)

    def test_transit_cannot_pass_for_the_destination_or_hide_a_later_guest_win(self):
        transit = [arrival(11, 70, visited=True, started=True), arrival(22, 70)]
        with self.assertRaisesRegex(Failure, "arrival"):
            self.story(transit, [arrival(33, 70)])
        self.story([arrival(11, 70), arrival(22, 70), arrival(11, 80),
                    arrival(22, 80, visited=True, started=True, guest=2)],
                   [arrival(33, 70), arrival(33, 80)])

    def test_every_guest_ticket_at_the_destination_must_finish_without_a_visit_or_start(self):
        host = [arrival(11, 80, visited=True, started=True), arrival(22, 80)]
        self.story(host, [arrival(33, 80), arrival(33, 80)])
        for extra in (arrival(33, 80, done=False), arrival(33, 80, visited=True), arrival(33, 80, started=True)):
            with self.subTest(extra=extra), self.assertRaisesRegex(Failure, "arrival"):
                self.story(host, [arrival(33, 80), extra])
        with self.assertRaisesRegex(Failure, "arrival"):
            self.story(host, [arrival(33, 80)], guest_location=70)
        with self.assertRaisesRegex(Failure, "arrival"):
            self.story(host, [arrival(33, 80)], host_location=0)
        with self.assertRaisesRegex(Failure, "arrival"):
            self.story(host, [arrival(33, 80)], origin=80)
        with self.assertRaisesRegex(Failure, "arrival"):
            self.story(host, [arrival(22, 80)])

    def test_only_one_matching_host_ticket_can_start_the_story(self):
        local = arrival(11, 80, visited=True, started=True)
        for host in ([local], [local, arrival(22, 80, done=False)],
                     [local, arrival(22, 80, visited=True, started=True)],
                     [arrival(11, 80), arrival(22, 80, visited=True, started=True, guest=3)]):
            with self.subTest(host=host), self.assertRaisesRegex(Failure, "arrival"):
                self.story(host, [arrival(33, 80)])


class ArvelsJournal(unittest.TestCase):
    book = dict(item=0x39654, name="[Q] Arvel's Journal", count=1)

    def loot(self, guest_stacks, count=1, *, host_stacks=None):
        ctx = Mock(failure=Failure, wait_for=wait)
        ctx.player_copy.side_effect = AssertionError("A visual copy is not a player inventory")
        bags = {"": [self.book] if host_stacks is None else host_stacks, "client": guest_stacks}
        ctx.item_stacks.side_effect = lambda game, holder: bags[game]
        ctx.item_count.side_effect = lambda game, holder, item: 0 if not ctx.take.called else (
            count if game == "client" else 1)
        party_items.scenario_arvels_journal_guest_loots(ctx)
        return ctx

    def test_both_local_bags_and_the_real_host_alias_are_required(self):
        ctx = self.loot([self.book])
        ctx.take.assert_called_once_with("client", "arvel")
        ctx.expect_stack_extra.assert_called_once_with("", 0x14, 0x39654, party_items.ALIAS_EXTRA)
        self.assertEqual({call.args for call in ctx.item_stacks.call_args_list}, {("", 0x14), ("client", 0x14)})
        with self.assertRaisesRegex(Failure, "Arvel's Journal"):
            self.loot([self.book], host_stacks=[dict(self.book, name="")])

    def test_already_held_journal_cannot_prove_a_new_transfer(self):
        ctx = Mock(failure=Failure, wait_for=wait)
        ctx.item_count.return_value = 1
        with self.assertRaisesRegex(Failure, "Arvel's Journal"):
            party_items.scenario_arvels_journal_guest_loots(ctx)
        ctx.take.assert_not_called()
        ctx.console_on.assert_not_called()

    def test_missing_duplicate_or_mistagged_guest_journal_fails(self):
        for stacks, count in (([], 0), ([self.book], None), ([self.book], 2),
                              ([dict(self.book, name="[Q] Other")], 1), ([dict(self.book, count=2)], 2),
                              ([self.book, dict(self.book, name="")], 2)):
            with self.subTest(stacks=stacks, count=count), self.assertRaisesRegex(Failure, "Arvel's Journal"):
                self.loot(stacks, count)
