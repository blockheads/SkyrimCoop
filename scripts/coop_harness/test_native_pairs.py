"""What counts as a native guest kill, without a game or a command socket."""
import unittest
from copy import deepcopy
from unittest.mock import Mock, call, patch

from .scenarios import native_pairs as pairs


def actor(form, life, registration, spot):
    return dict(form=form, life=life, registration=registration, position=spot, cell=pairs.HALL,
                model=registration + 1, graph=registration + 2,
                process=True, dead=False, lying=False, ground=True, health=3, restrained=True,
                weapon=pairs.IRON_SWORD, weapon_state=pairs.WEAPON_DRAWN, equipping=False, attacking=False,
                pair=False, flag=False, synced=False, queued=False, clip_death=False, deferred=0)


def observations():
    before = {}
    x, y, z = pairs.WOLF_SPOT
    lead = (x - pairs.MELEE_GAP, y, z)
    for n, who in enumerate(pairs.PLAYERS, 1):
        before[who] = dict(world=81, local=(1 << 32) + n, cell=pairs.HALL, controls=127,
                           blocked=False, camera=0, target=n,
                           watch=dict(accepted=1, delivered=1, cancelled=2, awards=1),
                           attacker=actor(0xFF000017 if who == "host" else 0x14, 1, n, lead),
                           victim=actor(0xFF000070 + n, 3, n + 8, pairs.WOLF_SPOT))
    before["guest"].update(attack_target=before["guest"]["victim"]["form"], should_attack_kill=True)
    after = deepcopy(before)
    for n, who in enumerate(pairs.PLAYERS, 1):
        row = after[who]
        row["victim"].update(dead=True, lying=True)
        row["watch"] = dict(instance=n, action=50, idle=61, start_us=1_100_000, exit_us=2_800_000,
                            settled=True, guest_fall=True, host_rest=True, cancelled=2,
                            accepted=n, delivered=n, awards=n,
                            replaced=False, observer_paired=False, kill_actor=0, kill_actor_us=0, kill_end_us=0,
                            dying=1, dying_us=2_200_000, deaths=1, death_us=2_700_000,
                            other_death_events=0, killer=row["attacker"]["form"])
    after["guest"]["watch"].update(start_us=1_000_000, kill_actor=1, kill_actor_us=2_100_000,
                                   kill_end_us=2_600_000, dying_us=2_120_000, killer=0)
    return before, after


class NativePairs(unittest.TestCase):
    def test_staging_failure_leaves_vanilla_kill_move_settings_alone(self):
        ctx = Mock()
        before, _ = observations()
        for seat, game in enumerate(before.values(), 1):
            game.update(player_id=seat, player=dict(has_3d=True), line=dict(online=True),
                        session=dict(world=game["world"], world_ready=True, state="ready", transfer=seat == 2))
        ctx.player_command.side_effect = lambda who, request: before[who]
        with (patch.object(pairs.population, "fresh"), patch.object(pairs.pickup, "connect"),
              patch.object(pairs.arrival, "healthy"), patch.object(pairs, "prepare", side_effect=TimeoutError),
              self.assertRaises(TimeoutError)):
            pairs.run(ctx)
        ctx.console_on.assert_not_called()
        ctx.steam_command.assert_not_called()
        ctx.say.assert_not_called()

    def test_same_lives_and_action_can_have_different_local_ids(self):
        before, after = observations()
        self.assertTrue(pairs.eligible(before))
        self.assertTrue(pairs.started(after))
        self.assertTrue(pairs.finished(after))
        self.assertIsNone(pairs.problem(before, after))

    def test_both_games_need_the_same_reachable_pair_after_the_wolf_settles(self):
        before, _ = observations()
        for row in before.values():
            row["victim"]["position"] = (760.65, 2085.64, 6976)
            row["attacker"]["position"] = (760.65 - pairs.MELEE_GAP, 2085.64, 6976.35)
        self.assertTrue(pairs.eligible(before))
        guest = before["guest"]
        guest["attacker"]["position"] = (594.86, 2046.27, 6976.35)
        self.assertFalse(pairs.eligible(before))
        guest["victim"]["position"] = (594.86 + pairs.MELEE_GAP, 2046.27, 6976)
        self.assertFalse(pairs.eligible(before))

    def test_only_swing_at_the_ready_copy(self):
        for who, part, change in (
            ("host", "victim", dict(restrained=False)), ("host", "victim", dict(process=False)),
            ("guest", "victim", dict(health=0)), ("guest", "victim", dict(health=50)),
            ("guest", "attacker", dict(ground=False)), ("guest", "attacker", dict(weapon=0)),
            ("guest", "attacker", dict(synced=True)), ("guest", None, dict(attack_target=0x14)),
            ("guest", None, dict(should_attack_kill=False)),
        ):
            with self.subTest(who=who, part=part, change=change):
                before, _ = observations()
                row = before[who]
                (row[part] if part else row).update(change)
                self.assertFalse(pairs.eligible(before))

    def test_ordinary_hit_replacement_and_observer_cannot_pass(self):
        for change in (dict(instance=0), dict(start_us=0), dict(replaced=True),
                       dict(observer_paired=True), dict(idle=62), dict(action=1), dict(exit_us=0)):
            with self.subTest(change=change):
                before, after = observations()
                after["host"]["watch"].update(change)
                self.assertIsNotNone(pairs.problem(before, after))

    def test_wolf_needs_one_guest_kill_actor_during_the_pair(self):
        for change in (dict(kill_actor=0), dict(kill_actor=2), dict(kill_actor_us=0),
                       dict(kill_actor_us=800_000), dict(kill_actor_us=2_150_000),
                       dict(kill_end_us=2_000_000), dict(exit_us=2_000_000)):
            with self.subTest(change=change):
                before, after = observations()
                after["guest"]["watch"].update(change)
                self.assertIsNotNone(pairs.problem(before, after))

    def test_only_one_death_per_game_with_correct_credit_and_timing(self):
        for who in pairs.PLAYERS:
            for change in (dict(dying=0), dict(dying=2), dict(deaths=0), dict(deaths=2),
                           dict(killer=0x14), dict(other_death_events=1), dict(dying_us=2_000_000),
                           dict(death_us=2_000_000), dict(dying_us=2_600_000), dict(start_us=100_000)):
                with self.subTest(who=who, change=change):
                    before, after = observations()
                    after[who]["watch"].update(change)
                    self.assertIsNotNone(pairs.problem(before, after))

    def test_one_starter_task_award_and_shared_rest(self):
        for who, change in (
            ("guest", dict(accepted=1)), ("guest", dict(delivered=1)), ("guest", dict(cancelled=3)),
            ("guest", dict(awards=3)), ("host", dict(awards=2)), ("host", dict(delivered=2)),
            ("host", dict(guest_fall=False)), ("guest", dict(host_rest=False)), ("host", dict(settled=False)),
        ):
            with self.subTest(who=who, change=change):
                before, after = observations()
                after[who]["watch"].update(change)
                self.assertIsNotNone(pairs.problem(before, after))

    def test_identity_and_recovery_are_required_after_death(self):
        for part, change in (
            (None, dict(world=9)), (None, dict(local=1)), (None, dict(blocked=True)),
            (None, dict(controls=0)), (None, dict(camera=2)), (None, dict(target=5)),
            ("attacker", dict(dead=True)), ("attacker", dict(pair=True)), ("attacker", dict(flag=True)),
            ("victim", dict(life=4)), ("victim", dict(form=42)), ("victim", dict(registration=0)),
            ("victim", dict(graph=100)), ("attacker", dict(model=100)),
            ("victim", dict(dead=False)), ("victim", dict(synced=True)),
            ("victim", dict(queued=True)), ("victim", dict(clip_death=True)),
            ("victim", dict(lying=False)), ("victim", dict(position=(800, 2000, 6900))),
            ("victim", dict(deferred=2)), ("attacker", dict(deferred=1)),
        ):
            with self.subTest(part=part, change=change):
                before, after = observations()
                row = after["guest"]
                (row[part] if part else row).update(change)
                self.assertIsNotNone(pairs.problem(before, after))

    def test_walk_needs_local_movement_and_fresh_playback_on_the_same_host_copy(self):
        _, clean = observations()
        clean["guest"]["position"] = [600, 2048, 6978]
        copy = clean["host"]["attacker"]
        gait = dict(copy, frames=16, travelled=50, feet=30, first_tick=410, played_tick=500)
        for motion, change, expected in ((50, {}, True), (0, {}, False), (50, dict(graph=441), False),
                                         (50, dict(played_tick=410), False), (50, dict(feet=0), False)):
            with self.subTest(motion=motion, change=change):
                ctx = Mock()
                ctx.player_command.side_effect = [
                    {}, {"actors": {str(copy["form"]): gait | change}}, {"position": [600 - motion, 2048, 6978]},
                ]
                ctx.wait_for.side_effect = lambda label, predicate, timeout, **kw: self.assertEqual(predicate(), expected)
                pairs.walk_away(ctx, clean)
                ctx.wait_for.assert_called_once()

    def test_failed_swing_releases_the_mouse_without_retry(self):
        ctx = Mock()
        ctx.mouse_on.side_effect = [TimeoutError, None]
        with self.assertRaises(TimeoutError):
            pairs.swing(ctx)
        self.assertEqual(ctx.mouse_on.call_args_list, [call("guest", "mousedown"), call("guest", "mouseup")])
