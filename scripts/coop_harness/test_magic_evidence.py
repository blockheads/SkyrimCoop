"""Spell, transformation and shout evidence from the native RPC shapes."""
import unittest
from unittest.mock import call, patch

from .offline import Failed as Failure
from .actions import corpses as dead, magic as play, party_aggro as foes, shouts, spells as story, vampire_lord as lord
from .actions.combat import CombatActions
from .checks import Missing, corpses, fights, magic
from .common import FIREBOLT, FLAMES, STORM_CALL, STORM_CALL_BOLT, TAB_KEY
from .errors import Inconclusive
from .scenarios.combat import (
    client_beast_form_stays_client, compass_enemies_on_guest, flames_client_hits_host_npc, guest_angers_ally_party_enemy,
    guest_drags_dead_host, guest_eye_is_hosts, guest_loot_menu_follows_corpse, guest_trips_platform_guard, host_dies_guest_still_fought,
    party_aggro_host_first, reanimated_npc_stands_on_copies, shout_disintegrates_lying_host, storm_call_bolts_reach_guest,
)
from .test_combat_evidence import context
from .test_vampire_lord import ORIGINAL, sample

BOLTS = ("host own", "host relaunched", "client own", "client relaunched")


class Visuals(unittest.TestCase):
    def flames(self, host, guest):
        """The whole scenario. Each game's visuals are read in order, then its last one holds."""
        ctx = context(2)
        ctx.spawn_host_npc.return_value = 11, 2, 33
        ctx.other_player.return_value = 7
        ctx.actors_on.return_value = {"7": dict(casting=[0, FLAMES, 0, 0]), "33": dict(health=90)}
        health = iter([100])
        ctx.host_npc_health.side_effect = lambda npc: next(health, 90)
        seen = dict(host=list(host), guest=list(guest))

        def snapshot(who, actor):
            self.assertEqual(actor, dict(host=11, guest=33)[who])
            row = seen[who].pop(0) if len(seen[who]) > 1 else seen[who][0]
            return {} if row is None else dict(visuals=row)

        ctx.actor_snapshot.side_effect = snapshot
        return ctx

    def test_every_burning_effect_is_followed_on_both_games_through_release(self):
        ctx = self.flames([[7, 8], [8], []], [[7], [7, 8, 9], [7], [9]])
        flames_client_hits_host_npc.run(ctx)
        ctx.cast_spell.assert_called_once_with("guest", 33, FLAMES)
        ctx.stop_casting.assert_called_once_with("guest")
        self.assertEqual(ctx.actor_snapshot.call_count, 7)
        ctx.remove_host_npc.assert_called_once_with(11)
        self.assertEqual(len(magic.visuals([7, 8, 9], [7, 8], ended=True)), 2)

    def test_one_effect_missing_or_left_burning_on_the_guest_fails(self):
        for guest, error in (([[7]], "8 missing"), ([[7, 8], [8]], "8 still visible")):
            ctx = self.flames([[7, 8], []], guest)
            with self.subTest(guest=guest), self.assertRaisesRegex(Failure, error):
                flames_client_hits_host_npc.run(ctx)
            ctx.stop_casting.assert_called_once_with("guest")

    def test_missing_visuals_cannot_prove_the_fire_went_out(self):
        for host, guest in (([[7], []], [None]), ([[7], None], [[7], []]), ([[7], []], [[7], None])):
            ctx = self.flames(host, guest)
            with self.subTest(host=host, guest=guest), self.assertRaises(Inconclusive):
                flames_client_hits_host_npc.run(ctx)
            ctx.stop_casting.assert_called_once_with("guest")

    def test_no_player_cell_is_not_an_empty_cell(self):
        ctx = context()
        ctx.game.return_value.rpc.side_effect = [dict(ok=False, error="no player cell"), dict(ok=True, objects=[])]
        with self.assertRaises(Inconclusive):
            CombatActions.cell_objects(ctx, "client")
        self.assertEqual(CombatActions.cell_objects(ctx, "client"), {})


class BeastForm(unittest.TestCase):
    def test_race_quest_and_faction_are_independent_findings(self):
        self.assertFalse(magic.untouched(dict(race=2, running=False, rank=-1), 2))
        self.assertEqual(len(magic.untouched(dict(race=1, running=True, rank=0), 2)), 3)
        with self.assertRaises(Missing):
            magic.untouched(dict(race=2, running=False), 2)
        self.assertEqual(magic.humans(dict(host=2, guest=10), 10), ["guest still race A"])
        with self.assertRaises(Missing):
            magic.race(None, 10, changed=True)
        self.assertFalse(magic.faction(0, True))
        self.assertFalse(magic.faction(-1, False))
        self.assertTrue(magic.faction(0, False))

    def test_event_kind_spell_and_caster_are_checked_on_the_same_event(self):
        fields = dict(caster=20, spell=33)
        others = [dict(caster=21, spell=33), dict(caster=20, spell=34)]
        self.assertTrue(magic.event_problems(others, "spell_cast", fields))
        self.assertFalse(magic.event_problems([*others, fields], "spell_cast", fields))

    def test_quest_sequence_retains_the_prepress_cursor_including_zero(self):
        ctx = context()
        events = [dict(seq=0, kind="magic_effect_apply", effect=story.WEREWOLF_CHANGE_EFFECT, target=20),
                  dict(seq=1, kind="quest_start", quest=story.PLAYER_WEREWOLF_QUEST),
                  dict(seq=2, kind="magic_effect_apply", effect=story.WEREWOLF_TRANSFORM_VISUAL, target=20)]
        ctx.engine_events.return_value = events, 3
        ctx.game.return_value.rpc.return_value = dict(ok=True, current_stage=1)
        story.watch_change(ctx, "client", 0)
        self.assertEqual(ctx.engine_events.call_args_list, [call("client", 0, strict=True)] * 3)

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


    def test_the_change_is_undone_when_the_other_player_is_touched(self):
        for who, game, other in (("guest", "client", ""), ("host", "", "client")):
            ctx = context()
            ctx.race_of.return_value = 2
            ctx.engine_events.return_value = [], 5
            ranks = {game: 0, other: 0}
            with self.subTest(who=who), patch.object(story, "prepare_change"), patch.object(story, "selected"), \
                    patch.object(story, "watch_change") as watch, \
                    patch.object(story, "wait_for_race") as race, patch.object(story, "advance"), \
                    patch.object(story, "quest_running", return_value=False), \
                    patch.object(story, "werewolf_rank", side_effect=lambda ctx, g: ranks[g]), \
                    patch.object(story, "change_back") as back, self.assertRaisesRegex(Failure, "faction rank 0"):
                client_beast_form_stays_client.only_one_player_changes(ctx, who)
            ctx.tap.assert_called_once_with(game, "shout")
            watch.assert_called_once_with(ctx, game, 5)
            self.assertEqual([(c.args[1], c.kwargs) for c in race.call_args_list], [(game, {}), (other, dict(copy=True))])
            back.assert_called_once_with(ctx, game)
            self.assertIn(call(who, f"player.removespell {story.BEAST_FORM:X}"), ctx.console_on.call_args_list)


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

    def test_both_storms_are_read_once_per_game_per_round(self):
        def counters(own, copied):
            name = f"projectile {STORM_CALL_BOLT:X}"
            return dict(ok=True, counters={"session pump us": dict(count=1), name: dict(count=own),
                                           name + " relaunched": dict(count=copied)})

        for who, game in (("host", ""), ("guest", "client")):
            ctx = context()
            ctx.local_player.return_value = dict(selected_power=STORM_CALL)
            rpc = ctx.game.return_value.rpc
            rpc.side_effect = [counters(1, 1), counters(2, 2), counters(5, 2), counters(5, 3), counters(5, 4), counters(5, 6)]
            with patch.object(shouts, "three_words") as shout:
                storm_call_bolts_reach_guest.storm_strikes_on_both_games(ctx, who)
            self.assertEqual(rpc.call_count, 6)
            shout.assert_called_once()
            self.assertEqual(shout.call_args.args[1:3], (game, shouts.STORM_CALL_THREE))
            stops = [call(g, "set MAGProjectileStormVar to 0") for g in ("host", "guest")]
            self.assertEqual(ctx.console_on.call_args_list[-2:], stops)

    def test_a_bolt_the_other_game_never_shows_fails_and_still_ends_the_storm(self):
        ctx = context()
        counts = iter([{key: 0 for key in BOLTS}, dict(zip(BOLTS, (3, 0, 0, 2))), dict(zip(BOLTS, (3, 0, 0, 2)))])
        ctx.local_player.return_value = dict(selected_power=STORM_CALL)
        with patch.object(shouts, "three_words"), patch.object(shouts, "lightning", side_effect=counts), \
                self.assertRaisesRegex(Failure, "host launched 3, client replayed 2"):
            storm_call_bolts_reach_guest.storm_strikes_on_both_games(ctx, "host")
        ctx.console_on.assert_called_with("guest", "set MAGProjectileStormVar to 0")

    def test_the_reward_and_the_words_go_back_even_if_the_host_never_falls(self):
        ctx = context()
        with patch.object(shouts, "player_copy", return_value=9), patch.object(shouts, "shout_settings", return_value="saved"), \
                patch.object(shouts, "black_book", side_effect=[False, True]), patch.object(shouts, "learn_force"), \
                patch.object(shouts, "selected"), patch.object(shouts, "restore_force") as restore, \
                patch.object(shouts, "knock_state", side_effect=[None, Inconclusive("standing")]), \
                self.assertRaisesRegex(Inconclusive, "standing"):
            shout_disintegrates_lying_host.run(ctx)
        ctx.console_on.assert_called_with("host", "set DLC2BlackBookReward3 to 0")
        restore.assert_called_once_with(ctx, "client", "saved")

    def test_the_host_must_run_on_after_it_turns_to_ash(self):
        ctx = context()
        host = shouts.LyingHost(ctx, False)
        with patch.object(shouts, "frame", side_effect=[100, 100]), self.assertRaisesRegex(Failure, "keeps running"):
            host.expect_game_keeps_running()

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
        ctx.engine_events.return_value = [], 1
        with patch.object(play, "frame", side_effect=[1, 100]), \
                self.assertRaisesRegex(Failure, "120"):
            play.three_words(ctx, "client", 35, "cast")
        ctx.press.assert_called_once_with("client", "shout")
        ctx.release.assert_called_once_with("client", "shout")

    def test_three_word_cast_uses_the_first_new_native_event_and_one_release(self):
        ctx = context()
        game = ctx.game.return_value
        game.read_status.side_effect = [dict(frames=dict(frames=frame)) for frame in (88, 208)]
        ctx.engine_events.side_effect = [([], 7), ([dict(kind="spell_cast", seq=7, caster=20, spell=35)], 8)]
        play.three_words(ctx, "client", 35, "cast")
        self.assertEqual(ctx.engine_events.call_args_list, [call("client"), call("client", 7, strict=True)])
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


class PartyFights(unittest.TestCase):
    def test_every_body_is_judged_and_a_missing_one_is_a_gap(self):
        rows = {who: dict(in_combat=True, regen=1.75) for who in ("host", "guest")}
        self.assertFalse(fights.in_combat(rows, True))
        self.assertEqual(len(fights.in_combat(rows, False)), 2)
        self.assertFalse(fights.native_regen(rows, 1.75, 5, {}))
        rows["guest"]["regen"] = 1.7505
        self.assertFalse(fights.native_regen(rows, 1.75, 5, {}))
        self.assertIn("expected 5", fights.native_regen(rows, 1.75, 5, dict(guest=5))[0])
        rows["guest"] = dict(in_combat=None, regen=None)
        for check in (lambda: fights.in_combat(rows, True), lambda: fights.native_regen(rows, 1.75, 5, {})):
            with self.assertRaises(Missing):
                check()
        self.assertEqual(len(fights.in_combat(rows, False)), 2)  # the host's violation and the guest's gap

    def test_a_body_out_of_the_fight_regains_at_the_resting_rate_and_one_in_it_at_the_combat_rate(self):
        rows = dict(host=dict(in_combat=False, regen=5.0), guest=dict(in_combat=True, regen=5.0))
        self.assertEqual(fights.native_regen(rows, 1.75, 5, {}), ["guest regains 5 stamina a second, expected 1.75"])
        rows["guest"]["regen"] = 1.75
        self.assertFalse(fights.native_regen(rows, 1.75, 5, {}))

    def test_the_bystander_s_flag_agrees_with_its_copy_and_follows_the_wolf_s_detection(self):
        def rows(target, copy, bystander, its_copy):
            return {"host": dict(in_combat=target), "the guest game's copy": dict(in_combat=copy),
                    "guest": dict(in_combat=bystander), "the host game's copy": dict(in_combat=its_copy)}

        # The wolf after the host has not detected the guest (level -7).
        self.assertFalse(fights.fight_with(rows(True, True, False, False), "host", -7))
        self.assertFalse(fights.fight_with(rows(True, True, True, True), "host", -7))
        self.assertEqual(fights.fight_with(rows(True, True, False, False), "host", 58),
                         ["the NPC detects the guest (level 58) but the guest is not in combat"])
        self.assertEqual(fights.fight_with(rows(True, True, True, False), "host", 58),
                         ["the guest's copy disagrees with its owner: in combat True on its own game, False on the other"])
        self.assertEqual(fights.fight_with(rows(True, False, True, True), "host", 0),
                         ["the guest game's copy in combat False, expected True"])
        self.assertFalse(fights.fight_with(rows(False, False, True, True), "guest", -7))  # the guest is the target
        with self.assertRaises(Missing):
            fights.fight_with(rows(True, True, None, False), "host", 0)
        with self.assertRaises(Missing):
            fights.fight_with(rows(True, True, False, False), "host", None)

    def test_the_bystander_s_wait_meets_skyrim_s_gate_beside_an_owner_or_its_fight_and_the_party_s_otherwise(self):
        native, party = foes.NATIVE_WAIT_REFUSAL, foes.WAIT_REFUSAL
        # The undetected host met 40443's refusal beside the owner wolf; the
        # undetected guest got the menu beside its copy, the detected guest the refusal.
        for who, listed, menu, error in (("host", False, None, None), ("guest", True, None, None),
                                         ("guest", False, 1, None),
                                         ("guest", False, None, "refused the wait for a player not in combat"),
                                         ("host", False, 1, "did not refuse the wait for the NPC's owner")):
            ctx = context()
            ctx.player_command.side_effect = [dict(messages=[], shown=3)] + [
                dict(messages=[native], shown=4) if menu is None else dict(messages=[], shown=3)] * 3
            ctx.system_chat.side_effect = [[], [party]]
            ctx.shared_wait_menu.return_value = False
            with self.subTest(who=who, listed=listed, menu=menu), patch.object(foes, "open_rest") as opened, \
                    patch.object(foes, "pick_hours") as pick, patch.object(foes, "menu_hours", return_value=menu), \
                    patch.object(foes, "party", return_value={who: dict(in_combat=listed)}):
                if error:
                    with self.assertRaisesRegex(Failure, error):
                        foes.bystander_cannot_wait(ctx, who)
                else:
                    foes.bystander_cannot_wait(ctx, who)
                game = "client" if who == "guest" else ""
                opened.assert_called_once_with(ctx, game, False)
                self.assertEqual(pick.call_args_list, [call(ctx, game, 1)] if menu and not error else [])

    def test_a_lost_hud_line_is_no_proof_that_skyrim_let_the_guest_wait(self):
        ctx = context()
        ctx.player_command.side_effect = [dict(messages=[], shown=3)] + [dict(messages=["later"] * 32, shown=40)] * 3
        with patch.object(foes, "open_rest"), patch.object(foes, "menu_hours", return_value=1), \
                self.assertRaisesRegex(Inconclusive, "HUD history lost"):
            foes.bystander_cannot_wait(ctx, "guest")
        with self.assertRaises(Missing):
            fights.wait_answer(True, False, None)

    def test_the_bystander_s_fast_travel_is_refused_on_both_games_and_it_stays(self):
        line = "Host is in combat. The party cannot fast travel."
        for cells, fails in (([7, 7], False), ([7, 9], True)):
            ctx = context()
            ctx.system_chat.side_effect = [[], [], [line], [line]]
            ctx.player_cell.side_effect = cells
            with self.subTest(cells=cells):
                if fails:
                    with self.assertRaisesRegex(Failure, "left cell 7 for 9"):
                        foes.bystander_cannot_fast_travel(ctx, "guest")
                else:
                    foes.bystander_cannot_fast_travel(ctx, "guest")
                ctx.console_on.assert_called_once_with("client", "fasttravel 13424")

    def test_a_refusal_is_a_new_chat_line(self):
        lines = ["Lydia: hello", "You cannot wait while the party is in combat."]
        self.assertFalse(fights.refused(lines, 0, "You cannot wait while the party is in combat."))
        self.assertEqual(fights.refused(lines, 1, "You cannot wait while the party is in combat."),
                         ["no new line 'You cannot wait while the party is in combat.' (1 now, 1 before)"])
        travel = " is in combat. The party cannot fast travel."
        self.assertFalse(fights.refused(["Host is in combat. The party cannot fast travel."], 0, travel))
        with self.assertRaises(Missing):
            fights.refused(None, 0, travel)

    def test_candidates_survivor_eyes_and_compasses(self):
        players = dict(host=0x14, guest=71)
        self.assertFalse(fights.fought(dict(candidates=[dict(actor=71), dict(actor=0x14), dict(actor=9)]), players))
        self.assertEqual(fights.fought(dict(candidates=[dict(actor=0x14)]), players),
                         ["guest is not among the NPC's targets"])
        with self.assertRaises(Missing):
            fights.fought({}, players)
        self.assertFalse(fights.left_to_fight(dict(target=71, host_down=True, elapsed=12), 71))
        self.assertEqual(len(fights.left_to_fight(dict(target=0x14, host_down=False, elapsed=11.9), 71)), 3)
        with self.assertRaises(Missing):
            fights.left_to_fight(dict(target=71, elapsed=12), 71)
        self.assertFalse(fights.eyes(dict(host=dict(shows=100), guest=dict(shows=95)), 100, 5))
        self.assertEqual(len(fights.eyes(dict(host=dict(shows=0), guest=dict(shows=94)), 100, 5)), 2)
        self.assertFalse(fights.compass(dict(host=dict(enemies=1), guest=dict(enemies=1)), 1))
        self.assertTrue(fights.compass(dict(host=dict(enemies=1), guest=dict(enemies=0)), 1))
        with self.assertRaises(Missing):
            fights.compass(dict(host=dict(enemies=1), guest=None), 1)

    def test_wolf_is_hit_once_by_the_first_and_four_times_by_the_stronger(self):
        for first, stronger in (("host", "guest"), ("guest", "host")):
            ctx = context()
            ctx.spawn_host_npc.return_value = 11, 2, 12
            ctx.client_on_host.return_value = 71
            ctx.check_desync.return_value = []
            ctx.host_npc_health.side_effect = [100, 90, 90, 80, 80, 70, 70, 60, 60, 50]
            forms = dict(host=0x14, guest=71)
            ctx.host_world.side_effect = [dict(ai=dict(combat_target=forms[who])) for who in (first, stronger)]
            seen = dict(actual=1, wanted=1)
            with self.subTest(first=first), patch.object(foes, "guest_target", return_value=seen) as shown, \
                    patch.object(foes, "holds_target") as holds, patch.object(foes.Foe, "expect_combat_regen") as regen, \
                    patch.object(foes.Foe, "expect_fight_with") as fight, \
                    patch.object(party_aggro_host_first, "bystander_cannot_wait") as wait, \
                    patch.object(party_aggro_host_first, "bystander_cannot_fast_travel") as travel, \
                    patch.object(party_aggro_host_first, "expect_party_in_combat") as fighting, \
                    patch.object(party_aggro_host_first, "expect_party_at_peace") as peace:
                party_aggro_host_first.wolf_turns_on_the_stronger_attacker(ctx, first=first, stronger=stronger)
            fight.assert_called_once_with(first)
            wait.assert_called_once_with(ctx, stronger)
            travel.assert_called_once_with(ctx, stronger)
            body = dict(host=("", 11), guest=("client", 12))
            self.assertEqual(ctx.cast_spell.call_args_list,
                             [call(*body[who], FIREBOLT) for who in [first] + [stronger] * 4])
            self.assertEqual([c.args[2] for c in shown.call_args_list], [body[first][0], body[stronger][0]])
            holds.assert_called_once_with(ctx, 11, forms[stronger])
            self.assertEqual((regen.call_count, fighting.call_count, peace.call_count), (2, 1, 1))

    def test_the_party_reading_resolves_each_games_own_copy(self):
        def body(active, rate):
            return dict(ai_state=dict(in_combat=active), values=dict(stamina_regen=dict(rate=rate)))

        ctx = context()
        ctx.other_player.side_effect = [71, None]
        ctx.game.return_value.read_status.return_value = dict(world={"20": body(True, 1.75), "71": body(False, 5)})
        rows = foes.party(ctx)
        self.assertEqual(rows["host"], dict(in_combat=True, regen=1.75))
        self.assertEqual(rows["the host game's copy"], dict(in_combat=False, regen=5))
        self.assertEqual(rows["the guest game's copy"], dict(in_combat=None, regen=None))

    def fought_by(self, target, **changes):
        """Both games show a fight in which the NPC goes for `target`."""
        ctx = context()
        ctx.spawn_host_npc.return_value = 11, 2, 12
        ctx.client_on_host.return_value = ctx.other_player.return_value = 71
        ctx.host_world.return_value = dict(ai=dict(combat_target=target))
        player = dict(ai_state=dict(in_combat=True))
        ctx.game.return_value.read_status.return_value = dict(world={"20": player, "71": player})
        ctx.crime_command.return_value = dict(reaction=1, hostile=True, level=1, seeing=1, stealth=0, in_combat=True) | changes
        ctx.compass_enemies.return_value = dict(enemies=1, markers=4)
        return ctx

    def test_a_blow_on_one_player_starts_the_partys_fight(self):
        ctx = self.fought_by(0x14)
        compass_enemies_on_guest.run(ctx)
        ctx.fight.assert_called_once_with("", 11, 1, until_dead=False)
        ctx.compass_enemies.side_effect = [dict(enemies=1), dict(enemies=0)]
        with self.assertRaisesRegex(Failure, "guest compass enemies 0"):
            compass_enemies_on_guest.run(ctx)

        ctx = self.fought_by(71)
        guest_angers_ally_party_enemy.run(ctx)
        ctx.equip_weapon.assert_called_once_with("client", 0)
        self.assertEqual([c.kwargs["target"] for c in ctx.crime_command.call_args_list], [71, 0x14])
        with self.assertRaisesRegex(Failure, "hostile"):
            guest_angers_ally_party_enemy.run(self.fought_by(71, hostile=False))

    def test_the_guests_eye_and_the_guards_second_target(self):
        ctx = self.fought_by(71)
        guest_eye_is_hosts.run(ctx)
        self.assertEqual([(c.args[0], c.kwargs["actor"]) for c in ctx.crime_command.call_args_list], [("", 71), ("client", 0x14)])
        with self.assertRaisesRegex(Failure, "guest eye shows 0"):
            guest_eye_is_hosts.run(self.fought_by(71, stealth=100))

        ctx = self.fought_by(0x14)
        guest_trips_platform_guard.run(ctx)
        self.assertEqual([c.args[:2] for c in ctx.go_to.call_args_list],
                         [("client", foes.PLATFORM_GUARD), ("", foes.PLATFORM_GUARD), ("client", foes.PLATFORM_TRIGGER),
                          ("client", "beirand")])
        ctx = self.fought_by(71)
        with self.assertRaisesRegex(Failure, "host target"):
            guest_trips_platform_guard.run(ctx)
        ctx.unstage.assert_called_once_with()

    def test_a_host_back_before_the_fight_ends_fails_and_the_inn_is_left_clean(self):
        ctx = context()
        ctx.client_on_host.return_value = 71
        game = ctx.game.return_value
        game.rpc.return_value = dict(ok=True, candidates=[dict(actor=0x14), dict(actor=71)])
        game.read_status.return_value = dict(world={str(foes.ORGNAR): dict(ai=dict(combat_target=71))},
                                             game=dict(death=dict(down=False)))
        ctx.host_world.return_value = dict(ai=dict(combat_target=0x14))
        with patch.object(foes, "wait_down"), self.assertRaisesRegex(Failure, "host still down"):
            host_dies_guest_still_fought.run(ctx)
        self.assertIn(call("host", f"{foes.ORGNAR:X}.stopcombat"), ctx.console_on.call_args_list)
        for who in ("host", "guest"):
            self.assertEqual([c for c in ctx.god_mode.call_args_list if c.args[0] == who][-1], call(who, False))
        ctx.unstage.assert_called_once_with()
        ctx.scene.assert_called_with(at="coc QASmoke", pin=False)

    def test_both_players_hit_orgnar_before_the_host_dies(self):
        ctx = context()
        ctx.client_on_host.return_value = 71
        order = []
        ctx.fight.side_effect = lambda game, npc, swings, **_: order.append((game, swings))
        ctx.console_on.side_effect = lambda game, line: order.append(line) if line == "player.kill" else None
        ctx.game.return_value.rpc.return_value = dict(ok=True, candidates=[dict(actor=0x14), dict(actor=71)])
        ctx.host_world.return_value = dict(ai=dict(combat_target=0x14))
        with patch.object(foes, "wait_down"), patch.object(host_dies_guest_still_fought, "expect_guest_fights_on"):
            host_dies_guest_still_fought.run(ctx)
        self.assertEqual(order, [("client", 1), ("", 3), "player.kill"])

        # Struck, but no longer after the host: its death would turn nobody.
        ctx.host_world.return_value = dict(ai=dict(combat_target=71))
        with self.assertRaisesRegex(Failure, "host target"):
            foes.both_strike_back(foes.Foe(ctx, 11, 11))

    def test_a_lost_fight_says_when_the_npc_last_fought_the_guest(self):
        def host(target, down=True):
            return dict(world={"11": dict(ai=dict(combat_target=target))}, game=dict(death=dict(down=down)))

        ctx = context(3)
        ctx.client_on_host.return_value = 71
        ctx.game.return_value.read_status.side_effect = [host(71), host(0), host(0, down=False)]
        with patch.object(foes, "monotonic", side_effect=[0, 1, 5, 10]), patch.object(foes, "check") as checked:
            checked.side_effect = Failure("back")
            with self.assertRaisesRegex(Failure, "back"):
                foes.expect_guest_fights_on(foes.Foe(ctx, 11, 11))
        self.assertEqual(checked.call_args.args[2]["fought_guest_until"], 1)

    def test_both_innkeepers_are_frozen_before_either_stops_fighting(self):
        ctx = context()
        order = []
        ctx.freeze.side_effect = lambda game, npc, *on: order.append(("freeze", npc))
        ctx.console_on.side_effect = lambda game, line: order.append(("stop", int(line.split(".")[0], 16)))
        foes.innkeepers_stop_fighting(ctx)
        self.assertEqual(order, [("freeze", foes.ORGNAR), ("freeze", foes.DELPHINE), ("stop", foes.ORGNAR), ("stop", foes.DELPHINE)])

    def test_the_hosts_return_during_the_fight_is_final(self):
        def host(down):
            return dict(world={"11": dict(ai=dict(combat_target=71))}, game=dict(death=dict(down=down)))

        for later, error in ((True, None), (False, "host still down")):
            ctx = context(3)
            ctx.client_on_host.return_value = 71
            ctx.game.return_value.read_status.side_effect = [host(True), host(later), host(True)]
            orgnar = foes.Foe(ctx, 11, 11)
            with self.subTest(later=later), patch.object(foes, "monotonic", side_effect=[0, 1, 11, 12]):
                if error is None:
                    foes.expect_guest_fights_on(orgnar)
                    self.assertEqual(ctx.game.return_value.read_status.call_count, 3)
                    continue
                with self.assertRaisesRegex(Failure, error):
                    foes.expect_guest_fights_on(orgnar)
                self.assertEqual(ctx.game.return_value.read_status.call_count, 2)


class Bodies(unittest.TestCase):
    def test_an_open_list_shows_one_entry(self):
        row = dict(menus=["ContainerMenu"], entries=["Clothes", "Sweet Roll"])
        self.assertFalse(fights.listed_once(row, "Clothes"))
        self.assertEqual(fights.listed_once(dict(row, entries=["Clothes"] * 2), "Clothes"), ["Clothes listed 2, expected 1"])
        self.assertTrue(fights.listed_once(dict(menus=[], entries=None), "Clothes"))
        for entries in (None, [None]):
            with self.assertRaises(Missing):
                fights.listed_once(dict(row, entries=entries), "Clothes")

    def test_clothes_go_to_the_guest_alone_and_the_menu_is_closed_after(self):
        ctx = context()
        ctx.spawn_host_npc.return_value = 11, 2, 12
        ctx.actor_snapshot.return_value = dict(state=dict(dead=True))
        ctx.actors_on.return_value = {"12": dict(dead=True)}
        ctx.menus.return_value = {"ContainerMenu"}
        ctx.game.return_value.read_status.return_value = dict(menus=[])
        ctx.item_count.return_value = 3
        before = dict(corpse=1, copy=1, guest=0, record=0, host=0)
        after = dict(corpse=0, copy=0, guest=1, record=1, host=0)
        listed = dict(menus=["ContainerMenu"], entries=["Clothes"])
        with patch.object(dead.Loot, "clothes", side_effect=[before, after]), \
                patch.object(dead, "open_menus", return_value=listed["menus"]):
            ctx.menu_entries.return_value = listed["entries"]
            guest_loot_menu_follows_corpse.run(ctx)
        ctx.loot.assert_called_once_with("client", 12, "Clothes")
        ctx.tap_key.assert_called_once_with("client", TAB_KEY)
        with patch.object(dead.Loot, "clothes", side_effect=[before, dict(after, host=1, copy=1)]), \
                self.assertRaisesRegex(Failure, "copy 1, expected 0.*host 1, expected 0"):
            guest_loot_menu_follows_corpse.run(ctx)

    def test_the_raised_zombie_is_read_through_the_one_copy_its_session_has_now(self):
        # The raise retires the dead body's copy (DBC) and the
        # guest shows a new one (DBD); copy_of right after the raise still found DBC, so every later read was of DBC.
        session, old, new = 0x80000000FF00082A, 0xFF000DBC, 0xFF000DBD
        up = dict(state=dict(dead=False), mod=dict(runtime=dict(life_state=corpses.REANIMATED)), placement={})
        lying = dict(state=dict(dead=True), mod=dict(runtime=dict(life_state=2)), placement={})
        host = dict(world={"17": up})
        loaded = dict(session_id=session, has_3d=True)
        guests = [dict(actors={str(old): loaded, str(new): loaded}, world={str(old): lying, str(new): up}),
                  dict(actors={str(new): dict(loaded, has_3d=False)}, world={str(new): up}),
                  dict(actors={str(new): loaded, "20": dict(session_id=1, has_3d=True)}, world={str(new): up}),
                  dict(actors={}, world={})]
        zombie = dead.Zombie(context(), 17, session, old)
        for guest, problems, copy in (
                (guests[0], [f"guest zombie: multiple copies: ['{old}', '{new}']"], old),
                (guests[1], ["guest zombie: FF000DBD has no model"], old),
                (guests[2], [], new), (guests[3], ["guest zombie: no copy with this session id"], new)):
            zombie.ctx.actors_on.return_value = guest["actors"]
            with patch.object(dead, "status", side_effect=lambda _, game: guest if game else host):
                rows = zombie.bodies()
            self.assertEqual(corpses.raised(rows), problems)
            self.assertEqual(zombie.copy, copy)
            # The stand check reads the same rows: a lost or extra copy is named, never a KeyError.
            placed = {who: dict(row, position=[0, 0, 0]) if "problem" not in row else row for who, row in rows.items()}
            self.assertEqual(corpses.together(placed, 60), problems)
        self.assertEqual(corpses.together(dict(host=dict(position=[0, 0, 0]), guest=dict(position=[61, 0, 0])), 60),
                         ["guest 61.0 from host, expected at most 60"])

    def test_a_raised_body_is_alive_on_both_games(self):
        up = dict(dead=False, life=corpses.REANIMATED)
        self.assertFalse(corpses.raised(dict(host=up, guest=up)))
        # Before the fix the copy got up on its feet and stayed in life state 2.
        self.assertEqual(len(corpses.raised(dict(host=up, guest=dict(dead=True, life=2)))), 2)
        with self.assertRaises(Missing):
            corpses.raised(dict(host=up, guest={}))
        self.assertFalse(corpses.near(dict(host=[0, 0, 0], guest=[60, 0, 0]), 60))
        self.assertTrue(corpses.near(dict(host=[0, 0, 0], guest=[61, 0, 0]), 60))
        with self.assertRaises(Missing):
            corpses.near(dict(host=[0, 0, 0], guest=None), 60)

    def test_the_zombie_is_followed_into_its_new_copy(self):
        ctx = context()
        ctx.spawn_host_npc.return_value = 11, 2, 12
        ctx.copy_of.return_value = 44
        ctx.actor_snapshot.return_value = dict(state=dict(dead=True))
        ctx.actors_on.return_value = {"44": dict(session_id=2, has_3d=True)}
        body = dict(state=dict(dead=False), mod=dict(runtime=dict(life_state=4)), placement=dict(position=[0, 0, 0]))
        world = {form: body for form in ("20", "11", "44")}
        # 12 is the dead body's copy, which the guest retires (pair-2 09:24: FF000DBD stayed dead, FF000DBE rose).
        world["12"] = dict(body, state=dict(dead=True), mod=dict(runtime=dict(life_state=2)))
        ctx.game.return_value.read_status.return_value = dict(world=world)
        # The stage's own clutter stays. Each game's pile has its own id.
        clutter, piles = {5: dict(type=24)}, {"": 61, "client": 62}

        def refs(game):
            killed = ctx.console_on.call_args_list.count(call("host", "B.kill")) % 2 == 0
            return {**clutter, piles[game]: dict(type=24)} if killed and ctx.reanimate.called else clutter
        ctx.world_state.side_effect = refs
        with patch.object(dead, "player_copy", return_value=91):
            reanimated_npc_stands_on_copies.run(ctx)
        for game, pile in piles.items():
            self.assertIn(call(game, f"{pile:08X}.disable"), ctx.console_on.call_args_list)
            self.assertIn(call(game, f"{pile:08X}.markfordelete"), ctx.console_on.call_args_list)
        self.assertFalse([c for c in ctx.console_on.call_args_list if c.args[1].startswith("00000005")])
        ctx.reanimate.assert_called_once_with(11)
        self.assertEqual(ctx.copy_of.call_args_list, [call("client", 2)])  # after the rejoin; the raise reads by session
        self.assertEqual(ctx.console_on.call_args_list.count(call("host", "B.kill")), 2)
        world["44"] = dict(body, mod=dict(runtime=dict(life_state=2)))
        with patch.object(dead, "player_copy", return_value=91), self.assertRaisesRegex(Failure, "guest life state 2"):
            reanimated_npc_stands_on_copies.run(ctx)

    def test_a_drag_must_reach_the_owners_body(self):
        self.assertFalse(corpses.pulled(dict(before=[0, 0, 0], after=[50, 0, 0]), 50))
        self.assertTrue(corpses.pulled(dict(before=[0, 0, 0], after=[49, 0, 0]), 50))
        with self.assertRaises(Missing):
            corpses.pulled(dict(before=[0, 0, 0], after=None), 50)

    def test_the_wolf_is_let_go_when_the_hold_breaks(self):
        ctx = context()
        ctx.spawn_host_npc.return_value = 11, 2, 12
        ctx.actor_snapshot.return_value = dict(state=dict(dead=True))
        ctx.actors_on.return_value = {"12": dict(dead=True)}
        ctx.carry.side_effect = Failure("holding broke")
        with patch.object(dead, "pelvis", return_value=[0, 0, 0]), self.assertRaisesRegex(Failure, "holding broke"):
            guest_drags_dead_host.run(ctx)
        ctx.grab.assert_called_once_with("client", 12)
        ctx.hold_key.assert_called_once_with("client", "e", 0.1)
        self.assertIn(call("", "0000000B.disable"), ctx.console_on.call_args_list)

    def test_each_player_drags_the_other_and_the_victim_comes_back(self):
        ctx = context()
        ctx.spawn_host_npc.return_value = 11, 2, 12
        ctx.actor_snapshot.return_value = dict(state=dict(dead=True))
        ctx.actors_on.return_value = {"12": dict(dead=True)}
        ctx.kill_player.side_effect = [91, 92]
        ctx.death_state.return_value = dict(down=True)
        with patch.object(dead, "pelvis", side_effect=[[0, 0, 0], [80, 0, 0]]), patch.object(dead, "wait_down") as back, \
                patch.object(dead, "party_held_in_combat") as fight:
            guest_drags_dead_host.run(ctx)
        self.assertEqual([c.kwargs for c in ctx.kill_player.call_args_list], [dict(attacker="client"), dict(attacker="")])
        self.assertEqual(fight.call_args_list, [call(ctx, "client"), call(ctx, "")])
        self.assertEqual(ctx.drags_dead_player.call_args_list, [call("client"), call("")])
        self.assertEqual([(c.args[1], c.args[4]) for c in back.call_args_list], [("", False), ("client", False)])
        # The wolf's only: drags_dead_player compares the players' bodies itself.
        self.assertEqual(ctx.ragdoll_lies_as_owner.call_args_list, [call(owner="", actor=11, other="client", copy=12)] * 2)
