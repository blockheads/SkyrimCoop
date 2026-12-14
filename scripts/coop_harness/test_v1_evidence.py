"""Quit, player loot, heirloom and save evidence with no game processes."""
import unittest
from pathlib import Path
from unittest.mock import Mock, call, patch

from .checks import Missing, v1 as rules
from .common import ACTIVATE_KEY, DOWN_KEY, ESCAPE_KEY, HEIRLOOM, IRON_SWORD, SMALL_CHEST, TAB_KEY, UP_KEY
from .errors import GameCrash, Inconclusive, TestFailure
from .scenarios import v1
from .test_join_evidence import offline


class QuitAndChest(unittest.TestCase):
    def test_quit_uses_the_highlight_read_after_down_and_rejoins_only_on_a_clean_departure(self):
        for hosting, online in ((True, False), (False, True), (True, None)):
            ctx = offline()
            ctx.game.return_value.read_status.return_value = dict(menus=["Journal Menu"])
            ctx.menu_var.side_effect = [2, 0, "$SAVE", 1, "$QUIT", 8, 1, 0, 9]
            ctx.game_state.side_effect = [dict(main_menu=True), dict(players=[], hosting=hosting), dict(online=online)]
            if online is False:
                v1.guest_quits(ctx)
                ctx.joins_with_world.assert_called_once()
            else:
                with self.assertRaisesRegex(Inconclusive if online is None else TestFailure,
                                            "guest_online" if online is None else "hosting.*guest_online"):
                    v1.guest_quits(ctx)
                ctx.joins_with_world.assert_not_called()
            self.assertEqual(ctx.tap_key.call_args_list, [call("client", k) for k in
                             (ESCAPE_KEY, DOWN_KEY, ACTIVATE_KEY, UP_KEY, ACTIVATE_KEY)])
            self.assertEqual(ctx.game_state.call_count, 3)

    def test_unreadable_quit_category_cannot_advance_or_confirm(self):
        ctx = offline()
        ctx.game.return_value.read_status.return_value = dict(menus=["Journal Menu"])
        ctx.menu_var.side_effect = [2, None]
        with self.assertRaisesRegex(Inconclusive, "category"):
            v1.quit_to_menu(ctx, "client")
        ctx.tap_key.assert_called_once_with("client", ESCAPE_KEY)

    def chest(self):
        ctx = offline()
        ctx.heirloom_start.return_value = ({}, {}, {"client": 3})
        ctx.menu_var.return_value = 2
        ctx.menus.return_value = {"ContainerMenu"}
        ctx.game.return_value.read_status.return_value = dict(menus=[], actors={"41": dict(other_player=True, has_3d=True)})
        ctx.other_player.return_value = 41
        return ctx

    def test_one_take_counts_guest_and_host_chest_together_then_the_copy(self):
        ctx = self.chest()
        ctx.heirlooms.side_effect = [1, 2, 3, 1, 4, 1, 4, 1]
        v1.guest_takes_extra_stack(ctx)
        self.assertEqual(ctx.select_entry.call_args.args[-1], HEIRLOOM["name"])
        self.assertEqual(ctx.tap_key.call_args_list, [call("client", ACTIVATE_KEY), call("client", TAB_KEY)])
        self.assertEqual(ctx.heirlooms.call_args_list[-2:], [call("", 41), call("", SMALL_CHEST)])
        self.assertEqual(ctx.samples[-3]["row"], dict(guest=4, chest=1))
        self.assertEqual(ctx.samples[-2]["row"], dict(copy=41, heirlooms=4))

    def test_lost_stack_and_full_chest_survive_a_second_error_during_cleanup(self):
        ctx = self.chest()
        ctx.heirlooms.side_effect = [1, 2, *([3, 2] * 3), 2]
        ctx.tap_key.side_effect = [None, TestFailure("close failed")]
        with self.assertRaisesRegex(TestFailure, "guest.*chest"):
            v1.guest_takes_extra_stack(ctx)
        self.assertEqual(len(ctx.samples[-1]["differences"]), 2)
        self.assertEqual([str(error) for error in ctx.cleanup_errors], ["close failed"])
        ctx.console_on.assert_called_once_with("", f"{SMALL_CHEST:X}.removeitem {IRON_SWORD:X} 1")
        ctx.put_back_heirlooms.assert_called_once()


def guest(life=2):
    return {"20": dict(player=True), "43": dict(player=True, identity=dict(name="Fallen"),
                                                mod=dict(runtime=dict(life_state=life)))}


def activation(ctx, target=43):
    ctx.game.return_value.rpc.side_effect = [dict(ok=True, next=6),
        dict(ok=True, next=7, truncated=False, events=[dict(seq=6, kind="activate", object=target)])]


def heartbeat(frame, *menus):
    return dict(frames=dict(frames=frame), menus=list(menus))


class Loot(unittest.TestCase):
    def test_only_the_dead_copy_is_used_after_the_last_ragdoll_part_stops(self):
        ctx = offline()
        ctx.game.return_value.read_status.side_effect = [dict(world=guest(1)), dict(world=guest())]
        ctx.ragdoll_of.side_effect = [[dict(awake=False), dict(awake=True)], [dict(awake=False)]]
        self.assertEqual(v1.down_guest(ctx), 43)
        self.assertEqual(ctx.ragdoll_of.call_args_list, [call("", 43)] * 2)
        self.assertEqual(ctx.game.return_value.read_status.call_count, 2)
        ctx.console_on.assert_called_once_with("client", "player.kill")
        self.assertEqual(ctx.samples[-1]["polls"], 2)

    def test_guest_absent_and_host_unreadable_are_different(self):
        ctx = offline()
        ctx.game.return_value.read_status.return_value = dict(world={"20": dict(player=True)})
        self.assertTrue(rules.copy_has(v1.guest_on_host(ctx), name="Fallen"))
        ctx.game.return_value.read_status.return_value = dict(world={})
        with self.assertRaises(Missing):
            v1.guest_on_host(ctx)

    def test_menu_and_frame_from_the_same_status_catch_one_frame_of_loot(self):
        ctx = offline()
        activation(ctx)
        ctx.game.return_value.read_status.side_effect = [heartbeat(9), heartbeat(69, "ContainerMenu"), heartbeat(70)]
        with self.assertRaisesRegex(TestFailure, "opened as loot"):
            v1.activate_body(ctx, 43)
        ctx.activate_on.assert_called_once_with("", 43)
        self.assertEqual(ctx.game.return_value.read_status.call_count, 2)
        fatal = ctx.samples[-2]
        self.assertEqual(fatal["differences"], rules.no_loot(fatal["row"]))
        self.assertEqual(fatal["row"]["frame"], 69)

    def test_more_than_sixty_closed_frames_are_required_and_missing_menus_cannot_prove_it(self):
        ctx = offline()
        activation(ctx)
        ctx.game.return_value.read_status.side_effect = [heartbeat(9), heartbeat(69), heartbeat(70)]
        v1.activate_body(ctx, 43)
        self.assertEqual(ctx.samples[-1]["polls"], 2)
        with self.assertRaises(Missing):
            rules.no_loot(dict(start=9, frame=70))

    def test_crash_during_activation_keeps_combat_cleanup_restart_and_original_failure(self):
        ctx = offline()
        ctx.menus.return_value = set()
        ctx.game_state.return_value = dict(online=True)
        ctx.hold_respawn.return_value = 71
        ctx.item_count.return_value = 1
        ctx.console_on.side_effect = [RuntimeError("disable"), None, None]
        with (patch.object(v1, "name_guest"), patch.object(v1, "down_guest", return_value=43),
              patch.object(v1, "activate_body", side_effect=GameCrash("activation")),
              self.assertRaisesRegex(GameCrash, "activation")):
            v1.host_cannot_loot_guest(ctx)
        self.assertEqual(ctx.console_on.call_args_list, [call("", line) for line in
                         ("47.disable", "47.markfordelete", "player.stopcombat")])
        self.assertEqual(str(ctx.cleanup_errors[0]), "disable")
        ctx.restart_client.assert_called_once()
        ctx.rejoin_client.assert_called_once()


class Knowledge(unittest.TestCase):
    def test_eating_preserves_every_preexisting_and_newly_discovered_bit(self):
        ctx = offline()
        ctx.game.return_value.rpc.side_effect = [
            dict(ok=True, effects=1), dict(ok=True, effects=4, name="Wheat"),
            None, dict(ok=True, effects=4), dict(ok=True, effects=7), dict(ok=True, effects=7)]
        ctx.game.return_value.read_status.return_value = dict(menus=[])
        form, learned = v1.learn_ingredient(ctx)
        self.assertEqual((form, learned), (v1.WHEAT, 7))
        ctx.player_command.assert_called_once_with("host", dict(cmd="give_item", item=v1.WHEAT, count=1))
        self.assertEqual(ctx.select_entry.call_args.args[-1], "Wheat")
        self.assertTrue(rules.ingredient(dict(effects=5), learned))
        with self.assertRaises(Missing):
            rules.ingredient(dict(effects=True), learned)

    def test_missing_or_already_known_ingredients_block_the_control_before_eating(self):
        for row in (dict(effects=1), dict(effects=None), dict(effects=0, name="")):
            ctx = offline()
            ctx.game.return_value.rpc.return_value = dict(row, ok=True)
            with self.assertRaises(Inconclusive):
                v1.learn_ingredient(ctx)
            ctx.open_inventory.assert_not_called()

    def test_real_confirmation_notice_and_base_survive_both_restart_observations(self):
        ctx = offline()
        learned = dict(ok=True, form=42, known=True)
        ctx.game.return_value.rpc.side_effect = [dict(learned, known=False), learned, learned, learned, learned]
        ctx.menu_var.side_effect = [1, 2, "You learned Fire Damage"]
        ctx.game.return_value.read_status.side_effect = [dict(menus=["Crafting Menu"]), dict(menus=["MessageBoxMenu"]),
                                                         dict(menus=["MessageBoxMenu"]), dict(menus=[]), dict(menus=[])]
        ctx.sit_state.return_value = 0
        ctx.game_state.return_value = dict(online=True)
        ctx.stop_game.return_value = True
        with (patch.object(v1, "WINDOWS", False), patch.object(v1.solo_save, "console_slot", return_value=Path("Trial.ess")),
              patch.object(v1.solo_save, "console_save")):
            v1.enchantment_host_control(ctx)
        self.assertEqual(ctx.presses_box_button.call_args_list, [call("host", 0)] * 2)
        self.assertEqual(ctx.launch.call_args.args[0].save, "Trial")
        self.assertEqual(ctx.samples[-1]["row"], {"on load": learned, "after rejoin": learned})
        self.assertTrue(rules.notice(dict(menus=["MessageBoxMenu"], text="Confirm?")))

    def test_load_and_rejoin_cannot_repair_or_hide_one_another(self):
        rows = {"on load": dict(known=False, form=42), "after rejoin": dict(known=True, form=43)}
        self.assertEqual(len(rules.retained(rows, lambda row: rules.fire_damage(row, 42))), 2)
        rows = {"on load": dict(effects=1), "after rejoin": dict(effects=5)}
        self.assertIn("on load", rules.retained(rows, lambda row: rules.ingredient(row, 5))[0])
        with self.assertRaises(Missing):
            rules.retained({"on load": rows["after rejoin"]}, lambda row: rules.ingredient(row, 5))


class SaveGate(unittest.TestCase):
    def test_only_a_new_door_autosave_can_restore_both_players_outside(self):
        ctx = offline()
        ctx.player_record.return_value = dict(level=12)
        ctx.player_cell.side_effect = [8, 8, 9, 8, 7]
        ctx.save_files.side_effect = [{"Autosave1.ess"}, {"Autosave1.ess", "Quick.ess"},
                                      {"Autosave1.ess", "Autosave2.ess"}]
        ctx.saves_written.return_value = lambda: True
        ctx.travel.side_effect = lambda game, move, cell: move()
        with (patch.object(v1, "goes_with_follower"), patch.object(v1, "follower_still_follows"),
              self.assertRaisesRegex(TestFailure, "host was 8.*guest was 7")):
            v1.door_autosave_loads(ctx, 71)
        ctx.activate_on.assert_called_once_with("", v1.INN_DOOR_INSIDE)
        ctx.save_file.assert_called_once_with("", "Autosave2")
        ctx.load_latest_from_menu.assert_called_once_with("")
        ctx.party_restored.assert_called_once_with(12)

    def test_vm_gaps_are_inconclusive_but_do_not_hide_frozen_or_overlapping_updates(self):
        start = dict(total=8, vm_missing=0, frozen=0, update_overlaps=0)
        end = dict(start, total=11, vm_missing=1)
        for after in (start, end, dict(end, total=0), dict(start, total=True)):
            with self.subTest(after=after), self.assertRaises(Missing):
                rules.updates(dict(before=start, after=after))
        problems = rules.updates(dict(before=start, after=dict(end, frozen=2, update_overlaps=1)))
        self.assertIn("frozen", problems[0])
        self.assertIn("overlapped", problems[1])
        self.assertFalse(rules.updates(dict(before=start, after=dict(start, total=9))))

    def test_the_frozen_update_measurement_brackets_one_save_and_waits_for_the_cosave(self):
        ctx = offline()
        start = dict(total=8, vm_missing=0, frozen=0, update_overlaps=0)
        end = dict(start, total=11, frozen=1)
        ctx.player_command.side_effect = [dict(ok=True, updates=start), dict(ok=True, updates=end)]
        ctx.saves_written.return_value = Mock(side_effect=[False, True])
        with self.assertRaisesRegex(TestFailure, "frozen") as failure:
            v1.save_does_not_update_frozen_world(ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        ctx.save_game.assert_called_once_with("", "SkyrimCoopUpdateFreeze")
        self.assertEqual(ctx.player_command.call_args_list, [call("", {"cmd": "memory_sites"})] * 2)
        ctx.saves_written.assert_called_once_with(ctx.save_game.return_value)
        self.assertEqual(ctx.saves_written.return_value.call_count, 2)
        self.assertEqual(ctx.samples[-1]["row"], dict(before=start, after=end))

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
        with patch.object(v1, "time") as clock:
            clock.monotonic.side_effect = [0, 0, 61]
            v1.plays_on(ctx, "quickload")
        self.assertEqual(ctx.samples[0]["polls"], 2)
        self.assertEqual(guest_game.read_status.call_count, 3)
        ctx.remove_host_npc.assert_called_once_with(57)
        row = ctx.samples[-1]["row"]
        self.assertFalse(rules.inventory(row))
        row["after"] = dict(host={"F": 5}, guest={"F": 13, "A": 0})
        self.assertEqual(len(rules.inventory(row)), 3)

    def test_follower_checks_use_the_new_copy_and_never_accept_two_absent_cells(self):
        ctx = offline()
        world = guest()
        world["71"] = dict(player=False, ai=dict(follow_target=43))
        ctx.game.return_value.read_status.return_value = dict(world=world)
        ctx.game.return_value.rpc.return_value = dict(ok=True, aliases=[dict(id=0, ref=71)])
        ctx.actor_value.return_value = 0
        ctx.actor_place.side_effect = [{}, {}, dict(cell=3), dict(cell=3)]
        with patch.object(v1, "log"):
            v1.follower_still_follows(ctx, 71, "named load")
        self.assertEqual(ctx.actor_place.call_args_list, [call("", 71), call("", 43)] * 2)
        self.assertEqual(ctx.samples[-1]["polls"], 2)
        self.assertTrue(rules.beside_guest(dict(guest=dict(cell=4), follower=dict(cell=3))))
        with self.assertRaises(Missing):
            rules.beside_guest(dict(guest=dict(cell=None), follower=dict(cell=None)))
