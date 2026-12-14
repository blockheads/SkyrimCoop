"""Replay combat, death and aggression observations without games."""
import json
import unittest
from unittest.mock import Mock, call, patch

from .actions import combat as play
from .checks import Missing, combat, death
from .common import FIREBOLT
from .errors import GameCrash, Inconclusive, TestFailure as Failure
from .scenarios import combat as fights, native_death, party_aggro


def context(polls=1):
    ctx = Mock(failure=Failure, cleanup_errors=[])
    ctx.hit_lands = play.CombatActions.hit_lands.__get__(ctx)
    ctx.copy_health_matches = play.CombatActions.copy_health_matches.__get__(ctx)

    def wait(label, predicate, seconds, *, explain):
        for _ in range(polls):
            if predicate():
                return True
        raise Failure(f"{label}: {explain()}")

    ctx.wait_for.side_effect = wait
    return ctx


class Hits(unittest.TestCase):
    def test_zero_is_lethal_and_missing_health_cannot_match_it(self):
        self.assertFalse(combat.hit(0, 3))
        self.assertTrue(combat.hit(2.5, 3))
        self.assertFalse(combat.health_matches(dict(owner=0, copy=1)))
        self.assertTrue(combat.health_matches(dict(owner=0, copy=1.01)))
        for value in (None, False, float("nan")):
            with self.subTest(value=value), self.assertRaises(Missing):
                combat.health_matches(dict(owner=0, copy=value))

    def test_friendly_fire_keeps_both_strict_damage_limits_and_reaction(self):
        good = dict(weapon="sword", before=100, settled=94.7, after=94.7, asked=6.1, target=0)
        self.assertFalse(combat.single_hit(good))
        for loss in (5, 15):
            bad = dict(good, weapon="arrow", asked=10, settled=100-loss, after=100-loss, target=12)
            self.assertEqual(len(combat.single_hit(bad)), 2)
        spell = dict(good, weapon="firebolt", asked=0)
        self.assertFalse(combat.single_hit(spell))
        self.assertIn("second", combat.single_hit(dict(spell, after=94))[0])

    def test_second_hit_is_not_lost_to_a_fresh_read(self):
        ctx = context()
        ctx.player_health.side_effect = [94, 94]
        ctx.actors_on.return_value = {"34": {"health": 94}}
        ctx.player_snapshot.side_effect = [dict(values=dict(health=88), ai=dict(combat_target=8))]
        with patch.object(play, "asked_damage", return_value=600), self.assertRaisesRegex(Failure, "second health drop"):
            play.observe_hit(ctx, "", "client", 34, "sword", 100, 0)
        ctx.player_snapshot.assert_called_once_with("client")
        result = ctx.observe.call_args.kwargs
        self.assertEqual(result["row"]["after"], 88)
        self.assertEqual(len(result["differences"]), 3)
        json.dumps(result)

    def test_copy_damage_cannot_disappear_during_the_cast(self):
        ctx = context(2)
        ctx.spawn_host_npc.return_value = 11, 2, 33
        ctx.host_npc_health.side_effect = [100, 100, 80]
        ctx.actors_on.side_effect = [{"33": {"health": 94}}, {"33": {"health": 80}}]
        ctx.stop_casting.side_effect = RuntimeError("release")
        with self.assertRaisesRegex(Failure, "6 below"):
            play.CombatActions.spell_hits_host_npc(ctx, 3, "Flames")
        ctx.cast_spell.assert_called_once()
        self.assertEqual(ctx.host_npc_health.call_count, 2)
        self.assertEqual(str(ctx.cleanup_errors[0]), "release")

    def test_copy_gap_does_not_recast_and_hud_feedback_still_runs(self):
        ctx = context(2)
        ctx.spawn_host_npc.return_value = 11, 2, 33
        ctx.host_npc_health.side_effect = [100, 99, 0, 0]
        ctx.actors_on.side_effect = [{}, {"33": {"health": 1}}, {"33": {"health": 0}}]
        play.CombatActions.spell_hits_host_npc(ctx, 3, "Flames")
        ctx.cast_spell.assert_called_once()
        ctx.stop_casting.assert_called_once()
        ctx.health_bar_shows.assert_called_once_with("client", 33)

    def test_kill_move_probe_uses_the_wolf_as_lead_and_a_distinct_loaded_actor(self):
        ctx = context()
        ctx.host_npc_health.return_value = 42
        ctx.host_world.return_value = dict(values=dict(health=42), state=dict(dead=False))
        ctx.game.return_value.rpc.return_value = dict(ok=True, in_kill_move=True)
        self.assertTrue(play.strike_wolf(ctx, 11, 20, 33, "melee", 1))
        ctx.game.return_value.rpc.assert_called_once_with(dict(cmd="kill_move_check", attacker=11, victim=33))
        ctx.attack.assert_called_once_with("client")

    def test_level_rollover_and_no_host_xp_reread(self):
        self.assertFalse(combat.experience(dict(before=[15, 99], after=[16, 0]), True))
        self.assertTrue(combat.experience(dict(before=[15, 99], after=[15, 99]), True))
        ctx = context()
        ctx.spawn_host_npc.return_value = 1, 2, 3
        ctx.host_npc_health.side_effect = [100, 90]
        ctx.skill.side_effect = [(15, 0), (15, 0), (15, 5), (15, 1)]
        with self.assertRaisesRegex(Failure, "expected no change"):
            fights.scenario_xp_stays_personal(ctx)
        self.assertEqual(ctx.skill.call_count, 4)
        ctx.remove_host_npc.assert_called_once_with(1)

    def test_stagger_counts_rising_edges_and_health_steps(self):
        row = dict(health=100, staggering=False, staggers=0, drops=[])
        for health, staggering in ((99.5, True), (90, True), (90, False)):
            row = combat.bash_step(row, health, staggering)
        self.assertEqual(row["drops"], [9.5])
        self.assertFalse(combat.bash_counts(row, complete=True))
        self.assertEqual(len(combat.bash_counts(combat.bash_step(row, 85, True))), 2)
        with self.assertRaises(Missing):
            combat.bash_step(row, None, False)

    def test_noise_and_sound_must_coincide(self):
        self.assertFalse(combat.heard(dict(target_noise=1, sound=50.1), 50))
        self.assertEqual(len(combat.heard(dict(target_noise=0, sound=50), 50)), 2)
        ctx = context(2)
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, target_noise=1, sound=0), dict(ok=True, sound=60)]
        with self.assertRaises(Inconclusive):
            play.CombatActions.expect_heard(ctx, 1, 2)
        self.assertEqual(ctx.game.return_value.rpc.call_count, 2)


class Fighting(unittest.TestCase):
    def test_target_flip_fails_even_if_it_could_flip_back(self):
        ctx = context(2)

        def host(frame, target):
            return {"frames": {"frames": frame}, "world": {"35": {"ai": {"combat_target": target}}}}

        ctx.game.return_value.read_status.side_effect = [host(10, 20), host(200, 0), host(310, 20)]
        with self.assertRaisesRegex(Failure, "flipped"):
            party_aggro.holds_target(ctx, 35, 20)
        self.assertEqual(ctx.game.return_value.read_status.call_count, 2)
        self.assertEqual(ctx.observe.call_args_list[0].kwargs["row"], dict(frame=200, target=0))

    def test_host_and_guest_targets_use_guest_ids(self):
        ctx = context()
        for second, target in (("", 91), ("client", 0x14)):
            ctx.game.return_value.read_status.return_value = {"world": {
                "91": {"player": True}, "88": {"ai_state": {"combat_target": target}}}}
            self.assertEqual(party_aggro.guest_target(ctx, 88, second), dict(actual=target, wanted=target))
        self.assertEqual(ctx.game.return_value.read_status.call_count, 2)
        self.assertFalse(combat.frames(310, 10, 300))
        self.assertTrue(combat.frames(309, 10, 300))

    def test_fleeing_evidence_beats_an_unreadable_player(self):
        self.assertFalse(combat.fleeing_players(dict(host=False, guest=False)))
        self.assertEqual(len(combat.fleeing_players(dict(host=True, guest=True))), 2)
        self.assertEqual(combat.fleeing_players(dict(host=None, guest=True)), ["guest reads fleeing"])
        with self.assertRaises(Missing):
            combat.fleeing_players(dict(host=None, guest=False))


class KillMoves(unittest.TestCase):
    def test_pair_entry_uses_frames_only_on_guest_replay(self):
        row = dict(idle=12, expected_idle=12, player=100, wolf=101)
        self.assertFalse(combat.paired(row, by_frames=True, entry_seconds=0.25))
        self.assertTrue(combat.paired(row, by_frames=False, entry_seconds=0.25))
        self.assertFalse(combat.paired(dict(row, wolf=100.25), by_frames=False, entry_seconds=0.25))
        self.assertEqual(len(combat.paired(dict(row, idle=1, wolf=102), by_frames=True, entry_seconds=0.25)), 2)

    def test_wolf_timing_has_different_death_limits_and_keeps_all_findings(self):
        row = dict(attacker="guest", expected_killer=33, killer=33, pulled=None, watcher_samples=1, slowest=dict(host=1, guest=1),
                   host=dict(start=1.25, blow=3.25, layout=[50, -179, 1]),
                   guest=dict(start=1, blow=3, died=3.8, layout=[50, 179, 1]))
        self.assertFalse(combat.wolf_pair(row, 15))
        with self.assertRaisesRegex(Missing, "start"):
            combat.wolf_pair(dict(row, host=dict(row["host"], start=None)), 15)
        with self.assertRaises(Missing):
            combat.wolf_pair(dict(row, watcher_samples=0), 15)
        row["attacker"] = "host"
        self.assertIn("stood", combat.wolf_pair(row, 15)[0])
        row.update(slowest=dict(host=0.35, guest=1), pulled=dict(time=4))
        row["guest"].update(start=2, layout=[80, 90, 80])
        self.assertEqual(len(combat.wolf_pair(row, 15)), 8)
        self.assertEqual(len(combat.wolf_pair(dict(row, slowest={}), 15)), 8)

    def test_backstab_detects_early_owner_and_copy_separately(self):
        good = dict(start=0, blow=2, death=2, early=[])
        self.assertFalse(combat.backstab(good))
        self.assertEqual(len(combat.backstab(dict(good, death=0.4, early=[1.9]))), 2)

    def test_table_death_by_word_and_both_attacker_directions(self):
        def half(died, blow):
            actor = dict(entered=True, paired=False, synced=False)
            return dict(attacker=actor, victim=dict(actor, died=died), blow=blow, deferred_kill=False, kill_queued=False)

        for attacker, other in (("", "client"), ("client", "")):
            rows = {attacker: half(4, 4), other: half(4.25, None)}
            times, problems = combat.pair_deaths(rows, attacker, 2)
            self.assertFalse(problems)
            self.assertEqual(times["deaths_apart_s"], 0.25)
            rows[attacker].update(blow=4.11, kill_queued=True)
            rows[other]["victim"].update(died=5, synced=True, entered=False)
            rows[other]["blow"] = 4.1
            _, problems = combat.pair_deaths(rows, attacker, 2)
            self.assertEqual(len(problems), 6, problems)

    def test_aligned_positions_count_post_slide_samples_on_each_actors_clock(self):
        entries = []
        for g, t in (("", 1), ("client", 1.25)):
            entries.append(dict(game=g, kind="state", who="attacker", state={"kill_move": True}, time=t))
            for actor, x in (("attacker", 0), ("victim", 25)):
                entries.append(dict(game=g, kind="pos", who=actor, time=t+0.5, pos=[x, 0, 0], yaw=0))
        blows = {"": None, "client": None}
        self.assertFalse(combat.alignment(combat.separation(entries, blows, "", "client", 2, 0.4)))
        entries[-1]["pos"] = [55, 0, 40]
        self.assertEqual(len(combat.alignment(combat.separation(entries, blows, "", "client", 2, 0.4))), 2)
        with self.assertRaises(Missing):
            combat.separation(entries[:-1], blows, "", "client", 2, 0.4)

    def test_ragdoll_coordinate_limits_and_opposite_quaternions(self):
        body = dict(position=[0, 0, 0], rotation=[0, 0, 0, 1], in_world=True, motion=1, awake=False)
        other = dict(body, position=[1, 1, 1], rotation=[0, 0, 0, -1])
        rows = {"": [body], "client": [other]}
        self.assertFalse(combat.ragdoll_problems(rows, settled=True))
        other.update(awake=True, motion=4, in_world=False, position=[1.1, 0, 0])
        self.assertEqual(len(combat.ragdoll_problems(rows, settled=True)), 4)
        self.assertTrue(combat.ragdoll_problems({"": [], "client": []}))

    def test_plain_swing_and_crossed_death_are_distinct(self):
        self.assertTrue(combat.strict_pair(dict(action=None, problems=[])))
        self.assertFalse(combat.strict_pair(dict(action="pa_Test", problems=[])))
        self.assertFalse(death.one_winner({"": True, "client": False}))
        for down in (True, False):
            self.assertTrue(death.one_winner({"": down, "client": down}))

    def test_drag_must_reach_the_owner_while_dead(self):
        self.assertFalse(combat.dragged(dict(dragged=20, moved=10, down=True)))
        self.assertEqual(len(combat.dragged(dict(dragged=20, moved=9, down=False))), 2)


class NativeDeath(unittest.TestCase):
    def setUp(self):
        self.standing = dict(ok=True, native_dead=False, bleedout=False, watching=0, stage="hidden", process_level=0,
                             vertical_input=False, health=100, cell=2, position=[0, 0, 0], hands=[0, FIREBOLT],
                             abilities=[9, 9, 8], active=[9, 8])
        self.fallen = dict(self.standing, native_dead=True, stage="counting", seconds=10)

    def test_countdown_preserves_the_open_lower_bound_and_requires_a_living_host(self):
        self.assertTrue(native_death.counting(self.standing, self.fallen))
        for seconds in (0, 11):
            self.assertFalse(native_death.counting(self.standing, dict(self.fallen, seconds=seconds)))
        self.assertFalse(native_death.counting(self.fallen, self.fallen))

    def test_wipe_cannot_end_during_the_hold(self):
        ctx = context(2)
        wiped = dict(self.fallen, stage="wiped")
        ctx.game.return_value.rpc.side_effect = [wiped, self.standing, wiped, wiped]
        with self.assertRaisesRegex(Failure, "wipe ended"):
            native_death.hold_wipe(ctx, 7)
        self.assertEqual(ctx.game.return_value.rpc.call_count, 2)

    def test_both_games_are_read_once_per_poll_and_cannot_combine_different_rounds(self):
        ctx = context(2)
        ctx.game.return_value.rpc.side_effect = [self.standing, self.standing, self.fallen, self.fallen]
        with self.assertRaisesRegex(Failure, "host dead") as error:
            native_death.observe(ctx, "counting", death.counting)
        self.assertNotIsInstance(error.exception, Inconclusive)
        self.assertEqual(ctx.game.return_value.rpc.call_count, 4)
        self.assertEqual(ctx.observe.call_args.kwargs["row"]["host"], self.fallen)
        ctx.game.return_value.rpc.side_effect = [None, self.fallen, self.standing, self.fallen]
        self.assertEqual(native_death.observe(ctx, "counting", death.counting)["guest"], self.fallen)

    def test_missing_actor_and_unreadable_controller_do_not_establish_recovery(self):
        ctx = context()
        for field in ("native_dead", "watching", "vertical_input", "health", "bleedout", "process_level"):
            ctx.game.return_value.rpc.side_effect = [self.standing, dict(self.standing, **{field: None})]
            with self.subTest(field=field), self.assertRaises(Inconclusive):
                native_death.observe(ctx, "standing", death.standing)
        self.assertTrue(native_death.standing(self.standing, self.standing))

    def test_dead_follow_through_door_and_live_return_are_different(self):
        rows = dict(host=self.standing, guest=self.fallen)
        self.assertFalse(death.outside(rows, 1))
        self.assertTrue(death.outside(rows, 2))
        rows["guest"] = dict(self.standing, position=[0, 0, 32])
        self.assertTrue(death.outside(rows, 1))
        self.assertFalse(death.outside(rows, 1, revived=True))
        rows["guest"].update(cell=3, position=[0, 0, 32.1], watching=2, vertical_input=True, health=0)
        self.assertEqual(len(death.outside(rows, 1, revived=True)), 5)

    def test_actual_hands_and_ability_multiplicity_survive_but_the_blessing_does_not(self):
        blessing = native_death.BLESSING
        hands = self.standing["hands"]
        rows = dict(guest=self.standing)
        self.assertFalse(death.restored(rows, hands, [8, 9, 9], blessing))
        self.assertTrue(death.prepared(rows, FIREBOLT, blessing))
        rows["guest"] = dict(self.standing, active=[blessing])
        self.assertFalse(death.prepared(rows, FIREBOLT, blessing))
        rows["guest"].update(hands=[FIREBOLT, 0], abilities=[9, 8])
        self.assertEqual(len(death.restored(rows, hands, [8, 9, 9], blessing)), 3)
        with self.assertRaises(Missing):
            death.prepared(dict(guest=dict(self.standing, hands=[])), FIREBOLT, blessing)


class Respawn(unittest.TestCase):
    def test_clocks_must_advance_on_both_games_without_a_load_or_revival(self):
        rows = {g: dict(hour=17.051, down=True, online=True) for g in play.GAMES}
        start = {g: 17 for g in play.GAMES}
        self.assertFalse(death.clocks(rows, start))
        self.assertFalse(death.wipe_changes(rows, start))
        rows[""].update(hour=16.98, down=False)
        rows["client"].update(hour=18.1, online=False)
        self.assertEqual(len(death.wipe_changes(rows, start)), 4)
        self.assertTrue(death.clocks(rows, start))

    def test_noon_checkpoint_names_and_rollback(self):
        rows = {g: dict(hour=12, down=False, online=True) for g in play.GAMES}
        self.assertFalse(death.checkpoint(rows))
        rows["client"].update(down=True, online=False)
        rows[""]["hour"] = 17
        self.assertEqual(len(death.checkpoint(rows)), 3)
        names = {"": "Ana", "client": "Ben"}
        self.assertFalse(death.rollback(dict(names=names, wolf=False), names))
        wrong = dict(names={"": "Ben", "client": "Ana"}, wolf=True)
        self.assertEqual(len(death.rollback(wrong, names)), 3)

    def test_swords_combat_hold_and_revive_controls(self):
        before = dict(loose={"": [1], "client": []}, carried=1)
        self.assertFalse(death.retained(before, before))
        self.assertEqual(len(death.retained(dict(loose={"": [1, 2], "client": [3]}, carried=0), before)), 3)
        held = dict(online=True, down=True, dead=True, copy_dead=True, elapsed=6)
        self.assertFalse(death.held(held))
        self.assertEqual(len(death.held(dict(held, online=False, copy_dead=False))), 2)
        with self.assertRaises(Missing):
            death.held(dict(held, copy_dead=None))
        row = dict(dead=False, knock=0, health=1, footing=0, input=True)
        self.assertFalse(death.controls(row, 0))
        self.assertEqual(len(death.controls(dict(dead=True, knock=1, health=0, footing=1, input=False), 0)), 5)

    def test_native_recovery_text_and_different_travel_clock(self):
        self.assertFalse(death.countdown("You have fallen. Returning in 10 s."))
        self.assertTrue(death.countdown("Returning to the party."))
        row = dict(victim=[0, 0, 250], survivor=[0, 0, 0], elapsed=9, spectating=0)
        self.assertFalse(death.revival(row, False))
        row.update(elapsed=8, spectating=1, victim=[0, 0, 251])
        self.assertEqual(len(death.revival(row, False)), 3)
        self.assertEqual(len(death.revival(row, True)), 2)

    def test_wall_and_lowest_footing_use_unrounded_clearance(self):
        self.assertFalse(death.wall(dict(gap=300, ray=dict(hit=True, ref=20))))
        self.assertEqual(len(death.wall(dict(gap=301, ray=dict(hit=True, ref=0)))), 2)
        row = dict(deepest=-20, at=[1, 2, 3], state=0, end_gap=20)
        self.assertFalse(death.floor(row, 0))
        self.assertEqual(len(death.floor(dict(row, deepest=-20.1, end_gap=20.1, state=1), 0)), 3)

    def test_camera_ray_allows_an_actor_but_rejects_a_wall_and_a_wrong_mode(self):
        row = dict(following=99, state=9, sight=dict(hit=True, layer=30))
        self.assertFalse(death.camera(row, 30, 9))
        self.assertEqual(len(death.camera(dict(row, state=0, sight=dict(hit=True, layer=2)), 30, 9)), 2)
        with self.assertRaises(Missing):
            death.camera(dict(row, sight=None), 30)
        self.assertFalse(death.camera(dict(row, sight=None, position=[0, 0, 0], followed_head=[0, 0, 10]), 30))


class CombatPolls(unittest.TestCase):
    def test_bash_health_and_frame_are_one_observation_even_at_the_sixtieth_frame(self):
        for attacker, victim in (("", "client"), ("client", "")):
            ctx = context(2)
            ctx.player_health.return_value = 100
            game = ctx.game.return_value
            game.read_status.side_effect = [
                dict(world={"20": dict(values=dict(health=health))}, frames=dict(frames=frame))
                for frame, health in ((1, 100), (2, 89), (3, 89), (4, 89), (64, 89), (65, 89))]
            game.rpc.side_effect = [dict(ok=True, missing=[], values={"IsBlocking": True})] + [
                dict(ok=True, missing=[], values={"IsStaggering": flag}) for flag in (True, True, False, False, False)]
            fights.bash(ctx, attacker, victim)
            ctx.player_health.assert_called_once_with(victim)
            self.assertEqual(ctx.press.call_args_list, [call(attacker, "left"), call(attacker, "right")])
            self.assertEqual(ctx.release.call_args_list, [call(attacker, "right"), call(attacker, "left")])
            self.assertEqual(game.read_status.call_count, 6)
            self.assertEqual(game.rpc.call_count, 6)
            final = ctx.observe.call_args.kwargs["row"]
            self.assertEqual((final["frame"], final["drops"], final["staggers"]), (65, [11], 1))

    def test_aggression_retains_both_directions_and_the_hidden_host_control(self):
        for first, hidden in (("", False), ("client", False), ("client", True)):
            with self.subTest(first=first, hidden=hidden), patch.object(party_aggro, "ROOT") as root:
                ctx = context()
                second = "" if first else "client"
                targets = {"": 20, "client": 71}
                victims = {"": 11, "client": 12}
                ctx.client_on_host.return_value = 71
                ctx.spawn_host_npc.return_value = 11, 2, 12
                ctx.host_npc_health.side_effect = [90, 90, 80, 80, 70, 70, 60, 60, 50]
                ctx.host_world.side_effect = [dict(ai=dict(combat_target=targets[g])) for g in (first, second)]
                health, target = 100, targets[second]
                guest = dict(world={"12": dict(ai_state=dict(combat_target=20 if second else 72)), "72": dict(player=True)})
                reads = []
                for _ in range(6):
                    reads += [dict(world={"11": dict(values=dict(health=health), ai=dict(combat_target=target))}), guest]
                    health -= 10
                end = dict(frames=dict(frames=380), world={"11": dict(values=dict(health=50), ai=dict(combat_target=target))})
                game = ctx.game.return_value
                game.read_status.side_effect = reads + [guest, dict(frames=dict(frames=80)), end, end, guest]
                game.rpc.return_value = dict(ok=True)
                party_aggro.late_damage(ctx, first, hidden)
                self.assertEqual(ctx.cast_spell.call_args_list,
                                 [call(g, victims[g], FIREBOLT) for g in [first] + [second] * 4])
                self.assertEqual(game.rpc.call_count, 14)
                self.assertEqual(game.read_status.call_count, 17)
                archive = (root / "build/aggro-evidence" / "file").write_text.call_args.args[0]
                self.assertEqual([r["health"] for r in json.loads(archive)], [100, 90, 80, 70, 60, 50, 50])
                ctx.remove_host_npc.assert_called_once_with(11)
                hidden_commands = [c for c in ctx.console_on.call_args_list if "invisibility" in c.args[1]]
                self.assertEqual(hidden_commands, [call("", f"player.setav invisibility {v}") for v in (1, 0, 0)] if hidden else [])

    def test_walk_back_needs_both_target_and_horizontal_distance_in_the_same_poll(self):
        ctx = context(2)
        ctx.client_on_host.return_value = 44
        ctx.resolve.return_value = 22
        game = ctx.game.return_value
        game.read_status.side_effect = [
            dict(world={"22": dict(placement=dict(position=[0, 0, 0])), "44": dict(placement=dict(position=[x, 0, 700]))})
            for x in (301, 300)]
        game.rpc.return_value = dict(ok=True, controller_target=44, candidates=[], target_position=[300, 0, 700])
        row = play.CombatActions.closes_in(ctx, 22)
        ctx.act.assert_called_once()
        self.assertEqual((game.rpc.call_count, game.read_status.call_count), (2, 2))
        self.assertEqual(row["gap"], 300)
        bad = dict(npc=[0, 0, 0], guest=[301, 0, 0], target="14")
        self.assertEqual(len(combat.closing(bad, 44, 300)), 2)
        with self.assertRaises(Missing):
            combat.closing(dict(bad, npc=None), 44, 300)

    def test_missing_floor_rays_never_count_as_clear_space(self):
        ctx = context()
        ctx.game.return_value.rpc.side_effect = [dict(ok=True), dict(ok=True, ray=dict(hit=False)),
                                                 dict(ok=True, ray=dict(hit=True, layer=1, point=[0, 0, 10]))]
        with self.assertRaises(Inconclusive):
            play.CombatActions.floor_beneath(ctx, "", 0, 0, 0)
        self.assertIsNone(play.CombatActions.floor_beneath(ctx, "", 0, 0, 0))
        self.assertEqual(play.CombatActions.floor_beneath(ctx, "", 0, 0, 0), 10)

    def test_survey_keeps_a_plain_swing_and_propagates_crashes_and_gaps(self):
        ctx = context(2)
        rows = Mock(side_effect=[None, {"paired": False}])
        classify = lambda row: combat.expected(row["paired"], True, "pair")
        last, problems = play.observe_window(ctx, "pair", rows, classify, 3)
        self.assertEqual(last, {"paired": False})
        self.assertEqual(problems, classify(last))
        self.assertEqual(rows.call_count, 2)
        with self.assertRaises(Inconclusive):
            play.observe_window(ctx, "pair", lambda: None, classify, 3)
        with self.assertRaises(GameCrash):
            play.observe_window(ctx, "pair", Mock(side_effect=GameCrash("game exited")), classify, 3)

    def test_crossed_pair_keeps_two_deaths_without_waiting_for_an_apparent_winner(self):
        ctx = context()
        ctx.death_state.side_effect = [dict(down=v) for v in (True, True, True, False)]
        with self.assertRaisesRegex(Failure, "both players died"):
            play.watch_exchange(ctx)
        self.assertEqual(ctx.death_state.call_count, 2)

    def test_failed_moving_backstab_releases_attacks_and_both_movements(self):
        ctx, trace = context(), Mock()
        trace.wait.side_effect = Failure("no backstab")
        ctx.release.side_effect = [RuntimeError("release"), None, None]
        with self.assertRaisesRegex(Failure, "no backstab"):
            fights.moving_backstab(ctx, trace, 42)
        self.assertEqual(ctx.press.call_args_list, [call("", "forward"), call("client", "strafe_left"), call("", "right")])
        self.assertEqual(ctx.release.call_args_list, [call("", "right"), call("", "forward"), call("client", "strafe_left")])
        self.assertEqual(len(ctx.cleanup_errors), 1)

    def test_missing_guest_cannot_erase_a_revived_host(self):
        ctx = context(2)
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, native_dead=False, stage="hidden"), None]
        with self.assertRaisesRegex(Failure, "host native_dead") as outcome:
            native_death.hold_wipe(ctx, 2)
        self.assertEqual(type(outcome.exception), Failure)

    def test_journal_load_requires_a_different_shared_world(self):
        rows = {game: dict(world=3, hour=12, down=False, online=True) for game in play.GAMES}
        self.assertFalse(death.checkpoint(rows, 2))
        self.assertTrue(death.checkpoint(rows, 3))
        rows["client"]["world"] = 2
        self.assertTrue(death.checkpoint(rows, 1))
        self.assertEqual(len(death.wipe_changes(rows, {"": 12, "client": 12}, 3)), 3)

    def test_blocked_aim_releases_every_button_without_turning_a_crash_into_a_miss(self):
        for error, expected in ((Failure("aim refused"), Inconclusive), (GameCrash("exit"), GameCrash)):
            ctx = context()
            ctx.face.side_effect = [None, error]
            with self.assertRaises(expected):
                play.cross_swings(ctx, Mock(), {"": 1, "client": 2}, first=None)
            held = [("", "forward"), ("client", "strafe_left"), ("", "right")]
            self.assertEqual(ctx.player_command.call_args_list, [
                call(game, dict(cmd="input", button=key, down=down)) for down in (True, False) for game, key in held])

    def test_dead_guest_follows_and_the_new_enemy_binding_is_used_with_five_seconds(self):
        ctx = context(2)
        ctx.spawn_host_npc.return_value = 0xFF100, 13, 0xFF200
        ctx.player_snapshot.return_value = dict(state=dict(hands=[0, 0]), values=dict(magicka=40), effects=[])
        ctx.death_state.return_value = dict(spectating=1)
        game = ctx.game.return_value
        game.read_status.return_value = dict(game=dict(death=dict(down=True)), world={"20": dict(state=dict(dead=True))})
        game.rpc.return_value = dict(ok=True, following=21, sight=dict(hit=False))
        ctx.host_npc_state.side_effect = [dict(session_id=-1), dict(session_id=22), dict(dead=True)]
        ctx.copy_of.return_value = 0xFF201
        ctx.actors_on.return_value = {str(0xFF201): dict(dead=True)}
        with patch.object(play, "fight_player"), patch.object(play, "witness_death"), patch.object(play, "hold_death"), \
             patch.object(play, "recover") as recover:
            play.CombatActions.death_spectate_respawn(ctx, "client", travel_down=True)
        ctx.copy_of.assert_called_once_with("client", 22)
        self.assertEqual(ctx.both_go.call_args_list, [call(play.INN), call(play.HOME_CELL)])
        self.assertEqual(recover.call_args.args[4], 0xFF201)
        self.assertEqual(ctx.wait_for.call_args.args[0], "the enemy's copy dies too")
        self.assertEqual(ctx.wait_for.call_args.args[2], 5)
        ctx.actors_on.assert_called_once_with("client", live=True)

    def test_approach_fails_with_the_last_real_target_and_no_diagnostic_reread(self):
        ctx = context()
        ctx.client_on_host.return_value = 44
        ctx.resolve.return_value = 22
        game = ctx.game.return_value
        game.read_status.return_value = dict(world={"22": dict(placement=dict(position=[0, 0, 0])),
                                                   "44": dict(placement=dict(position=[0, 100, 0]))})
        game.rpc.return_value = dict(ok=True, controller_target=20, candidates=[], target_position=[0, 100, 0])
        with self.assertRaisesRegex(Failure, "controller target 14") as outcome:
            play.CombatActions.closes_in(ctx, "npc", seconds=3)
        self.assertIs(type(outcome.exception), Failure)
        ctx.act.assert_called_once()
        game.read_status.assert_called_once_with(live=True)
        game.rpc.assert_called_once()
        self.assertEqual(ctx.observe.call_args.kwargs["row"]["target"], "14")
        game.rpc.return_value["controller_target"] = 44
        self.assertEqual(play.CombatActions.closes_in(ctx, "npc", seconds=3)["target"], "2C")

    def test_guest_spell_needs_damage_even_if_the_wolf_is_already_in_a_pair(self):
        ctx = context(2)
        ctx.host_npc_health.return_value = 35
        ctx.host_world.side_effect = [dict(values=dict(health=35), state=dict(dead=False)),
                                      dict(values=dict(health=0), state=dict(dead=True))]
        ctx.game.return_value.rpc.return_value = dict(ok=True, in_kill_move=True)
        self.assertTrue(play.strike_wolf(ctx, 11, 21, 33, "spell", 1))
        ctx.cast_spell.assert_called_once_with("client", 21, FIREBOLT)
        self.assertEqual(ctx.host_world.call_count, 2)
        ctx.game.return_value.rpc.assert_called_once()
