"""Quit, player loot, heirloom, reload and held copy evidence with no game processes."""
import unittest
from contextlib import nullcontext
from unittest.mock import Mock, call, patch

from .actions import corpses, player_body, quit, reloads
from .checks import Missing, player_body as loot, reloads as rules, v1 as saving
from .common import ACTIVATE_KEY, DOWN_KEY, ESCAPE_KEY, HEIRLOOM, IRON_SWORD, SMALL_CHEST, TAB_KEY, UP_KEY
from .errors import GameCrash, Inconclusive, TestFailure
from .scenarios.combat import host_cannot_loot_guest
from .scenarios.items import guest_container_take_keeps_extra_data, held_copy_shown_again_frees_no_list_twice as held_copy
from .scenarios.session import guest_quits_to_main_menu, save_load_gate
from .test_join_evidence import offline


def alone(frame, *, players=(), copies=(), hosting=True):
    actors = {str(form): dict(other_player=True, has_3d=True) for form in copies}
    return dict(menus=["Journal Menu"], frames=dict(frames=frame), actors=actors,
                game=dict(players=list(players), hosting=hosting))


class Quit(unittest.TestCase):
    def quitting(self, *host, online=False):
        ctx = offline()
        guest_game, host_game = Mock(), Mock()
        ctx.game.side_effect = {"client": guest_game, "": host_game}.__getitem__
        guest_game.read_status.return_value = dict(menus=["Journal Menu"])
        host_game.read_status.side_effect = host
        ctx.menu_var.side_effect = [2, 0, "$SAVE", 1, "$QUIT", 8, 1, 0, 9]
        ctx.game_state.return_value = dict(main_menu=True, online=online)
        ctx.other_player.side_effect = lambda actors: next(map(int, actors), None)
        return ctx

    def test_quit_uses_the_highlight_read_after_down_and_rejoins_once_the_host_plays_on(self):
        ctx = self.quitting(alone(5, players=["Rin"], copies=[43]), alone(6, copies=[43]), alone(7), alone(8), alone(68), alone(69))
        guest_quits_to_main_menu.run(ctx)
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", k) for k in
                         (ESCAPE_KEY, DOWN_KEY, ACTIVATE_KEY, UP_KEY, ACTIVATE_KEY)])
        self.assertEqual(ctx.samples[-3]["polls"], 3)
        self.assertEqual(ctx.samples[-1]["row"], 69)
        ctx.joins_with_world.assert_called_once()

    def test_a_host_that_stops_keeps_the_guest_or_freezes_never_gets_a_rejoin(self):
        for rows, online, error, why in (
                ([alone(7, hosting=False)], False, TestFailure, "hosting"),
                ([alone(7)], True, TestFailure, "guest_online"),
                ([alone(7)], None, Inconclusive, "guest_online"),
                ([alone(7, copies=[43])] * 3, False, TestFailure, "copy was 43"),
                ([dict(alone(7), actors=None)] * 3, False, Inconclusive, "actors"),
                ([alone(7)] * 5, False, TestFailure, "advanced 0 frames")):
            ctx = self.quitting(*rows, online=online)
            with self.subTest(why=why, online=online), self.assertRaisesRegex(error, why) as failure:
                guest_quits_to_main_menu.run(ctx)
            self.assertIs(type(failure.exception), error)
            ctx.joins_with_world.assert_not_called()

    def test_unreadable_quit_category_cannot_advance_or_confirm(self):
        ctx = offline()
        ctx.game.return_value.read_status.return_value = dict(menus=["Journal Menu"])
        ctx.menu_var.side_effect = [2, None]
        with self.assertRaisesRegex(Inconclusive, "category"):
            quit.quit_to_menu(ctx, "client")
        ctx.tap_key.assert_called_once_with("client", ESCAPE_KEY)


class Chest(unittest.TestCase):
    """Heirlooms and iron swords by holder. The take moves one, unless a case breaks it."""
    def setUp(self):
        self.bags = {("client", 0x14): 3, ("", 0x14): 0, ("", SMALL_CHEST): 1, ("client", SMALL_CHEST): 1}
        self.recorded = self.plain = 4
        ctx = self.ctx = offline()
        ctx.heirloom_start.side_effect = lambda: ({}, {"": 0, "client": 4}, {"": 0, "client": 3})
        ctx.heirlooms.side_effect = lambda game, holder=0x14: self.bags[game, holder]
        ctx.item_count.side_effect = lambda game, holder, item: self.plain
        ctx.menu_var.return_value = 2
        ctx.menus.return_value = {"ContainerMenu"}
        ctx.game.return_value.read_status.return_value = dict(menus=[])
        ctx.player_command.side_effect = self.command
        ctx.tap_key.side_effect = lambda game, key: self.take() if key == ACTIVATE_KEY else None

    def command(self, game, request):
        if request["cmd"] == "guest_item_count":
            return dict(count=self.recorded)
        if request["cmd"] == "store":
            self.bags["", SMALL_CHEST] += 1
            self.bags["client", SMALL_CHEST] += 1
        return dict(ok=True)

    def take(self):
        self.bags["", SMALL_CHEST] -= 1
        self.bags["client", 0x14] += 1
        self.plain += 1
        self.recorded += 1

    def run_scenario(self):
        guest_container_take_keeps_extra_data.run(self.ctx)

    def test_one_take_moves_the_exact_sword_and_the_host_records_it(self):
        self.run_scenario()
        self.assertEqual(self.ctx.select_entry.call_args.args[-1], HEIRLOOM["name"])
        self.assertEqual(self.ctx.tap_key.call_args_list, [call("client", ACTIVATE_KEY), call("client", TAB_KEY)])
        self.assertEqual([s["row"] for s in self.ctx.samples if "gained" in s["description"]],
                         [dict(guest=4, host=0, chest=1), dict(guest=5, record=5)])
        self.ctx.put_back_heirlooms.assert_called_once_with({}, {"": 0, "client": 4}, {"": 0, "client": 3})

    def test_a_plain_second_or_unrecorded_sword_fails(self):
        def plain():
            self.bags["", SMALL_CHEST] -= 1
            self.plain += 1
            self.recorded += 1

        def stays():
            self.take()
            self.bags["", SMALL_CHEST] += 1

        def unrecorded():
            self.take()
            self.recorded -= 1

        for take, why in ((plain, "guest 3, expected 4"), (stays, "chest 2, expected 1"), (unrecorded, "record 4, expected 5")):
            self.setUp()
            self.ctx.tap_key.side_effect = lambda game, key, take=take: take() if key == ACTIVATE_KEY else None
            with self.subTest(why=why), self.assertRaisesRegex(TestFailure, why) as failure:
                self.run_scenario()
            self.assertIs(type(failure.exception), TestFailure)

    def test_no_record_before_the_take_stops_the_scenario_before_the_chest(self):
        self.recorded = None
        with self.assertRaisesRegex(Inconclusive, "record"):
            self.run_scenario()
        self.ctx.activate_on.assert_not_called()

    def test_lost_stack_and_full_chest_survive_a_second_error_during_cleanup(self):
        self.ctx.tap_key.side_effect = [None, TestFailure("close failed")]
        with self.assertRaisesRegex(TestFailure, "guest.*chest"):
            self.run_scenario()
        self.assertEqual(len(self.ctx.samples[-1]["differences"]), 2)
        self.assertEqual([str(error) for error in self.ctx.cleanup_errors], ["close failed"])
        self.ctx.console_on.assert_called_once_with("", f"{SMALL_CHEST:X}.removeitem {IRON_SWORD:X} 1")
        self.ctx.put_back_heirlooms.assert_called_once()


def guest(life=2):
    return {"20": dict(player=True), "43": dict(player=True, identity=dict(name="Fallen"),
                                                mod=dict(runtime=dict(life_state=life)))}


def activation(ctx, *targets, truncated=False):
    """The cursor before the press, then what the engine activated after it."""
    ctx.game.return_value.rpc.side_effect = [dict(ok=True, next=6),
        dict(ok=True, next=6 + len(targets), truncated=truncated,
             events=[dict(seq=6 + i, kind="activate", object=target) for i, target in enumerate(targets)])]


def heartbeat(frame, *menus):
    return dict(frames=dict(frames=frame), menus=list(menus))


class Loot(unittest.TestCase):
    def setUp(self):
        self.ctx = offline()
        self.ctx.item_count.side_effect = lambda game, holder, item: 2 if game else 1
        self.ctx.player_command.return_value = dict(count=2)
        self.ctx.ragdoll_of.return_value = [dict(awake=False)]
        self.ctx.menus.return_value = set()

    def body(self):
        self.ctx.game.return_value.read_status.side_effect = [dict(world=guest())]
        body = player_body.Body(self.ctx)
        activation(self.ctx)
        return body

    def looted(self, *frames, activated=(), truncated=False):
        body = self.body()
        activation(self.ctx, *activated, truncated=truncated)
        self.ctx.game.return_value.read_status.side_effect = frames
        body.host_activates()
        body.expect_no_loot_menu()

    def test_only_the_dead_copy_is_used_after_the_last_ragdoll_part_stops(self):
        ctx = self.ctx
        ctx.game.return_value.read_status.side_effect = [dict(world=guest(1)), dict(world=guest())]
        ctx.ragdoll_of.side_effect = [[dict(awake=False), dict(awake=True)], [dict(awake=False)]]
        self.assertEqual(player_body.Body(ctx).copy, 43)
        self.assertEqual(ctx.ragdoll_of.call_args_list, [call("", 43)] * 2)
        self.assertEqual(ctx.game.return_value.read_status.call_count, 2)
        ctx.console_on.assert_called_once_with("client", "player.kill")
        self.assertEqual(ctx.samples[-1]["polls"], 2)

    def test_a_guest_without_a_sword_or_a_record_cannot_show_that_nothing_was_taken(self):
        for count, record in ((0, 2), (2, None)):
            self.ctx.item_count.side_effect = lambda game, holder, item, count=count: count
            self.ctx.player_command.return_value = dict(count=record)
            with self.assertRaises(Inconclusive):
                player_body.Body(self.ctx)
            self.ctx.console_on.assert_not_called()

    def test_guest_absent_and_host_unreadable_are_different(self):
        read = self.ctx.game.return_value.read_status
        read.return_value = dict(world={"20": dict(player=True)})
        self.assertTrue(loot.copy_has(player_body.guest_on_host(self.ctx), name="Fallen"))
        read.return_value = dict(world={})
        with self.assertRaises(Missing):
            player_body.guest_on_host(self.ctx)

    def test_menu_and_frame_from_the_same_status_catch_one_frame_of_loot(self):
        with self.assertRaisesRegex(TestFailure, "opened as loot"):
            self.looted(heartbeat(9), heartbeat(69, "ContainerMenu"), heartbeat(70))
        self.ctx.activate_ref.assert_called_once_with("", 43, "the guest's body")
        self.ctx.activate_on.assert_not_called()
        fatal = self.ctx.samples[-2]
        self.assertEqual(fatal["differences"], loot.no_loot(fatal["row"]))
        self.assertEqual(fatal["row"]["frame"], 69)

    def test_an_activate_event_for_the_body_fails_and_a_lost_history_cannot_prove_there_was_none(self):
        closed = heartbeat(9), heartbeat(70)
        self.looted(*closed, activated=(44,))
        self.setUp()
        with self.assertRaisesRegex(TestFailure, "body was activated"):
            self.looted(*closed, activated=(44, 43))
        self.setUp()
        with self.assertRaisesRegex(Inconclusive, "truncated"):
            self.looted(*closed, truncated=True)

    def control(self, *menus):
        ctx = self.ctx
        ctx.spawn_host_npc.return_value = (51, 9, 52)
        ctx.host_npc_state.return_value = dict(dead=True)
        ctx.copy_state.return_value = dict(dead=True)
        ctx.menu_var.return_value = 2
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, next=6)]
        ctx.game.return_value.read_status.side_effect = [heartbeat(n, *names) for n, names in enumerate(menus)]
        with patch.object(corpses, "wait_copy"):
            player_body.Guest(ctx).expect_press_opens_npc_loot()

    def test_the_press_must_open_a_dead_npcs_loot_first(self):
        self.control((), ("ContainerMenu",), ("ContainerMenu",), ())
        self.ctx.activate_ref.assert_called_once_with("", 51, "the dead NPC")
        self.ctx.tap_key.assert_called_once_with("", TAB_KEY)
        self.assertEqual(self.ctx.console_on.call_args_list[-2:], [call("", "00000033.disable"), call("", "00000033.markfordelete")])

    def test_a_key_that_never_reaches_the_game_fails_the_control(self):
        with self.assertRaisesRegex(TestFailure, "ContainerMenu open"):
            self.control(*[()] * 40)
        self.ctx.activate_ref.assert_called_once()
        self.ctx.tap_key.assert_not_called()

    def test_more_than_sixty_closed_frames_are_required_and_missing_menus_cannot_prove_it(self):
        self.looted(heartbeat(9), heartbeat(69), heartbeat(70))
        self.assertEqual(self.ctx.samples[-2]["polls"], 2)
        with self.assertRaises(Missing):
            loot.no_loot(dict(start=9, frame=70))

    def test_a_sword_missing_from_the_guest_or_gained_by_the_host_fails(self):
        for host, held, record, why in ((1, 1, 2, "guest 1"), (2, 2, 2, "host 2"), (1, 2, 1, "record 1")):
            self.setUp()
            body = self.body()
            self.ctx.item_count.side_effect = lambda game, holder, item, n={"client": held, "": host}: n[game]
            self.ctx.player_command.return_value = dict(count=record)
            with self.subTest(why=why), self.assertRaisesRegex(TestFailure, why):
                body.expect_nothing_taken()

    def test_crash_during_activation_keeps_combat_cleanup_restart_and_original_failure(self):
        ctx = self.ctx
        ctx.game_state.return_value = dict(online=True)
        ctx.race_panel.return_value = 0
        ctx.spawn_host_npc.return_value = 71, 1, 2
        ctx.host_world.return_value = dict(ai=dict(combat_target=0x14), ai_state=dict(combat=1, in_combat=True))
        failures = {"00000047.disable": RuntimeError("disable")}
        ctx.console_on.side_effect = lambda game, line: (_ for _ in ()).throw(failures[line]) if line in failures else None
        ctx.activate_ref.side_effect = GameCrash("activation")
        activation(ctx)
        ctx.game.return_value.read_status.return_value = dict(world=guest())
        with (patch.object(player_body, "input_state", return_value={}), patch.object(player_body, "input_problems", return_value=[]),
              patch.object(player_body.Guest, "expect_press_opens_npc_loot"),
              self.assertRaisesRegex(GameCrash, "activation")):
            host_cannot_loot_guest.run(ctx)
        self.assertEqual(ctx.console_on.call_args_list[-3:], [call("", line) for line in
                         ("00000047.disable", "00000047.markfordelete", "player.stopcombat")])
        self.assertEqual(str(ctx.cleanup_errors[0]), "disable")
        ctx.restart_client.assert_called_once()
        ctx.rejoin_client.assert_called_once()


class HeldCopy(unittest.TestCase):
    def play(self, host, guest_heap, forced=([142, 22, 61], [142])):
        ctx = offline()
        heaps = {"": host, "client": guest_heap}

        def rpc(game, request, timeout=None):
            if request["cmd"] != "stack_extras":
                return heaps[game]
            # 20261219-191659: the copy's outfit worn [142, 22] beside its twin [142]; the console's locked equip forces it.
            stacks = forced if ctx.console_on.called else ([142, 22], [142])
            return dict(ok=True, stacks=[dict(types=list(types)) for types in stacks])

        ctx.game.side_effect = lambda game: Mock(rpc=lambda request, timeout=None: rpc(game, request, timeout))
        try:
            held_copy.run(ctx)
        finally:
            ctx.unstage.assert_called_once_with()
        return ctx

    def test_both_heaps_are_read_after_the_load_that_shows_the_copy_again(self):
        clean = dict(ok=True, recording=True, double_frees=0)
        ctx = self.play(clean, clean)
        steps = [c[0] for c in ctx.method_calls if c[0] not in ("game",)]
        self.assertEqual(steps, ["count_double_frees", "both_go", "console_on", "both_go", "host_loads_party", "unstage"])
        self.assertEqual(ctx.console_on.call_args, call("client", "19E08.equipitem 1BE1A 1"))

    def test_the_forced_wear_needs_all_three_extras_beside_the_twin(self):
        # 20261219-191659 read [[142, 22], [142]]: 16059 counts two and frees no list twice, so that cannot pass.
        clean = dict(ok=True, recording=True, double_frees=0)
        for stacks in (([142, 22], [142]), ([142, 22, 61],), ([142, 22, 61], [142, 22])):
            with self.assertRaisesRegex(Inconclusive, "worn by force beside its twin"):
                self.play(clean, clean, forced=stacks)

    def test_a_double_free_on_either_game_outranks_the_others_missing_history(self):
        clean, twice = (dict(ok=True, recording=True, double_frees=n) for n in (0, 1))
        for host, guest_heap, error, why in ((twice, None, TestFailure, "host.*freed twice"),
                                             (clean, twice, TestFailure, "guest.*freed twice"),
                                             (clean, None, Inconclusive, "recording"),
                                             (dict(clean, recording=False), clean, Inconclusive, "off")):
            with self.subTest(why=why), self.assertRaisesRegex(error, why) as failure:
                self.play(host, guest_heap)
            self.assertIs(type(failure.exception), error)


class SaveGate(unittest.TestCase):
    def party(self, ctx):
        return reloads.Party(ctx, 71)

    def test_all_five_loads_are_followed_by_a_fight_and_the_door_comes_last(self):
        party = Mock()
        with patch.object(save_load_gate, "guests_follower", return_value=nullcontext(party)):
            save_load_gate.run(Mock())
        steps = [c[0] for c in party.method_calls]
        loads = [i for i, step in enumerate(steps) if step.startswith("host_loads") or step == "host_quickloads"]
        self.assertEqual([steps[i] for i in loads], ["host_quickloads", "host_loads_from_menu", "host_loads_by_name",
                                                     "host_loads_after_wipe", "host_loads_door_autosave"])
        for start in loads:
            self.assertEqual(steps[start + 1:start + 8], ["expect_normal_speed", "expect_follower_with_guest", "inventories",
                                                          "expect_fight_runs", "expect_same_world", "expect_inventories",
                                                          "expect_follower_with_guest"])

    def test_the_host_loads_only_once_both_players_show_the_wipe(self):
        fallen, standing = (dict(ok=True, native_dead=dead, stage=stage) for dead, stage in ((True, "wiped"), (False, "hidden")))
        for guest_row, error in ((fallen, None), (standing, TestFailure), (None, Inconclusive)):
            ctx = offline()
            ctx.player_record.return_value = dict(level=12)
            rows = dict(host=fallen, guest=guest_row)
            ctx.game.side_effect = lambda who, rows=rows: Mock(rpc=Mock(return_value=rows[who]))
            with self.subTest(guest=guest_row), self.assertRaises(error) if error else nullcontext():
                self.party(ctx).host_loads_after_wipe()
            self.assertEqual(ctx.load_latest_from_menu.call_count, 0 if error else 1)
            steps = [c[0] for c in ctx.method_calls]
            self.assertLess(steps.index("journal_new_save"), steps.index("moves_past_save"))
            if not error:
                ctx.party_restored.assert_called_once_with(12)
    def test_a_load_that_leaves_both_games_equally_slow_fails(self):
        # Measured 2026-12-18 (save-load-gate 20261218-030341): both games at 0.8 after the wipe's load.
        slow = 0.800000011920929
        for host, guest, error in ((1.0, 1.0, None), (slow, slow, TestFailure), (1.0, slow, TestFailure),
                                   (1.0, None, Inconclusive)):
            ctx = offline()
            ctx.clock_speed.side_effect = {"": host, "client": guest}.get
            with self.subTest(host=host, guest=guest), self.assertRaises(error) if error else nullcontext():
                self.party(ctx).expect_normal_speed()

    def test_only_a_new_door_autosave_can_restore_both_players_outside(self):
        ctx = offline()
        ctx.player_record.return_value = dict(level=12)
        ctx.player_cell.side_effect = [8, 8, 9, 8, 7]
        ctx.save_files.side_effect = [{"Autosave1.ess"}, {"Autosave1.ess", "Quick.ess"},
                                      {"Autosave1.ess", "Autosave2.ess"}]
        ctx.saves_written.return_value = lambda: True
        ctx.travel.side_effect = lambda game, move, cell: move()
        with (patch.object(reloads.Party, "_goes_to_inn"), patch.object(reloads.Party, "expect_follower_with_guest"),
              self.assertRaisesRegex(TestFailure, "host was 8.*guest was 7")):
            self.party(ctx).host_loads_door_autosave()
        ctx.activate_on.assert_called_once_with("", reloads.INN_DOOR_INSIDE)
        ctx.save_file.assert_called_once_with("", "Autosave2")
        ctx.load_latest_from_menu.assert_called_once_with("")
        ctx.party_restored.assert_called_once_with(12)

    def test_vm_gaps_are_inconclusive_but_do_not_hide_frozen_or_overlapping_updates(self):
        start = dict(total=8, vm_missing=0, frozen=0, update_overlaps=0)
        end = dict(start, total=11, vm_missing=1)
        for after in (start, end, dict(end, total=0), dict(start, total=True)):
            with self.subTest(after=after), self.assertRaises(Missing):
                saving.updates(dict(before=start, after=after))
        problems = saving.updates(dict(before=start, after=dict(end, frozen=2, update_overlaps=1)))
        self.assertIn("frozen", problems[0])
        self.assertIn("overlapped", problems[1])
        self.assertFalse(saving.updates(dict(before=start, after=dict(start, total=9))))

    def test_a_fight_needs_more_than_three_hundred_frames_on_each_game_and_unchanged_bags(self):
        ctx = offline()
        host, guest_game = Mock(), Mock()
        ctx.game.side_effect = {"": host, "client": guest_game}.__getitem__
        host.read_status.side_effect = [heartbeat(f) for f in (10, 310, 311)]
        guest_game.read_status.side_effect = [heartbeat(f) for f in (21, 322, 323)]
        ctx.player_record.side_effect = [dict(items={"F": n}) for n in (6, 12, 6, 12)]
        ctx.new_lock_orders.return_value = []
        ctx.check_desync.return_value = []
        ctx.spawn_beside_host.return_value, ctx.client_on_host.return_value = 57, 33
        party = self.party(ctx)
        bags = party.inventories()
        with patch.object(reloads, "time") as clock:
            clock.monotonic.side_effect = [0, 0, 61]
            party.expect_fight_runs()
        party.expect_same_world()
        party.expect_inventories(bags)
        self.assertEqual(ctx.samples[0]["polls"], 2)
        self.assertEqual(guest_game.read_status.call_count, 3)
        ctx.remove_host_npc.assert_called_once_with(57)
        row = ctx.samples[-1]["row"]
        self.assertFalse(rules.inventory(row))
        row["after"] = dict(host={"F": 5}, guest={"F": 13, "A": 0})
        self.assertEqual(len(rules.inventory(row)), 3)
        del row["after"]["guest"]
        self.assertIn("host", rules.inventory(row)[0])
        row["after"]["host"] = row["before"]["host"]
        with self.assertRaises(Missing):
            rules.inventory(row)

    def test_a_frozen_game_or_a_desync_fails_the_fight_and_the_wolf_still_goes(self):
        ctx = offline()
        ctx.game.return_value.read_status.return_value = heartbeat(10)
        ctx.spawn_beside_host.return_value, ctx.client_on_host.return_value = 57, 33
        with self.assertRaisesRegex(TestFailure, "host.*advanced 0.*guest.*advanced 0"):
            self.party(ctx).expect_fight_runs()
        ctx.remove_host_npc.assert_called_once_with(57)
        ctx.check_desync.return_value = ["chicken"]
        with self.assertRaisesRegex(TestFailure, "chicken"):
            self.party(ctx).expect_same_world()

    def test_follower_checks_use_the_new_copy_and_never_accept_two_absent_cells(self):
        ctx = offline()
        world = guest()
        world["71"] = dict(player=False, ai=dict(follow_target=43))
        ctx.game.return_value.read_status.return_value = dict(world=world)
        ctx.game.return_value.rpc.return_value = dict(ok=True, aliases=[dict(id=0, ref=71)])
        ctx.actor_value.return_value = 0
        ctx.actor_place.side_effect = [{}, {}, dict(cell=3), dict(cell=3)]
        self.party(ctx).expect_follower_with_guest()
        self.assertEqual(ctx.actor_place.call_args_list, [call("", 71), call("", 43)] * 2)
        self.assertEqual(ctx.samples[-1]["polls"], 2)
        self.assertTrue(rules.beside_guest(dict(guest=dict(cell=4), follower=dict(cell=3))))
        with self.assertRaises(Missing):
            rules.beside_guest(dict(guest=dict(cell=None), follower=dict(cell=None)))
