"""Replay combat, death and aggression observations without games."""
import json
import math
import unittest
from unittest.mock import MagicMock, Mock, call, patch

from .actions import combat as play
from .actions.story import StoryActions
from .actions.traps import TrapActions
from .checks import Missing, combat, death
from .common import FIREBOLT, FLAMES
from .errors import GameCrash, Inconclusive, TestFailure as Failure
from .actions import duels, fallen, fights, inn_wall, native_death, party_aggro, unrelenting_force
from .offline import offline
from .scenarios.combat import (
    client_melee_kill_credit, friendly_fire_guest_lands_once, fus_ro_dah_guest_hits_host,
    native_death as native_death_scenario, spectator_watches_kill_move,
)
from .scenarios.world import death_host_npc


def context(times=1):
    ctx = offline(times)
    ctx.hit_lands = play.CombatActions.hit_lands.__get__(ctx)
    ctx.copy_health_matches = play.CombatActions.copy_health_matches.__get__(ctx)
    return ctx


class Hits(unittest.TestCase):
    def test_crossed_swings_pass_crossed_or_with_one_pair_but_not_with_none(self):
        # kill-moves-cross, 2026-12-18 09:18: the host's pa_KillMoveD started, the guest's swing stayed plain (R2).
        self.assertEqual(combat.exchange({"": "pa_KillMoveD", "client": "pa_KillMoveA"}), (["", "client"], []))
        self.assertEqual(combat.exchange({"": "pa_KillMoveD", "client": None}), ([""], []))
        self.assertEqual(combat.exchange({"": None, "client": None}), ([], ["no pair started on either game"]))
        self.assertFalse(combat.exchange_winner([""], ""))
        self.assertEqual(combat.exchange_winner([""], "client"), ["client survived, but only host started a pair"])
        self.assertFalse(combat.exchange_winner(["", "client"], "client"))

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
        self.assertIn("second", combat.single_hit(dict(good, after=94))[0])

    def test_firebolt_counts_applications_and_bounds_the_entire_burn(self):
        effect = dict(magnitude=30, resistance_factor=0.8, difficulty=0.5,
                      taper_duration=1, taper_weight=0.3, taper_power=2)
        # Impact 12, burn at most 1.2. A small late drop is part of this cast.
        row = dict(weapon="firebolt", before=100, settled=88, after=87, asked=0, target=0,
                   effect=effect, applications=1, sources=[42], caster=42)
        self.assertFalse(combat.single_hit(row))
        self.assertTrue(combat.single_hit(dict(row, sources=[43])))
        for count in (0, 2):
            self.assertTrue(combat.single_hit(dict(row, applications=count)))
        for loss in (11, 12 + 2 * 1.2, 24):
            self.assertTrue(combat.single_hit(dict(row, after=100-loss)))
        with self.assertRaises(Missing):
            combat.single_hit(dict(row, effect={}))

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

    def lydia(self, ctx, owner, copies):
        ctx.host_npc_health.side_effect = owner
        ctx.actors_on.side_effect = copies
        return fights.Opponent(ctx, 11, 33, "Lydia")

    def test_copy_damage_cannot_disappear_during_the_cast(self):
        ctx = context(2)
        lydia = self.lydia(ctx, [100, 100, 80], [{"33": {"health": 94}}, {"33": {"health": 80}}])
        ctx.stop_casting.side_effect = RuntimeError("release")
        with self.assertRaisesRegex(Failure, "6 below"), lydia.guest_casting_flames():
            lydia.expect_only_host_hurts_her()
        ctx.cast_spell.assert_called_once_with("guest", 33, FLAMES)
        self.assertEqual(ctx.host_npc_health.call_count, 2)
        self.assertEqual(str(ctx.cleanup_errors[0]), "release")

    def test_copy_gap_does_not_recast_and_hud_feedback_still_runs(self):
        ctx = context(2)
        lydia = self.lydia(ctx, [100, 99, 0, 0], [{}, {"33": {"health": 1}}, {"33": {"health": 0}}])
        with lydia.guest_casting_flames():
            lydia.expect_only_host_hurts_her()
        lydia.expect_hit_shown()
        ctx.cast_spell.assert_called_once()
        ctx.stop_casting.assert_called_once_with("guest")
        ctx.health_bar_shows.assert_called_once_with("client", 33)

    def test_host_must_see_the_guest_casting_flames(self):
        ctx = context()
        ctx.other_player.return_value = 7
        for casting, error in (([0, FLAMES, 0, 0], None), ([FLAMES, 0, 0, 0], Failure), (None, Inconclusive)):
            ctx.actors_on.return_value = {"7": {"casting": casting}}
            lydia = fights.Opponent(ctx, 11, 33, "Lydia")
            with self.subTest(casting=casting):
                if error is None:
                    lydia.expect_guest_seen_casting()
                    continue
                with self.assertRaises(Failure) as raised:
                    lydia.expect_guest_seen_casting()
                self.assertIs(type(raised.exception), error)

    def test_fire_must_show_on_both_games_and_go_out_on_both(self):
        shown = {"host": [5], "guest": [5, 9]}
        ctx = context()
        ctx.actor_snapshot.side_effect = lambda who, actor: {"visuals": shown[who]}
        lydia = fights.Opponent(ctx, 11, 33, "Lydia")
        lydia.expect_burning()
        with self.assertRaisesRegex(Failure, "still visible"):
            lydia.expect_fire_out()
        shown["host"] = []
        with self.assertRaisesRegex(Failure, "guest.*still visible"):
            lydia.expect_fire_out()
        shown["guest"] = [9]
        lydia.expect_fire_out()
        with self.assertRaisesRegex(Failure, "no burning"):
            lydia.expect_burning()

    def test_guest_kills_the_wolf_through_the_whole_scenario(self):
        for killer, host_xp, error in ((20, (15, 0), None), (99, (15, 0), "killer"), (20, (15, 1), "expected no change")):
            with self.subTest(killer=killer, host_xp=host_xp):
                ctx = context(3)
                ctx.spawn_host_npc.return_value = 11, 2, 33
                ctx.other_player.return_value = 20
                ctx.actors_on.return_value = {"33": dict(health=0, rotation=[0, 0, 1], dead=True, actual=[0, 0, 0])}
                health = iter([40, 30, 30])
                ctx.host_npc_health.side_effect = lambda npc: next(health, 0)
                blows = iter([dict(values=dict(health=30), state=dict(dead=False)), dict(values=dict(health=0), state=dict(dead=True))])
                after = dict(placement=dict(position=[0, 0, 0]), ai=dict(killer=killer))
                ctx.host_world.side_effect = lambda npc: next(blows, after)
                ctx.actor_snapshot.return_value = dict(state=dict(dead=True))
                ctx.game.return_value.rpc.return_value = dict(ok=True, in_kill_move=False)
                ctx.game.return_value.read_status.side_effect = [{"frames": {"frames": n}} for n in (7, 8)]
                ctx.player_record.return_value = {"name": "Ben"}
                ctx.chat.side_effect = lambda _: {"lines": [
                    dict(speaker="Ben:", text=ctx.say.call_args.args[1], system=False, perished=False)]}
                skills = dict(host=[(15, 0), host_xp], guest=[(15, 0), (15, 5)])
                ctx.skill.side_effect = lambda who, index: skills[who].pop(0)
                ctx.copy_health_matches = Mock()
                with patch.object(play, "comes_to_rest", return_value=[0, 0, 0]):
                    if error:
                        with self.assertRaisesRegex(Failure, error):
                            client_melee_kill_credit.run(ctx)
                    else:
                        client_melee_kill_credit.run(ctx)
                self.assertEqual(ctx.attack.call_args_list, [call("client")] * 2)
                ctx.health_bar_shows.assert_called_once_with("client", 33)

    def test_kill_move_probe_uses_the_wolf_as_lead_and_a_distinct_loaded_actor(self):
        ctx = context()
        ctx.host_npc_health.return_value = 42
        ctx.other_player.return_value = 33
        ctx.host_world.return_value = dict(values=dict(health=42), state=dict(dead=False))
        ctx.game.return_value.rpc.return_value = dict(ok=True, in_kill_move=True)
        self.assertTrue(fights.Opponent(ctx, 11, 20, "wolf").guest_strikes())
        ctx.game.return_value.rpc.assert_called_once_with(dict(cmd="kill_move_check", attacker=11, victim=33))
        ctx.attack.assert_called_once_with("client")

    def test_a_copy_must_die_soon_after_its_owner(self):
        ctx = context()
        ctx.actor_snapshot.return_value = dict(state=dict(dead=True))
        ctx.actors_on.return_value = {"33": dict(dead=True)}
        wolf = fights.Opponent(ctx, 11, 33, "wolf")
        wolf.expect_dead()
        self.assertEqual([c.args[2] for c in ctx.wait_for.call_args_list], [10, 5])
        ctx.actors_on.return_value = {"33": dict(dead=False)}
        with self.assertRaisesRegex(Failure, "copy dead"):
            wolf.expect_dead()

    def test_a_resurrected_npc_must_arm_and_swing_on_both_games(self):
        for worn, error in (([fights.IRON_SWORD], None), ([], "sword missing")):
            ctx, dead = context(), []
            ctx.spawn_host_npc.return_value = 11, 2, 33
            ctx.host_world.return_value = dict(placement=dict(position=[0, 0, 0], rotation=[0, 0, math.radians(30)], has_3d=True))
            ctx.console_on.side_effect = lambda who, line: dead.append(line == "B.kill") if line in ("B.kill", "B.resurrect") else None
            # A dead body lies still (life state 2, ragdoll asleep); the revived NPC stands (knock 0).
            ctx.actor_snapshot.side_effect = lambda who, actor: dict(
                state=dict(dead=dead[-1], knock=0), mod=dict(runtime=dict(life_state=2 if dead[-1] else 0)),
                ragdoll=dict(awake=False))
            # The revived NPC's new life has a new copy on the guest (34); the dead body's (33) is gone.
            ctx.actors_on.side_effect = lambda who, **options: {("34" if dead[-1] is False else "33"): dict(
                dead=dead[-1], equipped=worn, session_id=2, has_3d=True)}
            with self.subTest(worn=worn), patch.object(fights, "AnimTrace") as traced:
                if error:
                    with self.assertRaisesRegex(Failure, error):
                        death_host_npc.run(ctx)
                    traced.assert_not_called()
                else:
                    death_host_npc.run(ctx)
                    ctx.place_before.assert_called_once_with("host", 11, fights.MELEE_GAP, bearing=30)
                    trace = traced.return_value.__enter__.return_value
                    self.assertEqual([c.args[0] for c in trace.wait.call_args_list], ["", "client"])
                    self.assertEqual([c.args[0] for c in trace.wait_state.call_args_list], ["", "client"])
            self.assertEqual(dead, [True, False])
            ctx.copy_of.assert_not_called()

    def test_the_resurrect_waits_for_the_death_to_play_out(self):
        # death-host-npc: resurrected 0.08 s after its death the bandit never drew, vanilla too (2026-12-20).
        for row, error in ((dict(mod=dict(runtime=dict(life_state=1)), ragdoll=dict(awake=True)), "life state"),
                           (dict(mod=dict(runtime=dict(life_state=2)), ragdoll=dict(awake=True)), "ragdoll awake"),
                           (dict(mod=dict(runtime=dict(life_state=2)), ragdoll=dict(awake=3)), "ragdoll awake"),
                           (dict(mod=dict(runtime=dict(life_state=2)), ragdoll=dict(awake=False)), None),
                           # death-host-npc 20261220-112619: the reading counts awake bodies, 0 once it sleeps.
                           (dict(mod=dict(runtime=dict(life_state=2)), ragdoll=dict(awake=0)), None)):
            ctx = context()
            ctx.actor_snapshot.return_value = row
            with self.subTest(row=row):
                bandit = fights.Opponent(ctx, 11, 33, "fighter")
                if error:
                    with self.assertRaisesRegex(Failure, error):
                        bandit.lies_still()
                else:
                    bandit.lies_still()

    def test_the_host_stands_in_the_fighter_s_view(self):
        # death-host-npc probe 2026-12-20 22:15: placed behind the revived bandit (97-174 degrees off its facing), the
        # still host was never detected (outside CalculateLOS's cone, 37768) and it never swung; in view it always did.
        ctx = context()
        ctx.host_world.return_value = dict(placement=dict(position=[0, 0, 0], rotation=[0, 0, math.radians(250)], has_3d=True))
        npc = fights.Opponent(ctx, 11, 33, "fighter")
        with patch.object(fights, "AnimTrace"), npc.attacking_host():
            pass
        ctx.place_before.assert_called_once_with("host", 11, fights.MELEE_GAP, bearing=250)
        ctx.host_world.assert_called_with(11)
        ctx.host_world.return_value = {}
        with self.assertRaisesRegex(Inconclusive, "rotation"), npc.attacking_host():
            pass

    def test_a_revived_npc_s_copy_is_found_by_session_through_the_change(self):
        # death-host-npc 20261220-100304: the guest still showed the dead body's copy (DBC) when the host's NPC revived,
        # then retired it for a new one; a copy read once waited for DBC, already gone.
        ctx = context(times=3)
        ctx.actor_snapshot.return_value = dict(state=dict(dead=False))
        npc = fights.Opponent(ctx, 11, 33, "fighter")
        npc.session = 2
        readings = iter([{"33": dict(dead=True, session_id=2, has_3d=True)},
                         {"33": dict(dead=True, session_id=2, has_3d=True), "34": dict(dead=False, session_id=2, has_3d=False)},
                         {"34": dict(dead=False, session_id=2, has_3d=True)}])
        ctx.actors_on.side_effect = lambda who, **options: next(readings)
        npc.expect_alive()
        self.assertEqual(npc.copy, 34)
        for rows, error in (({"34": dict(dead=True, session_id=2, has_3d=True)}, "copy dead"),
                            ({"34": dict(dead=False, session_id=2, has_3d=True),
                              "35": dict(dead=False, session_id=2, has_3d=True)}, "multiple copies"),
                            ({"34": dict(dead=False, session_id=2, has_3d=False)}, "has no model"),
                            ({}, "no copy with this session id")):
            ctx.actors_on.side_effect = lambda who, rows=rows, **options: rows
            with self.subTest(error=error), self.assertRaisesRegex(Failure, error):
                npc.expect_alive()

    def test_each_player_is_thrown_gets_up_and_walks(self):
        ctx = context()
        ctx.my_position.side_effect = [[0, 0, 0], [31, 0, 0], [0, 0, 0], [30, 0, 0]]
        with patch.multiple(play, shout_settings=Mock(), player_copy=Mock(return_value=33), learn_force=Mock(), stage_shout=Mock(),
                            restore_force=Mock(), knock_state=Mock(), walk=Mock()), \
                patch.multiple(unrelenting_force, selected=Mock(), three_words=Mock()):
            with self.assertRaisesRegex(Failure, "moved 30.00"):
                fus_ro_dah_guest_hits_host.run(ctx)
            self.assertEqual([c.args[1:3] for c in play.knock_state.call_args_list],
                             [("host", 0x14), ("guest", 33)] * 2 + [("guest", 0x14), ("host", 33)])
            play.walk.assert_called_once()
            self.assertEqual([c.args[1] for c in play.restore_force.call_args_list], ["guest", "host"])

    def test_level_rollover_and_no_host_xp_reread(self):
        self.assertFalse(combat.experience(dict(before=[15, 99], after=[16, 0]), True))
        self.assertTrue(combat.experience(dict(before=[15, 99], after=[15, 99]), True))
        ctx = context()
        ctx.player_record.return_value = {"name": "Ben"}
        ctx.game.return_value.read_status.side_effect = [{"frames": {"frames": n}} for n in (7, 8)]
        xp = {"host": 0, "guest": 0}
        ctx.skill.side_effect = lambda who, _: (15, xp[who])
        before = fights.OneHanded(ctx)
        xp["guest"] = 5

        def delivered(viewer):
            self.assertEqual(viewer, "host")
            self.assertEqual(ctx.skill.call_count, 3)
            xp["host"] = 1
            who, text = ctx.say.call_args.args
            self.assertEqual(who, "guest")
            return {"lines": [dict(speaker="Ben:", text=text, system=False, perished=False)]}

        ctx.chat.side_effect = delivered
        with self.assertRaisesRegex(Failure, "expected no change"):
            before.expect_only_guest_learns()
        self.assertEqual(ctx.skill.call_count, 4)
        ctx.screen_marker.assert_not_called()

    def test_host_xp_lands_a_frame_after_guest_chat(self):
        ctx = context(3)
        ctx.player_record.return_value = {"name": "Ben"}
        ctx.chat.side_effect = lambda _: {"lines": [
            dict(speaker="Ben:", text=ctx.say.call_args.args[1], system=False, perished=False)]}
        xp = {"host": 0, "guest": 0}
        ctx.skill.side_effect = lambda who, _: (15, xp[who])
        before = fights.OneHanded(ctx)
        xp["guest"] = 5
        frames = iter((7, 7, 8))

        def status(*, live):
            self.assertTrue(live)
            self.assertTrue(ctx.chat.called)
            self.assertEqual(ctx.game.call_args, call("host"))
            n = next(frames)
            if n == 8:
                xp["host"] = 1
            return {"frames": {"frames": n}}

        ctx.game.return_value.read_status.side_effect = status
        with self.assertRaisesRegex(Failure, "expected no change"):
            before.expect_only_guest_learns()
        self.assertEqual(ctx.skill.call_count, 4)

    def test_guest_chat_marker_rejects_old_text_and_wrong_speaker(self):
        ctx = context()
        ctx.player_record.return_value = {"name": "Ben"}
        ctx.skill.side_effect = [(15, 0), (15, 0), (15, 5)] * 2
        ctx.chat.side_effect = lambda _: {"lines": [
            dict(speaker="Ben:", text="earlier", system=False, perished=False),
            dict(speaker="Ana:", text=ctx.say.call_args.args[1], system=False, perished=False)]}
        for _ in range(2):
            with self.assertRaisesRegex(Failure, "no player line"):
                fights.OneHanded(ctx).expect_only_guest_learns()
        self.assertNotEqual(ctx.say.call_args_list[0], ctx.say.call_args_list[1])
        self.assertEqual(ctx.skill.call_count, 6)

    def test_guest_cannot_send_a_party_shake(self):
        for who, other in (("guest", "host"), ("client", "")):
            ctx = context()
            with self.assertRaisesRegex(ValueError, "host"):
                StoryActions.screen_marker(ctx, who, other)
            ctx.screen.assert_not_called()
            ctx.script_call.assert_not_called()


class PartyHeldInCombat(unittest.TestCase):
    WOLF, GUEST, STAGE = 0xAAA, 0xFE, [450.0, 0.0, 100.0]

    def held(self, standing, *, fights=True, ends_when_moved=False, moves=True):
        """A free wolf fights from its second reading on, and has run at its target by then."""
        ctx = context(4)
        ctx.client_on_host.return_value, ctx.stage_spot.return_value = self.GUEST, self.STAGE
        ctx.player_command.return_value = dict(level=0)
        ctx.spawn_host_npc.return_value = self.WOLF, 7, 0xBBB
        fighter = self.GUEST if standing else 0x14
        wolf = dict(at=[60.0, 0.0, 100.0], reads=0, frozen=False, on=True)

        def world(form):
            wolf["reads"] += form == self.WOLF
            on = fights and wolf["on"] and wolf["reads"] > 1
            if form == fighter:
                return dict(ai_state=dict(in_combat=on))
            return dict(ai=dict(combat_target=fighter if on else 0), ai_state=dict(combat=int(on)),
                        placement=dict(position=list(wolf["at"])))

        def console(who, line):
            if ".setpos" in line and moves:
                self.assertTrue(wolf["frozen"])
                axis, value = line.split()[1:]
                wolf["at"]["xyz".index(axis)] = float(value)
                wolf["on"] = not ends_when_moved

        ctx.host_world.side_effect, ctx.console_on.side_effect = world, console
        ctx.freeze.side_effect = lambda who, npc: wolf.update(frozen=True)
        self.wolf = wolf
        return ctx

    def lines(self, ctx):
        return [c.args[1] for c in ctx.console_on.call_args_list]

    def test_the_wolf_fights_free_then_stands_frozen_on_the_stage_and_leaves_at_the_end(self):
        for standing in ("", "client"):
            ctx = self.held(standing)
            with play.party_held_in_combat(ctx, standing):
                ctx.spawn_host_npc.assert_called_once_with(play.WOLF)
                self.assertTrue(self.wolf["frozen"])
                self.assertEqual(self.wolf["at"], self.STAGE)
                self.assertNotIn("00000AAA.disable", self.lines(ctx))
            self.assertEqual(self.lines(ctx)[-3:], ["00000AAA.disable", "00000AAA.markfordelete", "player.stopcombat"])

    def test_a_move_that_ends_the_fight_or_leaves_the_wolf_near_the_blow_proves_nothing(self):
        for story, error in ((dict(ends_when_moved=True), "wolf combat state 0"), (dict(moves=False), "from stage")):
            ctx = self.held("", **story)
            with self.subTest(story=story), self.assertRaisesRegex(Inconclusive, error), play.party_held_in_combat(ctx, ""):
                self.fail("the wolf does not hold the fight on the stage")
            self.assertIn("00000AAA.markfordelete", self.lines(ctx))

    def test_only_a_standing_guest_needs_the_host_unseen_and_only_while_the_wolf_picks(self):
        for standing, expected in (("", []), ("client", ["player.setav invisibility 1", "player.setav invisibility 0"])):
            ctx = self.held(standing)
            with play.party_held_in_combat(ctx, standing):
                self.assertEqual([line for line in self.lines(ctx) if "invisibility" in line], expected)

    def test_a_player_who_never_fights_leaves_no_wolf_and_no_hidden_host(self):
        ctx = self.held("client", fights=False)
        with self.assertRaisesRegex(Inconclusive, "standing player in combat"), play.party_held_in_combat(ctx, "client"):
            self.fail("the party is not in combat")
        ctx.freeze.assert_not_called()
        self.assertEqual(self.lines(ctx)[-4:], ["00000AAA.disable", "00000AAA.markfordelete", "player.stopcombat",
                                                "player.setav invisibility 0"])

    def test_the_killer_swings_with_the_wolf_on_the_stage_behind_it(self):
        for stood, swings in ((0.0, True), (40.0, True), (320.0, True), (90.0, False), (180.0, False)):
            ctx = context()
            ctx.stage_spot.return_value, ctx.open_spot.return_value = [100.0, 300.0, 0.0], [100.0, 0.0, 0.0]  # stage north
            ctx.actor_place.return_value = dict(position=[100.0, 0.0, 0.0])
            ctx.place_before.return_value = dict(bearing=stood)
            with (self.subTest(stood=stood), patch.object(play, "player_copy", return_value=12), patch.object(play, "wound_player"),
                  patch.object(play, "copy_near_death"), patch.object(play, "actor_dead")):
                if swings:
                    play.CombatActions.kill_player(ctx, "")
                else:
                    with self.assertRaisesRegex(Inconclusive, "off the stage's side"):
                        play.CombatActions.kill_player(ctx, "")
            ctx.place_before.assert_called_once_with("", 12, play.MELEE_GAP, bearing=0.0)
            self.assertEqual(ctx.attack.called, swings)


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



class KillMoves(unittest.TestCase):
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

    def short_pair(self, host=0.38, guest=0.48):
        """A pair whose blow falls inside the slide, with both bodies seen every 20 ms past the blow."""
        entries, blows = [], {"": dict(time=1 + host), "client": dict(time=2 + guest)}
        for g, t in (("", 1), ("client", 2)):
            entries.append(dict(game=g, kind="state", who="attacker", state={"kill_move": True}, time=t))
            for i in range(30):
                for actor, x in (("attacker", 0), ("victim", 90)):
                    entries.append(dict(game=g, kind="pos", who=actor, time=t + i * 0.02, pos=[x, 0, 0], yaw=0))
        return entries, blows

    def apart(self, entries, blows, attacker=""):
        return combat.separation(entries, blows, attacker, "client" if not attacker else "", 2, 0.4)

    def pose(self, entries, game, at):
        return next(e for e in entries if e["kind"] == "pos" and e["game"] == game and e["who"] == "victim"
                    and abs(e["time"] - (1 if not game else 2) - at) < 0.001)

    def test_a_wait_after_the_blow_counts_in_the_games_own_time(self):
        """20261221-132504, a body slam in a kill cam at 0.2: 0.66 s on the wall, 0.16 s of the fall."""
        def entries(speed):
            return [dict(game="", kind="game", time=0, state={"time": 1.0}), dict(game="client", kind="game", time=1, state={"time": 9}),
                    dict(game="", kind="game", time=2, state={"time": speed})]
        self.assertAlmostEqual(combat.game_seconds(entries(0.2), "", 3, 3.66), 0.132)
        self.assertAlmostEqual(combat.game_seconds(entries(0.2), "", 1.5, 2.5), 0.6)
        self.assertAlmostEqual(combat.game_seconds([], "", 3, 3.66), 0.66)
        half = dict(paired=False, synced=False, entered=True)
        def row(**facts):
            return dict(attacker=dict(half), victim=dict(half, died=3.66), blow=3, deferred_kill=False, kill_queued=False, **facts)
        for stood, wrong in ((0.132, []), (0.66, ["[host] stood 0.66s after the blow"])):
            _, problems = combat.pair_deaths({"": row(stood=stood), "client": row(stood=0.1)}, "client", 2)
            self.assertEqual(problems, wrong)

    def test_the_attacker_presses_one_open_way_and_a_locked_one_fails(self):
        for clear, button, travelled, said in ((180, "back", 40, 0), (270, "strafe_left", 40, 0), (180, "back", 20, 1)):
            ctx, report = context(3), dict(problems=[])
            places = iter([0, 0, 10, travelled])
            ctx.player_snapshot.side_effect = lambda who: dict(
                placement=dict(position=[next(places), 0, 0], rotation=[0, 0, 0]))
            ctx.clear_way.side_effect = lambda who, ways, reach: next(w for w in ways if w % 360 == clear)
            play.walk_after_pair(ctx, report, "client")
            ctx.press.assert_called_once_with("client", button)
            ctx.release.assert_called_once_with("client", button)
            self.assertEqual(len(report["problems"]), said)

    def test_an_attacker_walled_in_after_its_kill_move_proves_nothing(self):
        ctx = context()
        ctx.player_snapshot.return_value = dict(placement=dict(position=[0, 0, 0], rotation=[0, 0, 0]))
        ctx.clear_way.side_effect = Failure("none clear")
        with self.assertRaisesRegex(Inconclusive, "none clear"):
            play.walk_after_pair(ctx, dict(problems=[]), "client")
        ctx.press.assert_not_called()

    def test_a_blow_inside_the_slide_compares_every_frame_to_the_blow(self):
        for lengths in ((0.38, 0.48), (0.48, 0.38), (0.35, 0.36)):
            for attacker in ("", "client"):
                entries, blows = self.short_pair(*lengths)
                self.assertFalse(combat.alignment(self.apart(entries, blows, attacker)))
                self.pose(entries, "client", 0.2)["pos"] = [130, 0, 0]
                self.assertEqual(len(combat.alignment(self.apart(entries, blows, attacker))), 1)

    def test_a_short_pair_compares_the_position_at_each_blow(self):
        for attacker in ("", "client"):
            entries, blows = self.short_pair()
            self.pose(entries, "client", 0.48)["pos"] = [90, 0, 40]  # past the host's clip: only its own blow sees it
            self.assertEqual(len(combat.alignment(self.apart(entries, blows, attacker))), 1)
            entries, blows = self.short_pair()
            self.pose(entries, "client", 0.5)["pos"] = [300, 0, 0]  # after the death
            self.assertFalse(combat.alignment(self.apart(entries, blows, attacker)))

    def test_a_short_pair_without_both_bodies_at_a_blow_is_missing_evidence(self):
        def without(test):
            entries, blows = self.short_pair()
            return [e for e in entries if e["kind"] != "pos" or not test(e)], blows

        late = lambda game, who, t: lambda e: e["game"] == game and e["who"] == who and e["time"] > t
        for test in (late("client", "victim", 2.3), late("client", "attacker", 2.3), late("", "victim", 1.2),
                     lambda e: e["game"] == "client", lambda e: e["game"] == "" and e["who"] == "attacker"):
            with self.assertRaises(Missing):
                self.apart(*without(test))
        entries, blows = self.short_pair()
        with self.assertRaises(Missing):
            self.apart(entries, dict(blows, client=None))

    def test_each_body_needs_its_own_pose_at_the_blow(self):
        for stale in ("victim", "attacker"):
            for game in ("", "client"):
                entries, blows = [], {"": dict(time=1.39), "client": dict(time=2.39)}
                for g, t in (("", 1), ("client", 2)):
                    entries.append(dict(game=g, kind="state", who="attacker", state={"kill_move": True}, time=t))
                    for who, x in (("attacker", 0), ("victim", 90)):
                        for at in (0.10, 0.31 if (g, who) == (game, stale) else 0.35):
                            entries.append(dict(game=g, kind="pos", who=who, time=t + at, pos=[x, 0, 0], yaw=0))
                for attacker in ("", "client"):
                    with self.assertRaisesRegex(Missing, f"{stale} pose at its blow"):
                        self.apart(entries, blows, attacker)

    def test_a_blow_after_the_slide_keeps_the_slide_out(self):
        entries, blows = self.short_pair(0.5, 0.5)
        self.pose(entries, "client", 0.2)["pos"] = [130, 0, 0]
        self.assertFalse(combat.alignment(self.apart(entries, blows)))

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
        self.assertFalse(death.counting(dict(host=self.standing, guest=self.fallen)))
        for seconds in (0, 11):
            self.assertTrue(death.counting(dict(host=self.standing, guest=dict(self.fallen, seconds=seconds))))
        self.assertTrue(death.counting(dict(host=self.fallen, guest=self.fallen)))

    def test_wipe_cannot_end_during_the_hold(self):
        ctx = context(2)
        wiped = dict(self.fallen, stage="wiped")
        ctx.game.return_value.rpc.side_effect = [wiped, self.standing, wiped, wiped]
        with self.assertRaisesRegex(Failure, "wipe ended"):
            native_death.hold_wipe(ctx, 7)
        self.assertEqual(ctx.game.return_value.rpc.call_count, 2)

    def test_the_wipes_load_must_bring_both_clocks_back(self):
        party = Mock()
        native_death_scenario.host_loads_after_a_wipe(party, "saved")
        steps = [c[0] for c in party.method_calls]
        self.assertEqual(steps[-2:], ["expect_both_alive", "expect_normal_speed"])
        # Measured 2026-12-17 (native-death 174119, a PASS): the host ended at 0.8.
        slow = 0.800000011920929
        for host, guest, error in ((1.0, 1.0, None), (slow, 1.0, Failure), (slow, slow, Failure), (1.0, None, Inconclusive)):
            ctx = context()
            ctx.clock_speed.side_effect = {"": host, "client": guest}.get
            read = native_death.InnParty.__new__(native_death.InnParty)
            read.ctx = ctx
            with self.subTest(host=host, guest=guest):
                if error is None:
                    read.expect_normal_speed()
                    continue
                with self.assertRaises(error) as failure:
                    read.expect_normal_speed()
                self.assertIs(type(failure.exception), error)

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
        self.assertFalse(death.standing(dict(host=self.standing, guest=self.standing)))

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


class Fallen(unittest.TestCase):
    def setUp(self):
        self.clock = 100.0
        self.ctx = context(4)
        self.row = dict(down=True, dead=True, copy_dead=True, online=True, world=7)
        self.reads = []
        self.player = fallen.FallenPlayer(self.ctx, "guest")
        for patcher in (patch.object(fallen, "monotonic", side_effect=self.next_reading),
                        patch.object(self.player, "_copy_dead", side_effect=lambda: self.row["copy_dead"]),
                        patch.object(fallen, "status", side_effect=self.status)):
            patcher.start()
            self.addCleanup(patcher.stop)

    def next_reading(self):
        if self.reads:
            at, change = self.reads.pop(0)
            self.clock = 100.0 + at
            self.row = dict(self.row, **change)
        return self.clock

    def status(self, ctx, who):
        row = self.row
        return dict(player_id=1, line=dict(online=row["online"]), session=dict(world=row["world"]),
                    game=dict(death=dict(down=row["down"])), world={"20": dict(state=dict(dead=row["dead"]))})

    def test_a_plain_swing_has_five_seconds_to_drop_the_guest(self):
        self.row.update(down=False, dead=False)
        with patch.object(friendly_fire_guest_lands_once, "duel"), \
             patch.object(fallen.FallenPlayer, "_copy_dead", return_value=False), \
             self.assertRaisesRegex(Failure, "lies dead on both games"):
            friendly_fire_guest_lands_once.plain_swing_kills(self.ctx, attacker="host", victim="guest")
        self.assertEqual(self.ctx.wait_for.call_args.args[2], 5)
        self.ctx.say.assert_called_with("host", "/killmove default")

    def test_one_kill_one_world_and_a_return_after_the_countdown(self):
        self.player.is_killed()
        self.ctx.console_on.assert_called_once_with("guest", "player.kill")
        self.reads = [(3, {}), (6, {})]
        self.player.expect_no_reload()
        self.reads = [(9.8, {}), (10.1, dict(down=False, dead=False, copy_dead=False))]
        self.player.expect_back()

    def test_a_reload_or_early_return_fails_even_if_the_next_reading_is_right(self):
        back = dict(down=False, dead=False, copy_dead=False)
        for bad, error in ((dict(world=8), "world changed from 7 to 8"), (dict(online=False), "offline"),
                           (back, "down ended 4.0s")):
            with self.subTest(bad=bad):
                self.reads.clear()
                self.clock, self.row = 100.0, dict(down=True, dead=True, copy_dead=True, online=True, world=7)
                self.player.expect_dead()
                self.reads = [(4, bad), (10.5, dict(back, online=True, world=7))]
                with self.assertRaisesRegex(Failure, error) as raised:
                    self.player.expect_back()
                self.assertIs(type(raised.exception), Failure)

    def test_unreadable_death_or_world_proves_nothing(self):
        self.row["copy_dead"] = None
        with self.assertRaises(Inconclusive):
            self.player.expect_dead()
        self.row.update(copy_dead=True, world=None)
        with self.assertRaisesRegex(Inconclusive, "no shared world"):
            self.player.expect_dead()

    def test_the_camera_must_follow_the_player_it_says_it_watches(self):
        camera = dict(following=33, state=9, sight=dict(hit=False))
        row = dict(player=1, copy=33, spectating=1, camera=camera)
        self.assertFalse(death.watching(row, 30, 9))
        self.assertEqual(len(death.watching(dict(row, spectating=2, camera=dict(camera, following=34, state=0)), 30, 9)), 3)
        for gap in (dict(player=None), dict(copy=None), dict(camera=None), dict(spectating=None)):
            with self.subTest(gap=gap), self.assertRaises(Missing):
                death.watching(dict(row, **gap), 30, 9)

    def test_back_beside_the_other_player_and_out_of_the_death_camera(self):
        row = dict(player=[0, 0, 0], other=[0, 250, 0], spectating=0)
        self.assertFalse(death.beside(row))
        self.assertEqual(len(death.beside(dict(row, other=[0, 251, 0], spectating=1))), 2)
        with self.assertRaises(Missing):
            death.beside(dict(row, player=None))

    def test_the_hosts_record_must_agree_before_the_guest_dies(self):
        self.assertFalse(death.sword_recorded(dict(carried={"guest": 1, "host's record": 1})))
        for carried in ({"guest": 1, "host's record": 0}, {"guest": 2, "host's record": 1}, {"host": 0}):
            self.assertTrue(death.sword_recorded(dict(carried=carried)))
        with self.assertRaises(Missing):
            death.sword_recorded(dict(carried={"guest": 1, "host's record": None}))

    def test_the_guests_swords_are_read_on_its_own_game_and_in_the_hosts_record(self):
        self.ctx.item_count.return_value = 1
        self.ctx.player_command.return_value = dict(count=0)
        self.ctx.loose_swords.return_value = {}
        self.player.belongings = dict(swords=dict(loose=dict(host=[], guest=[]), carried={"guest": 1, "host's record": 1}))
        with self.assertRaisesRegex(Failure, "swords carried"):
            self.player.expect_sword_kept()
        self.ctx.item_count.assert_called_once_with("guest", 0x14, play.IRON_SWORD)
        self.ctx.player_command.return_value = dict(count=1)
        self.player.expect_sword_kept()


class DraggedPlayer(unittest.TestCase):
    def drag(self, *, lies=(None, None), owner=20, down=True):
        """The guest drags the host's body 30 units by its copy, and the host's own body goes `owner`."""
        ctx, steps, moved = context(), [], []
        ctx.death_state.side_effect = lambda who: dict(down=down or not moved)
        ctx.floor_beneath.return_value = 0
        ctx.open_bearing.side_effect = lambda dragger, at, bearings: (bearings[0], 100)
        ctx.player_command.return_value = dict(state=0)
        ctx.player_snapshot.return_value = dict(placement=dict(position=[0, 70, 0]))
        ctx.grab.side_effect = lambda **options: steps.append("grab")
        ctx.hold_key.side_effect = lambda *args: steps.append("let go")
        results = iter(lies)

        def compare(**bodies):
            steps.append(bodies)
            if error := next(results):
                raise error

        def carry(**options):
            moved.append(True)

        def parts(ctx, game, form):
            travel = (30 if game == "client" else owner) if moved else 0
            return [dict(position=[float(10 * i + travel), 0.0, 0.0]) for i in range(4)]

        ctx.ragdoll_lies_as_owner.side_effect = compare
        ctx.carry.side_effect = carry
        world = {"20": dict(placement=dict(position=[0, 100, 0]))}
        with patch.multiple(play, player_copy=Mock(return_value=31), body_parts=parts, RagdollTrace=MagicMock(), log=Mock(),
                            observe_window=Mock(return_value=(dict(picked=1), None)),
                            status=Mock(return_value=dict(world=world, player=dict(grabbed=31)))):
            try:
                play.CombatActions.drags_dead_player(ctx, "client")
            finally:
                self.steps = steps

    def test_bodies_are_compared_before_the_grab_and_after_letting_go(self):
        bodies = dict(owner="", actor=0x14, other="client", copy=31)
        self.drag()
        self.assertEqual(self.steps, [bodies, "grab", "let go", bodies])
        with self.assertRaisesRegex(Failure, "bone 3 apart"):
            self.drag(lies=(Failure("bone 3 apart"), None))
        self.assertEqual(self.steps, [bodies])
        with self.assertRaisesRegex(Failure, "bone 3 apart"):
            self.drag(lies=(None, Failure("bone 3 apart")))

    def test_the_victims_own_body_goes_at_least_half_as_far_and_stays_down(self):
        self.drag(owner=15)
        with self.assertRaisesRegex(Failure, "moved owner 14.0 but copy 30.0"):
            self.drag(owner=14)
        with self.assertRaisesRegex(Failure, "victim still down"):
            self.drag(down=False)

    def test_spots_lie_beside_the_trunk_on_its_own_floor(self):
        lying = [[0.0, float(10 * i), 5.0] for i in range(4)]
        self.assertAlmostEqual(play.trunk_bearing(lying) % 180, 0)
        ctx = context()
        ctx.open_bearing.return_value = (90, 200)
        ctx.floor_beneath.side_effect = [0, 2, 40, 0, None]  # the far side is up on a stage
        tries = play.drag_attempts(ctx, "", lying[0], 0)
        self.assertEqual([(bearing, low) for bearing, low, _ in tries], [(90, False), (90, True), (0, True)])
        ctx.floor_beneath.side_effect = [None]
        with self.assertRaisesRegex(Inconclusive, "no spot"):
            play.drag_attempts(ctx, "", lying[0], 0)

    def aim(self, *bones):
        ctx = context()
        ctx.player_command.return_value = dict(state=0)
        parts = [dict(position=[0.0, float(10 * i), 0.0]) for i in range(16)]
        with patch.multiple(play, body_parts=Mock(return_value=parts), log=Mock(), picked_bone=Mock(side_effect=bones)):
            return ctx, play.aim_at_trunk(ctx, "", 31, [0, 0, 0], 0, [(90, False, [70, 0, 2]), (90, True, [70, 0, 2])])

    def test_the_first_spine_bone_ends_the_aim_and_the_pelvis_is_the_last_resort(self):
        ctx, found = self.aim(14, play.TRUNK_BONES[0])
        self.assertEqual(found, (play.TRUNK_BONES[0], [14, play.TRUNK_BONES[0]]))
        ctx.sneak.assert_called_once_with("", False)
        missed = [14] * (2 * 5 * len(play.TRUNK_BONES[:-1]))
        ctx, found = self.aim(*missed, 0)
        self.assertEqual(found, (0, missed))
        self.assertEqual([c.args for c in ctx.sneak.call_args_list], [("", False), ("", True)])

    def test_a_body_is_let_go_and_a_button_released_after_a_failure(self):
        for hold, args, released in ((play.grabbing, ("client", 31), call.hold_key("client", "e", 0.1)),
                                     (play.pressing, ("client", "right"), call.release("client", "right"))):
            with self.subTest(hold=hold):
                ctx = context()
                with self.assertRaisesRegex(Failure, "blocked"), hold(ctx, *args):
                    raise Failure("blocked")
                self.assertEqual(ctx.mock_calls[-1], released)
                ctx = context()
                ctx.hold_key.side_effect = ctx.release.side_effect = RuntimeError("input lost")
                with self.assertRaisesRegex(Failure, "blocked"), hold(ctx, *args):
                    raise Failure("blocked")
                self.assertEqual(len(ctx.cleanup_errors), 1)

    def test_a_refused_grab_has_nothing_to_let_go(self):
        ctx = context()
        ctx.grab.side_effect = Failure("too far")
        with self.assertRaisesRegex(Failure, "too far"), play.grabbing(ctx, "", 31):
            self.fail("nothing is held")
        ctx.hold_key.assert_not_called()

    def test_drag_once_measures_the_pelvis_until_the_grip_breaks(self):
        frames = [dict(bodies=[dict(position=[x, 0, 0])]) for x in (0, 12)]
        for error, held in ((None, 1.0), (Failure("carries 1F (0.40 s): holding broke"), 0.4)):
            ctx, trace = context(), MagicMock()
            trace.return_value.__enter__.return_value.frames.return_value = frames
            trace.return_value.__exit__.return_value = False
            ctx.other_player.return_value = 31
            ctx.carry.side_effect = error
            seen = dict(actors={}, world={"31": dict(state=dict(dead=True))})
            with self.subTest(held=held), patch.multiple(play, RagdollTrace=trace, status=Mock(return_value=seen), body_asleep=Mock(),
                                                         pelvis=Mock(return_value=[0, 0, 0])):
                self.assertEqual(play.CombatActions.drag_once(ctx), dict(held=held, pelvis_moved=12))
                ctx.hold_key.assert_called_once_with("", "e", 0.1)


class PlayerKills(unittest.TestCase):
    def watch(self, paired, views):
        ctx = context(len(paired))
        spectator = Mock()
        spectator.view.side_effect = views
        spectator.view_problems.side_effect = lambda view, scene: [] if view == "clear" and scene == (33,) else [view]
        with patch.object(play, "graph_flag", side_effect=paired):
            fights.Opponent(ctx, 11, 33, "wolf").expect_clear_view_of_kill_move(spectator)

    def test_every_view_during_the_kill_move_counts(self):
        self.watch([True, True, False], ["clear"] * 3)
        with self.assertRaisesRegex(Failure, "behind a wall"):
            self.watch([True, True, False], ["clear", "behind a wall", "clear"])
        with self.assertRaisesRegex(Failure, "no view during the pair"):
            self.watch([False, False], ["clear"] * 2)
        with self.assertRaisesRegex(Failure, "still playing"):
            self.watch([True, True], ["clear"] * 2)

    def test_the_wolf_must_be_ready_before_the_guest_dies(self):
        ctx = context()
        ctx.spawn_host_npc.return_value = 11, 2, 33
        ctx.host_npc_health.return_value = 40
        ctx.actors_on.return_value = {"33": dict(rotation=[0, 0, 1])}
        not_ready = dict.fromkeys(("last_hostile", "facing"), False)
        with (patch.object(play, "kill_opportunity", return_value=not_ready),
              patch.object(combat, "ready_to_kill", return_value=["not a kill move"]),
              self.assertRaisesRegex(Inconclusive, "not a kill move")):
            spectator_watches_kill_move.run(ctx)
        self.assertNotIn(call("guest", "player.kill"), ctx.console_on.call_args_list)
        ctx.attack.assert_not_called()

    def test_a_placed_attacker_swings_only_from_footing_that_holds(self):
        def rows(*heights, footing=0, jumping=False):
            return [dict(time=n * 0.25, footing=footing, jumping=jumping, at=[-759, 2108, z]) for n, z in enumerate(heights)]

        # 20261217-132542: on the ground on top of something, then 88 units down to the floor.
        self.assertTrue(combat.footing_problems(rows(7135, 7135), 0))
        fall = rows(7135, 7135) + [dict(time=0.5, footing=2, jumping=False, at=[-758, 2109, 7109])]
        self.assertEqual(combat.footing_problems(fall, 0), ["not standing"])
        self.assertEqual(combat.footing_problems(rows(7135, 7135, 7047, 7047, 7047), 0), ["still moving"])
        self.assertFalse(combat.footing_problems(fall + [dict(row, time=row["time"] + 0.75) for row in rows(*[7047] * 5)], 0))
        self.assertEqual(combat.footing_problems(rows(*[7047] * 5, jumping=True), 0), ["not standing"])
        with self.assertRaises(Missing):
            combat.footing_problems(rows(7047, footing=None), 0)

    def test_killer_is_the_attackers_copy(self):
        self.assertFalse(combat.killed_by_copy(dict(killer=33, copy=33)))
        self.assertTrue(combat.killed_by_copy(dict(killer=0x14, copy=33)))
        for gap in (dict(killer=None, copy=33), dict(killer=33, copy=None)):
            with self.assertRaises(Missing):
                combat.killed_by_copy(gap)

    def test_both_chats_must_name_the_killer(self):
        ctx = context()
        duel = duels.Duel.__new__(duels.Duel)
        duel.ctx, duel.attacker, duel.victim, duel.copy = ctx, "host", "guest", 42
        ctx.player_record.side_effect = lambda who: dict(name=dict(host="Ana", guest="Ben")[who])
        chats = dict(host=["Ben was killed by Ana."], guest=["Ben was killed by Ana."])
        ctx.system_chat.side_effect = chats.get
        ctx.other_player.return_value = 33
        seen = dict(actors={}, world={"20": dict(ai=dict(killer=33))})
        with patch.object(duels, "status", return_value=seen):
            duel.expect_killer_named()
            chats["guest"] = ["Ben died."]
            with self.assertRaisesRegex(Failure, "guest.*names the killer"):
                duel.expect_killer_named()
            chats["guest"] = None
            with self.assertRaises(Inconclusive):
                duel.expect_killer_named()

    def test_each_weapon_starts_sheathed_and_at_full_health(self):
        ctx = context()
        ctx.engine_events.return_value = ([], 1)
        ctx.game.return_value.rpc.return_value = {"ok": True}
        with (patch.object(play, "player_copy", return_value=42), patch.object(play, "count_item", return_value=0),
              patch.object(play, "player_health", return_value=100), patch.object(play, "asked_damage", return_value=3),
              patch.object(play, "observe_hit") as observed,
              duels.duel(ctx, attacker="guest", victim="host") as fight):
            for hit in (fight.hits_with_sword, fight.hits_with_arrow, fight.hits_with_firebolt):
                ctx.reset_mock()
                hit()
                fight.expect_one_hit()
                names = [c[0] for c in ctx.method_calls]
                self.assertEqual(names[:3], ["sheathe", "console_on", "console_on"])
        self.assertEqual([c.args[4:] or c.kwargs["weapon"] for c in observed.call_args_list], ["sword", "arrow", "firebolt"])
        self.assertTrue(all(c.args[1:4] == ("guest", "host", 42) for c in observed.call_args_list))
        ctx.cast_spell.assert_called_once_with("guest", 42, FIREBOLT)

    def test_a_blocked_back_turns_the_victim_away_from_where_the_attacker_stands(self):
        """20261217-120548: every bearing behind the guest was blocked, the host stood 80 degrees off and no back stab
        started. The victim turns its back to the spot the attacker got and both games show it before the swing."""
        ctx = context()
        facing = dict(guest=13.5)
        ctx.player_snapshot.side_effect = lambda who: dict(placement=dict(rotation=[0, 0, math.radians(facing[who])]))
        ctx.actors_on.side_effect = lambda who: {"42": dict(rotation=[0, 0, math.radians(facing["guest"])])}
        ctx.place_before.return_value = dict(ok=True, bearing=273.5)

        def console(who, line):
            if line.startswith("player.setangle z "):
                facing[who] = float(line.split()[-1])

        ctx.console_on.side_effect = console
        duel = duels.Duel.__new__(duels.Duel)
        duel.ctx, duel.attacker, duel.victim, duel.copy = ctx, "host", "guest", 42
        with patch.object(duels, "until", side_effect=lambda ctx, label, read, problems, seconds, **_:
                          self.assertEqual(problems(read()), [])):
            duel.steps_behind_with_sword()
        ctx.place_before.assert_called_once_with("host", 42, duels.BACKSTAB_GAP, 193.5)
        ctx.console_on.assert_called_once_with("guest", "player.setangle z 93.500")

    def test_a_hit_that_never_lands_keeps_each_games_hits_since_the_blow(self):
        """20261217-161153: the guest's arrow did no damage and left nothing to tell a miss from a lost hit."""
        ctx = context()
        ctx.engine_events.side_effect = lambda game, since, **_: (
            [dict(kind="hit", target=4278193590), dict(kind="activate")] if game == "guest" else [], since + 2)
        with (patch.object(play, "until", side_effect=Failure("Timed out after 3s: [host] the victim takes the arrow")),
              patch.object(play, "sample") as sampled, self.assertRaisesRegex(Failure, "takes the arrow")):
            play.observe_hit(ctx, "guest", "", 42, "arrow", 100, 0, cursors={"guest": 7, "": 3})
        self.assertEqual(ctx.engine_events.call_args_list, [call("guest", 7, strict=True), call("", 3, strict=True)])
        self.assertEqual(sampled.call_args_list, [call(ctx, "[guest] hits since the arrow", [dict(kind="hit", target=4278193590)]),
                                                  call(ctx, "[host] hits since the arrow", [])])

    def test_a_heading_must_agree_on_both_games_the_short_way_round(self):
        self.assertEqual(combat.faces(dict(own=359.0, copy=1.5), 0.5, 5), [])
        self.assertEqual(combat.faces(dict(own=93.5, copy=13.5), 93.5, 5), ["copy heading 13.5, expected 93.5"])
        with self.assertRaises(Missing):
            combat.faces(dict(own=None, copy=1.0), 0, 5)

    def test_kill_move_odds_return_to_default_after_a_failed_fight(self):
        ctx = context()
        with self.assertRaisesRegex(Failure, "fight"), duels.plain_swings(ctx):
            raise Failure("fight")
        self.assertEqual(ctx.say.call_args_list, [call("host", "/killmove 0"), call("host", "/killmove default")])

    def test_fall_needs_frames_of_both_bodies(self):
        good = dict(frames=dict(guest=3, host=3), beyond=None)
        self.assertFalse(combat.same_fall(good))
        self.assertEqual(combat.same_fall(dict(good, beyond="flies 80 further")), ["flies 80 further"])
        with self.assertRaises(Missing):
            combat.same_fall(dict(good, frames=dict(guest=3, host=2)))
        # A difference already seen is a failure however few frames there are.
        self.assertTrue(combat.same_fall(dict(frames=dict(guest=3, host=2), beyond="flies 80 further")))


class InnWall(unittest.TestCase):
    def test_outer_wall_needs_distance_and_nothing_beyond_it(self):
        miss, wall = dict(hit=False), dict(hit=True, point=[60, 0, 60])
        for near, beyond, found in ((wall, miss, True), (miss, miss, False),
                                    (dict(hit=True, point=[39, 0, 60]), miss, False),
                                    (wall, dict(hit=True, point=[100, 0, 10]), False),
                                    (wall, dict(hit=True, point=[100, 0, -400]), True)):
            with self.subTest(near=near, beyond=beyond), patch.object(play, "layer_ray", side_effect=[near, beyond]):
                self.assertEqual(bool(inn_wall.outer_wall(context(), 0, 0, 0)), found)

    def test_a_guest_back_on_the_host_s_own_spot_needs_no_chest_ray(self):
        ctx = context()
        ctx.my_position.return_value = [-684.96, -480.91, 0.35]  # both players, to the unit (2026-12-17)
        with patch.object(play, "layer_ray") as ray:
            inn_wall.expect_guest_on_hosts_side(ctx)
        ray.assert_not_called()

    def test_the_floor_is_not_a_loose_kettle_over_the_feet_but_is_one_under_them(self):
        kettle, floor = dict(hit=True, point=[0, 0, 33], normal=[0, 0, 1], layer=4, simulated=True), \
            dict(hit=True, point=[0, 0, 0], normal=[0, 0, 1], layer=1, simulated=False)
        for hits, feet, found in (([kettle, floor], 0, 0), ([dict(kettle, point=[0, 0, 20]), floor], 21, 20)):
            ctx = context()
            ctx.game.return_value.rpc.side_effect = [{"ok": True, "ray": hit} for hit in hits]
            with self.subTest(feet=feet):
                self.assertEqual(TrapActions.floor_under(ctx, "guest", [0, 0, feet])[2], found)

    def test_sinking_for_one_moment_fails_after_three_seconds(self):
        for gaps, error in (([0, -300, 0], "deepest|below"), ([0, 0, 0], None)):
            ctx = context(3)
            heights = iter(gaps)
            ctx.my_position.side_effect = lambda who: [0, 0, next(heights)]
            ctx.floor_under.return_value = [0, 0, 0]
            ctx.local_player.return_value = dict(character_state=play.ON_GROUND)
            with self.subTest(gaps=gaps), patch.object(inn_wall, "monotonic", side_effect=[0, 1, 2, 3.1]):
                if error is None:
                    inn_wall.expect_guest_stays_on_floor(ctx)
                    continue
                with self.assertRaises(Failure) as raised:
                    inn_wall.expect_guest_stays_on_floor(ctx)
                self.assertIs(type(raised.exception), Failure)


class Respawn(unittest.TestCase):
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

    def test_only_the_countdown_text_promises_a_return(self):
        self.assertFalse(death.countdown("You have fallen. Returning in 10 s."))
        self.assertTrue(death.countdown("Returning to the party."))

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


    def test_the_kill_moves_own_bodies_do_not_hide_it_but_a_wall_or_a_third_body_does(self):
        row = dict(following=99, state=9, sight=dict(hit=True, layer=8, ref=33))
        self.assertTrue(death.camera(row, 30, 9))
        self.assertFalse(death.camera(row, 30, 9, (33,)))
        self.assertFalse(death.camera(dict(row, sight=dict(hit=True, layer=8, ref=99)), 30, 9, (33,)))
        for other in (dict(layer=8, ref=44), dict(layer=1, ref=0), dict(layer=1)):
            with self.subTest(other=other):
                self.assertEqual(len(death.camera(dict(row, sight=dict(other, hit=True)), 30, 9, (33,))), 1)


class CombatPolls(unittest.TestCase):
    def test_the_npc_must_keep_its_new_target_for_300_frames(self):
        def host(target, frame):
            return dict(frames=dict(frames=frame), world={"11": dict(ai=dict(combat_target=target))})

        for rows, error in (([host(71, 200), host(71, 380)], None), ([host(20, 200), host(71, 380)], Failure),
                            ([host(None, 380), host(None, 380)], Inconclusive)):
            ctx = context(2)
            ctx.game.return_value.read_status.side_effect = [dict(frames=dict(frames=80)), *rows]
            with self.subTest(error=error):
                if error is None:
                    party_aggro.holds_target(ctx, 11, 71)
                    continue
                with self.assertRaises(Failure) as raised:
                    party_aggro.holds_target(ctx, 11, 71)
                self.assertIs(type(raised.exception), error)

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
            duels.moving_swing(ctx, trace, Mock(attacker="host", victim="guest", copy=42))
        self.assertEqual(ctx.press.call_args_list, [call("host", "forward"), call("guest", "strafe_left"), call("host", "right")])
        self.assertEqual(ctx.release.call_args_list, [call("host", "right"), call("host", "forward"), call("guest", "strafe_left")])
        self.assertEqual(len(ctx.cleanup_errors), 1)

    def test_missing_guest_cannot_erase_a_revived_host(self):
        ctx = context(2)
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, native_dead=False, stage="hidden"), None]
        with self.assertRaisesRegex(Failure, "host native_dead") as outcome:
            native_death.hold_wipe(ctx, 2)
        self.assertEqual(type(outcome.exception), Failure)

    def test_blocked_aim_releases_every_button_without_turning_a_crash_into_a_miss(self):
        for error, expected in ((Failure("aim refused"), Inconclusive), (GameCrash("exit"), GameCrash)):
            ctx = context()
            ctx.face.side_effect = [None, error]
            with self.assertRaises(expected):
                play.cross_swings(ctx, Mock(), {"": 1, "client": 2}, first=None)
            held = [("", "forward"), ("client", "strafe_left"), ("", "right")]
            self.assertEqual(ctx.player_command.call_args_list, [
                call(game, dict(cmd="input", button=key, down=down)) for down in (True, False) for game, key in held])
