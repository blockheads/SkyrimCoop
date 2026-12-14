"""Spell, transformation and shout evidence from the native RPC shapes."""
import unittest
from unittest.mock import call, patch

from .actions import magic as play
from .actions.combat import CombatActions
from .checks import Missing, magic
from .common import CHARITY_SHADER, FLAMES, GIFT_OF_CHARITY, STORM_CALL_BOLT, VILKAS
from .errors import Inconclusive, TestFailure as Failure
from .scenarios import magic as story, vampire_lord as lord
from .test_combat_evidence import context
from .test_vampire_lord import ORIGINAL, sample


class Visuals(unittest.TestCase):
    def test_burning_tracks_every_original_effect_through_release(self):
        ctx = context(2)
        ctx.spawn_host_npc.return_value = 11, 2, 33
        ctx.host_world.return_value = dict(visuals=[7, 8])
        ctx.actor_snapshot.side_effect = [dict(visuals=v) for v in ([7], [7, 8, 9], [8], [], [7], [9])]
        story.scenario_burning_shows_on_copy(ctx)
        ctx.cast_spell.assert_called_once_with("client", 33, FLAMES)
        ctx.stop_casting.assert_called_once_with("client")
        self.assertEqual(ctx.actor_snapshot.call_count, 6)
        self.assertEqual(len(magic.visuals([7, 8, 9], [7, 8], ended=True)), 2)

    def test_missing_visuals_cannot_prove_the_fire_went_out(self):
        ctx = context()
        ctx.spawn_host_npc.return_value = 11, 2, 33
        ctx.host_world.return_value = dict(visuals=[7])
        ctx.actor_snapshot.side_effect = [dict(visuals=[7]), {}]
        with self.assertRaises(Inconclusive):
            story.scenario_burning_shows_on_copy(ctx)
        ctx.stop_casting.assert_called_once()
        ctx.hold.assert_not_called()

    def test_flash_must_end_while_blessing_remains_and_is_checked_once(self):
        for effects, error in (([dict(spell=GIFT_OF_CHARITY)], None), ([], Failure), (None, Inconclusive)):
            with self.subTest(effects=effects):
                ctx = context()
                ctx.host_npc_state.return_value = dict(session_id=1)
                ctx.actor_snapshot.side_effect = [dict(mod=dict(visuals_shown=v)) for v in ([CHARITY_SHADER], [CHARITY_SHADER], [], [])]
                ctx.host_world.return_value = dict(effects=effects)
                if error:
                    with self.assertRaises(error) as verdict:
                        story.scenario_copy_flashes_one_shot_effects(ctx)
                    self.assertIs(type(verdict.exception), error)
                else:
                    story.scenario_copy_flashes_one_shot_effects(ctx)
                ctx.host_world.assert_called_once_with(VILKAS)
                ctx.release_host_npc.assert_called_once_with(VILKAS)

    def test_no_player_cell_is_not_an_empty_cell(self):
        ctx = context()
        ctx.game.return_value.rpc.side_effect = [dict(ok=False, error="no player cell"), dict(ok=True, objects=[])]
        with self.assertRaises(Inconclusive):
            CombatActions.cell_objects(ctx, "client")
        self.assertEqual(CombatActions.cell_objects(ctx, "client"), {})

    def test_door_logs_are_scoped_to_the_one_press(self):
        ctx = context()
        log = ctx.plugin_log.return_value
        log.stat.return_value.st_size = 4
        log.read_bytes.side_effect = [b"old Load door 23 not replayed", b"old Party travel: following"]
        ctx.cell_objects.side_effect = [{35: dict(id=35, load_door=True)}, {}]
        story.scenario_load_door_not_replayed(ctx)
        ctx.activate_on.assert_called_once_with("client", 35)
        ctx.players_together.assert_called_once()
        self.assertEqual(log.read_bytes.call_count, 2)


    def test_old_suppression_line_is_not_evidence_for_this_door_press(self):
        ctx = context(2)
        log = ctx.plugin_log.return_value
        old = b"Load door 23 not replayed\n"
        log.stat.return_value.st_size = len(old)
        log.read_bytes.side_effect = [old, old + b"another activation"]
        ctx.cell_objects.return_value = {35: dict(id=35, load_door=True)}
        with self.assertRaisesRegex(Failure, "another activation") as outcome:
            story.scenario_load_door_not_replayed(ctx)
        self.assertIs(type(outcome.exception), Failure)
        ctx.activate_on.assert_called_once_with("client", 35)
        self.assertEqual(log.read_bytes.call_count, 2)
        self.assertEqual(ctx.both_go.call_args_list, [call(story.INN), call(story.HOME_CELL)])


class BeastForm(unittest.TestCase):
    def test_host_identity_and_quest_are_independent_findings(self):
        self.assertFalse(magic.host_unchanged(dict(race=2, running=False), 2))
        self.assertEqual(len(magic.host_unchanged(dict(race=1, running=True), 2)), 2)
        with self.assertRaises(Missing):
            magic.race(None, 10, changed=True)
        self.assertFalse(magic.faction(0, True))
        self.assertFalse(magic.faction(-1, False))
        self.assertTrue(magic.faction(0, False))

    def test_event_kind_spell_and_caster_are_checked_on_the_same_event(self):
        fields = dict(caster=20, spell=33)
        first = dict(seq=1, kind="spell_cast", caster=21, spell=33)
        second = dict(seq=2, kind="spell_cast", caster=20, spell=34)
        row = dict(since=1, next=4, events=[first, second], truncated=False)
        self.assertTrue(magic.event_problems(row, "spell_cast", fields))
        with self.assertRaises(Missing):
            magic.event_problems(dict(row, truncated=True), "spell_cast", fields)
        row["events"].append(dict(seq=3, kind="spell_cast", **fields))
        self.assertFalse(magic.event_problems(row, "spell_cast", fields))
        with self.assertRaises(Missing):
            magic.event_problems(dict(row, since=4), "spell_cast", fields)

    def test_quest_sequence_retains_the_prepress_cursor_including_zero(self):
        ctx = context()
        events = [dict(seq=0, kind="magic_effect_apply", effect=story.WEREWOLF_CHANGE_EFFECT, target=20),
                  dict(seq=1, kind="quest_start", quest=story.PLAYER_WEREWOLF_QUEST),
                  dict(seq=2, kind="magic_effect_apply", effect=story.WEREWOLF_TRANSFORM_VISUAL, target=20)]
        rpc = ctx.game.return_value.rpc
        rpc.side_effect = [dict(ok=True, events=events, next=3, truncated=False)] * 3 + [dict(ok=True, current_stage=1)]
        story.watch_change(ctx, 0)
        self.assertEqual(rpc.call_args_list[:3], [call(dict(cmd="engine_events", since=0))] * 3)

    def test_copy_replacement_is_resolved_in_one_snapshot(self):
        ctx = context(2)
        read = ctx.game.return_value.read_status
        read.side_effect = [dict(actors={}, world={}), dict(actors={"12": {}}, world={"12": dict(identity=dict(race=42))})]
        ctx.other_player.side_effect = [None, 12]
        story.wait_for_race(ctx, "", 42, 20, copy=True)
        self.assertEqual(read.call_count, 2)

    def test_incomplete_visual_stack_does_not_prove_revert_is_safe(self):
        row = dict(stage=10, truncated=False, frames=[])
        self.assertFalse(magic.transformation(row))
        self.assertEqual(len(magic.transformation(dict(row, stage=0, frames=["DLC1VampireTransformVisual.OnEffectStart"]))), 2)
        with self.assertRaises(Missing):
            magic.transformation(dict(row, truncated=True))


class VampireLord(unittest.TestCase):
    def test_lord_keeps_garment_active_machine_foot_and_camera_checks_separate(self):
        ground, hover = sample(lord.GROUND), sample(lord.HOVER)
        self.assertFalse(magic.vampire(hover, ORIGINAL, lord.native_pairs.HALL, lord.HOVER, ground))
        hover["copy"].update(worn=[], view=dict(on_screen=False), states=[lord.GROUND], foot=ground["copy"]["foot"] + 1)
        hover["host"]["levitation"] = 2
        findings = magic.vampire(hover, ORIGINAL, lord.native_pairs.HALL, lord.HOVER, ground)
        self.assertEqual(len(findings), 5, findings)

    def test_no_copy_no_foot_and_no_camera_read_are_gaps(self):
        for key in ("foot", "view"):
            rows = sample(lord.GROUND)
            del rows["copy"][key]
            with self.subTest(key=key), self.assertRaises(Missing):
                magic.vampire(rows, ORIGINAL, lord.native_pairs.HALL, lord.GROUND)
        rows = sample()
        del rows["copy"]
        with self.assertRaises(Missing):
            magic.vampire(rows, ORIGINAL, lord.native_pairs.HALL)

    def test_start_tracking_timeout_never_rereads_the_quest_or_races(self):
        ctx = context()
        ctx.game.return_value.rpc.side_effect = [dict(ok=True, current_stage=2)]
        ctx.guest.rpc.return_value = dict(ok=True, truncated=False, stacks=[])
        with self.assertRaisesRegex(Failure, "stage 2"):
            lord.start_tracking(ctx)
        ctx.game.return_value.rpc.assert_called_once()
        ctx.guest.rpc.assert_called_once()
        ctx.race_of.assert_not_called()


class Shouts(unittest.TestCase):
    def test_knock_recovery_and_opacity_need_complete_readings(self):
        self.assertFalse(magic.knocked(dict(knock=4), lying=True))
        self.assertTrue(magic.knocked(dict(knock=5), lying=True))
        self.assertEqual(len(magic.knocked(dict(knock=1, dead=True), lying=False, alive=True)), 2)
        with self.assertRaises(Missing):
            magic.knocked({}, lying=False)
        row = dict(dead=False, has_3d=True, alpha=0.99, hidden=True)
        self.assertFalse(magic.opaque(row, True))
        self.assertEqual(len(magic.opaque(dict(row, dead=True, has_3d=False, alpha=0.98), False)), 4)

    def test_staging_requires_three_frames_ground_no_jump_and_under_fifteen_units(self):
        row = dict(frame=103, footing=0, jumping=False, copy=[14, 0, 20])
        self.assertFalse(magic.staged(row, 100, [0, 0, 0], 0))
        row.update(frame=102, footing=1, jumping=True, copy=[15, 0, 0])
        self.assertEqual(len(magic.staged(row, 100, [0, 0, 0], 0)), 4)

    def test_storm_counters_are_read_once_per_game_per_round(self):
        def counters(own, copied):
            name = f"projectile {STORM_CALL_BOLT:X}"
            return dict(ok=True, counters={"session pump us": dict(count=1), name: dict(count=own),
                                           name + " relaunched": dict(count=copied)})

        for game in ("", "client"):
            ctx = context()
            ctx.local_player.return_value = dict(selected_power=0x7097D)
            rpc = ctx.game.return_value.rpc
            rpc.side_effect = [counters(1, 1), counters(2, 2), counters(5, 2), counters(5, 3), counters(5, 4), counters(5, 6)]
            with patch.object(play, "three_words") as shout:
                counts = play.MagicActions.storm_call(ctx, game)
            self.assertEqual(rpc.call_count, 6)
            shout.assert_called_once()
            self.assertEqual(counts, {"host own": 4, "host relaunched": 3, "client own": 3, "client relaunched": 4})
            self.assertEqual(ctx.console_on.call_args_list[-2:], [call(g, "set MAGProjectileStormVar to 0") for g in ("", "client")])

    def test_equal_bolts_cannot_hide_counter_reset_or_too_few_strikes(self):
        counts = {"host own": 2, "host relaunched": 0, "client own": 0, "client relaunched": 2}
        self.assertTrue(magic.bolts(counts, "", 3, stopped=True))
        counts.update({"host own": 3, "client own": 1})
        self.assertEqual(len(magic.bolts(counts, "", 3, stopped=True)), 2)
        counts["host own"] = -1
        with self.assertRaises(Missing):
            magic.bolts(counts, "", 3, stopped=True)

    def test_full_charge_releases_on_missing_frames(self):
        ctx = context()
        with patch.object(play, "event_mark", return_value=1), patch.object(play, "frame", side_effect=[1, 100]), \
                self.assertRaisesRegex(Failure, "120"):
            play.three_words(ctx, "client", 35, "cast")
        ctx.press.assert_called_once_with("client", "shout")
        ctx.release.assert_called_once_with("client", "shout")

    def test_three_word_cast_uses_the_first_new_native_event_and_one_release(self):
        ctx = context()
        game = ctx.game.return_value
        game.read_status.side_effect = [dict(frames=dict(frames=frame)) for frame in (88, 208)]
        game.rpc.side_effect = [dict(ok=True, next=7), dict(ok=True, next=8, truncated=False, events=[
            dict(kind="spell_cast", seq=7, caster=20, spell=35)])]
        play.three_words(ctx, "client", 35, "cast")
        self.assertEqual(game.rpc.call_args_list, [call(dict(cmd="engine_events", since=v)) for v in (0, 7)])
        ctx.press.assert_called_once_with("client", "shout")
        ctx.release.assert_called_once_with("client", "shout")

    def test_east_hall_uses_the_grounded_copy_and_never_reissues_place(self):
        from .actions import combat

        ctx = context(2)
        ctx.player_cell.return_value = 0x32AE7
        spot = [700, 2048, 6978]
        game = ctx.game.return_value
        game.read_status.side_effect = [dict(frames=dict(frames=f), player=dict(character_state=combat.ON_GROUND))
                                        for f in (100, 102, 103)]
        game.rpc.return_value = dict(ok=True, missing=[], values=dict(bInJumpState=False))
        ctx.actor_snapshot.return_value = dict(placement=dict(position=spot))
        combat.stage_shout(ctx, "", "client", 99)
        ctx.player_command.assert_called_once_with("client", dict(cmd="place", position=spot))
        ctx.place_before.assert_called_once_with("", 99, 300, bearing=270)
        ctx.player_cell.return_value = 0x13818
        combat.stage_shout(ctx, "", "client", 99)
        self.assertEqual(ctx.player_command.call_count, 1)
        ctx.place_before.assert_called_with("", 99, 300)
