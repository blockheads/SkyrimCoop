"""Replay placed item and keyboard observations without a game, display or clock delay."""
import json
import math
import unittest
from unittest.mock import Mock, call, patch

from .checks import Missing, carry as grip, pickup as stack
from .errors import Inconclusive, TestFailure as Failure
from .actions import carry, pickup
from .offline import polls
from .scenarios.movement import keyboard_carry
from .scenarios.physics.guest_drop_reaches_host import placed_pickup


def placed(total=3):
    return dict(known=False, native_present=True, native_item=35, native_quantity=1, held=False,
                carried=0, expected=0, carried_base=total, expected_base=total)


def removed(total):
    return dict(placed(total), known=True, present=False, native_present=False, native_item=None,
                native_quantity=None, item=35, quantity=1, holder=0)


def views(x=0, yaw=0, held=False):
    rows = {}
    for who, player in (("host", 2), ("guest", 1)):
        copy = dict(player=player, registration=4, model=8, graph=10, form=400 + player, root=[x, 0, 0],
                    position=[x, 0, 0], yaw=yaw, looks=True, outfit=True, hands=True, state=True, process=True, ready=True)
        rows[who] = dict(placed(), position=[x, 0, 0], eye=[x, 0, 70], yaw=yaw, copies=[copy],
                         body=[x, 40, 75], held=held and who == "guest", holder=2 if held else 0,
                         present=True, known=True, item=35, quantity=1, first_person=True, target=carry.TANKARD)
    return rows


class PlacedEvidence(unittest.TestCase):
    def test_both_takers_can_gain_the_base_without_keeping_the_same_stack(self):
        before = dict(host=placed(), guest=placed())
        self.assertEqual(stack.available_problems(before, 1), [])
        for taker in pickup.PLAYERS:
            after = {who: removed(3 + (who == taker)) for who in pickup.PLAYERS}
            self.assertEqual(stack.taken_problems(before, after, taker, 1), [])
            after[taker].update(expected=2, carried=2)
            self.assertIn("stack gain", " ".join(stack.taken_problems(before, after, taker, 1)))

    def test_hold_presence_counts_and_shared_identity_are_independent(self):
        before = dict(host=placed(), guest=placed())
        after = dict(host=dict(removed(4), held=True, native_present=True, expected=1),
                     guest=dict(removed(3), present=True, item=9, quantity=2))
        findings = stack.taken_problems(before, after, "guest", 1)
        for field in ("host held", "native presence", "host stack count", "guest shared presence", "guest shared base",
                      "guest shared quantity", "host base gain", "guest base gain"):
            self.assertIn(field, " ".join(findings))

    def test_a_disappeared_stack_without_a_shared_record_is_a_known_violation(self):
        before = dict(host=placed(), guest=placed())
        after = dict(host=removed(4), guest=dict(known=False, native_present=False, held=False))
        self.assertIn("guest has no shared record", grip.released(before, after))

    def test_blocked_or_malformed_bag_cannot_mean_zero(self):
        for value in (False, None, 0.0, "0"):
            before = dict(host=placed(), guest=dict(placed(), carried=value))
            with self.subTest(value=value), self.assertRaisesRegex(Missing, "guest carried"):
                stack.available_problems(before, 1)
            self.assertFalse(pickup.available(before, 1))

    def test_only_the_read_repeats_after_activation_and_failure_keeps_the_exact_pair(self):
        ctx = Mock(wait_for=polls(), failure=Failure)
        wrong = [dict(removed(4), held=True), dict(removed(3), item=48)]
        ctx.player_command.side_effect = [placed(), placed(), *wrong, *wrong, *wrong]
        with patch.object(pickup, "connect"), self.assertRaisesRegex(Failure, "guest shared base") as error:
            placed_pickup(ctx, ref=33)
        self.assertNotIsInstance(error.exception, Inconclusive)
        ctx.activate_on.assert_called_once_with("guest", 33)
        self.assertEqual(ctx.player_command.call_count, 8)
        final = ctx.observe.call_args.kwargs
        self.assertEqual(final["row"], dict(zip(pickup.PLAYERS, wrong)))
        self.assertEqual(final["polls"], 3)
        json.dumps(final)

    def test_wrong_starting_stack_blocks_the_press(self):
        ctx = Mock(wait_for=polls(), failure=Failure)
        ctx.player_command.return_value = dict(placed(), native_quantity=3)
        with patch.object(pickup, "connect"), self.assertRaisesRegex(Inconclusive, "native quantity"):
            placed_pickup(ctx, ref=33)
        ctx.activate_on.assert_not_called()


def carried(ctx):
    """The guest already has the tankard."""
    tankard = carry.Tankard(ctx, 2)
    tankard.loose, tankard.held = views(), views(held=True)
    return tankard


class CarryEvidence(unittest.TestCase):
    def test_root_and_body_must_both_travel_and_turn_wraps_across_zero(self):
        first = views(yaw=math.tau - 0.1)["host"]
        end = views(21, 0.1)["host"]
        self.assertEqual(grip.continuity(first, end), [])
        self.assertEqual(grip.travel(first, end), [])
        end["copies"][0].update(root=[20, 0, 0], yaw=0, registration=12, form=11)
        end["body"] = [20, 40, 75]
        identity = grip.continuity(first, end)
        movement = grip.travel(first, end)
        self.assertEqual(len(identity), 2, identity)
        self.assertEqual(len(movement), 3, movement)

    def test_grip_tracks_physics_and_the_copy_conditions_on_the_right_game(self):
        before = views()
        rows = views(40, 0.4, True)
        self.assertEqual(grip.loose(before, 2), [])
        self.assertEqual(grip.carrying_problems(rows, before, 2), [])
        rows["host"]["copies"][0].update(hands=False, ready=False, process=False, root=[52, 0, 0])
        rows["guest"].update(holder=1, held=False, body=[50, 40, 75])
        problems = grip.carrying_problems(rows, before, 2)
        for text in ("hands", "ready", "process", "root", "guest holder", "guest held", "bodies"):
            self.assertIn(text, " ".join(problems))
        rows["guest"]["body"] = [1, 2, math.nan]
        with self.assertRaises(Missing):
            grip.carrying_problems(rows, before, 2)

    def test_a_stolen_grip_or_replaced_copy_cannot_be_hidden_by_the_next_poll(self):
        for field in ("holder", "registration"):
            ctx = Mock(failure=Failure)
            changed = views(45, 0.2, True)
            if field == "holder":
                changed["host"][field] = 1
            else:
                changed["host"]["copies"][0][field] = 8
            with (self.subTest(field=field), patch.object(carry.Tankard, "read", return_value=changed),
                  self.assertRaisesRegex(Failure, field)):
                carried(ctx).read_carried()
            self.assertEqual(ctx.observe.call_args.kwargs["row"], changed)

    def test_loss_of_grip_wins_even_when_another_bag_and_the_copy_are_unreadable(self):
        changed = views(45, 0.2, True)
        changed["host"].update(holder=1, copies=None)
        changed["guest"].update(carried_base=None)
        problems = grip.uninterrupted(changed, views(), 2, views(held=True))
        self.assertIn("host holder", " ".join(problems))
        changed["host"]["holder"] = 2
        with self.assertRaises(Missing):
            grip.uninterrupted(changed, views(), 2, views(held=True))

    def test_gait_requires_the_original_skeleton_feet_and_advancing_playback(self):
        copy = views()["host"]["copies"][0]
        gait = dict(registration=4, model=8, graph=10, frames=5, travelled=40, feet=14, first_tick=1, played_tick=2)
        self.assertEqual(grip.walking(dict(copy=copy, gait=gait)), [])
        for field, value in (("model", 9), ("graph", 7), ("first_tick", 0), ("played_tick", 1),
                             ("feet", 13.99), ("travelled", 39), ("frames", 4)):
            with self.subTest(field=field):
                self.assertTrue(grip.walking(dict(copy=copy, gait={**gait, field: value})))
        with self.assertRaises(Missing):
            grip.walking(dict(copy=copy, gait=None))

    def test_release_requires_both_empty_hands_and_only_the_host_credit(self):
        after = dict(host=removed(4), guest=removed(3))
        self.assertEqual(grip.released(views(), after), [])
        after["host"].update(holder=2)
        after["guest"].update(held=True, holder=1, carried_base=4, expected_base=4)
        self.assertEqual(len(grip.released(views(), after)), 4)

    def test_a_refused_hold_is_watched_past_its_release(self):
        done, broke = dict(status="done"), dict(status="failed", reason="holding broke", frame=7)
        late = dict(host=dict(views(held=True)["host"], carried_base=4, expected_base=4), guest=views(held=True)["guest"])
        for host, rows, verdict, text in ((done, [views(held=True)] * 2, None, ""), (broke, [], Failure, "holding broke"),
                                          (None, [], Inconclusive, "host missing"),
                                          (done, [views(held=True), late], Failure, "host carried_base")):
            ctx = Mock(wait_for=polls(), failure=Failure)
            ctx.act_both.return_value = {"": host, "client": done}
            tankard = carried(ctx)
            with (patch.object(carry.Tankard, "read", side_effect=rows), patch.object(carry, "aim"),
                  patch.object(carry.time, "monotonic", side_effect=[0, 0.1, 0.7])):
                tankard.host_holds_activate_on_it()
                if verdict:
                    with self.assertRaisesRegex(verdict, text) as failure:
                        tankard.expect_still_with_guest()
                    self.assertIs(type(failure.exception), verdict)
                else:
                    tankard.expect_still_with_guest()
            specs = ctx.act_both.call_args.args[0]
            self.assertEqual((specs[""]["buttons"], specs[""]["keep"]), (["activate"], [{"holding": 0}]))
            self.assertEqual(specs[""]["keep_after"], carry.SKYRIM_GRABS + carry.GIVE_BACK)
            self.assertNotIn("keep_after", specs["client"])  # the guest's hand never loses it
            self.assertEqual(specs["client"]["keep"], [{"holding": carry.TANKARD}])

    def test_keyboard_story_keeps_the_walk_refused_hold_and_fresh_tap_in_order(self):
        ctx = Mock(wait_for=polls(), failure=Failure)
        ctx.game.return_value.read_status.return_value = dict(player_id=2)
        ctx.takes_input.return_value = True
        gait = dict(registration=4, model=8, graph=10, frames=6, travelled=42, feet=24, first_tick=1, played_tick=8)
        ctx.player_command.side_effect = [{}, {"actors": {"402": gait}}]
        ctx.act_both.return_value = {"": dict(status="done"), "client": dict(status="done")}
        moving = views(45, 0.3, True)
        stages = [views(), views(held=True), moving, moving, dict(host=removed(4), guest=removed(3))]
        with (patch.object(pickup, "connect"), patch.object(carry, "place_at_tankard"),
              patch.object(carry.Tankard, "read", side_effect=stages), patch.object(carry, "aim") as aim,
              patch.object(carry, "key") as key, patch.object(carry.time, "monotonic", side_effect=[0, 1])):
            keyboard_carry.run(ctx)
        self.assertEqual(aim.call_args_list, [call(ctx, "guest"), call(ctx, "host"), call(ctx, "host")])
        self.assertEqual(key.call_args_list, [call(ctx, "guest", "e", 1.0), call(ctx, "guest", "s", 0.42),
                                             call(ctx, "host", "e", 0.12)])
        ctx.act_both.assert_called_once()
        self.assertIn(call("guest", "player.setangle z 16.000"), ctx.console_on.call_args_list)
        self.assertIn(call("host", {"cmd": "gait", "reset": True}), ctx.player_command.call_args_list)
