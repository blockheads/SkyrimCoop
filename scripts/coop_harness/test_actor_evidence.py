"""Replay actor, follower and population observations through the scenario checks."""
import unittest
from unittest.mock import Mock, call, patch

from .actions.actors import ActorsActions, wait_copy
from .actions.input import InputActions
from .checks import Missing, actors, followers, population
from .common import POTENTIAL_MARRIAGE, SANDBOX_256, SANDBOX_1024, VILKAS
from .errors import GameCrash, Inconclusive, TestFailure
from .scenarios import ai, native_followers, npc_choices
from .scenarios import followers as story
from .scenarios import population as town
from .scenarios.recorded import held_copy_goes_with_owner as olava
from .test_live_oracles import wait


def offline():
    return Mock(wait_for=wait, failure=TestFailure, cleanup_errors=[])


class ActorEvidence(unittest.TestCase):
    def test_absent_copy_fails_but_unloaded_player_or_lost_field_is_inconclusive(self):
        ctx = offline()
        ctx.actors_on = InputActions.actors_on.__get__(ctx)
        read = ctx.game.return_value.read_status
        loaded = dict(world={"20": {}}, player={}, actors={})

        def alive():
            return wait_copy(ctx, "copy alive", 87, "dead", lambda dead: [] if dead is False else ["dead"], 3)

        for gap in (None, dict(loaded, player=None), dict(loaded, world={}), dict(loaded, actors={"87": {}})):
            read.return_value = gap
            with self.subTest(gap=gap), self.assertRaises(Inconclusive):
                alive()
        read.return_value = loaded
        with self.assertRaisesRegex(TestFailure, "00000057 is absent") as failure:
            alive()
        self.assertEqual(failure.exception.verdict, "FAIL")
        read.side_effect = [loaded, dict(loaded, actors={"87": dict(dead=False)})]
        self.assertIs(alive(), False)
        read.assert_called_with(live=True)

    def test_stack_extras_need_a_separate_exact_twin_and_an_answer(self):
        ctx = offline()
        rpc = ctx.game.return_value.rpc
        rpc.side_effect = [None, dict(ok=True, stacks=[dict(types=[61, 142])]),
                           dict(ok=True, stacks=[dict(types=[61]), dict(types=[142, 22])])]
        result = ActorsActions.expect_stack_extra(ctx, "client", 11, 22, 61, beside=[22, 142])
        self.assertEqual(result, [[61], [142, 22]])
        self.assertEqual(rpc.call_args_list, [call(dict(cmd="stack_extras", object=11, item=22), timeout=10)] * 3)
        self.assertEqual(len(actors.stack_extra([[22, 22]], 61, [22])), 2)
        for wrong in ([], [[61, 142]], [[61], [142, 22]]):
            self.assertTrue(actors.stack_extra(wrong, 61, [142]))
        for malformed in ([None], [[True]], [[22, None]]):
            with self.assertRaises(Missing):
                actors.stack_extra(malformed, 61)

    def test_placed_actor_must_follow_visibly_or_retire_without_a_model(self):
        ctx = offline()
        ctx.actor_place.side_effect = lambda game, form: ActorsActions.actor_place(ctx, game, form)
        home = dict(ok=True, disabled=False, has_3d=True, position=[1, 2, 3], cell=42)
        retired = dict(home, copy=False, has_3d=False, cell=0)
        rpc = ctx.game.return_value.rpc
        for gap in (None, dict(retired, copy=None), dict(retired, has_3d=None)):
            rpc.side_effect = [home, gap] * 3
            with self.subTest(gap=gap), self.assertRaises(Inconclusive):
                ActorsActions.copy_follows_host(ctx, 21, "goes home")
        for guest in (dict(ok=False, error="no such actor"), dict(ok=True, deleted=True, has_3d=False),
                      retired, dict(retired, disabled=True), dict(home, copy=True)):
            rpc.side_effect = [home, guest] * 3
            with self.subTest(guest=guest):
                self.assertTrue(ActorsActions.copy_follows_host(ctx, 21, "goes home"))
        for stray in (dict(home, copy=False), dict(retired, copy=True), dict(deleted=True, has_3d=True),
                      dict(home, copy=True, cell=17), dict(home, copy=True, position=[1, 2, 67])):
            with self.subTest(stray=stray):
                self.assertTrue(actors.follows_home(dict(host=home, guest=stray)))

    def test_olava_stays_unbound_and_hidden_through_guest_enable(self):
        ctx = offline()
        ctx.local_player.return_value = dict(local_actors={})
        staged = dict(copy=True, has_3d=True, disabled=False)
        hidden = dict(copy=False, has_3d=False, disabled=False)
        ctx.actor_place.side_effect = [staged, staged, hidden, hidden]
        olava.run(ctx)
        self.assertEqual(ctx.console_on.call_args_list, [call("", "1A699.moveto 1A69C"), call("client", "1A699.enable")])
        for field in ("copy", "has_3d"):
            ctx.actor_place.side_effect = [staged, hidden, dict(hidden, disabled=True, **{field: True})]
            with self.subTest(field=field), self.assertRaisesRegex(TestFailure, f"enable.*{field}") as failure:
                olava.run(ctx)
            self.assertEqual(failure.exception.verdict, "FAIL")
        ctx.local_player.return_value = {}
        ctx.actor_place.side_effect = [staged]
        ctx.console_on.reset_mock()
        with self.assertRaises(Inconclusive):
            olava.run(ctx)
        ctx.console_on.assert_called_once_with("", "1A699.moveto 1A69C")

    def test_absent_copy_is_a_difference_and_unreadable_status_is_a_gap(self):
        ctx = offline()
        read = ctx.game.return_value.read_status
        read.return_value = None
        with self.assertRaises(Inconclusive):
            ActorsActions.copy_of(ctx, "client", 9)
        read.return_value = dict(player={"has_3d": True}, actors={})
        with self.assertRaisesRegex(TestFailure, "no copy with this session id"):
            ActorsActions.copy_of(ctx, "client", 9)
        read.return_value["actors"]["123"] = dict(session_id=9, has_3d=True)
        self.assertEqual(ActorsActions.copy_of(ctx, "client", 9), 123)

    def test_a_released_lock_is_fatal_even_beside_an_unidentified_owner(self):
        unknown = dict(live=True, kind=4, owner_gone=None)
        known = dict(unknown, owner_gone=False, copy=12, stage="loading")
        self.assertEqual(actors.live_locks([known]), [])
        with self.assertRaises(Missing):
            actors.live_locks([unknown])
        self.assertIn("released lock", actors.live_locks([unknown, dict(known, owner_gone=True)])[0])

    def test_packages_use_one_snapshot_and_one_condition_per_guest_poll(self):
        ctx = offline()
        ctx.is_current_package.return_value = True
        ctx.actor_state.side_effect = [dict(ai_state=dict(package=p), ai=dict(running_package=p))
                                       for p in (SANDBOX_256, SANDBOX_1024)]
        ai.scenario_copy_runs_owners_package(ctx)
        self.assertEqual(ctx.actor_state.call_count, 2)
        self.assertEqual(ctx.is_current_package.call_count, 4)
        ctx.actor_state.side_effect = [dict(ai_state=dict(package=7), ai=dict(running_package=8))] * 3
        ctx.is_current_package.side_effect = lambda game, *args: not game
        ctx.release_host_npc.side_effect = RuntimeError("cleanup")
        with self.assertRaisesRegex(TestFailure, "package.*current.*running_package"):
            ai.scenario_copy_runs_owners_package(ctx)
        self.assertEqual(ctx.actor_state.call_count, 5)
        self.assertEqual(ctx.player_command.call_count, 3)
        self.assertEqual(str(ctx.cleanup_errors[0]), "cleanup")

    def test_combat_requires_both_states_and_the_persistent_target(self):
        host = dict(in_combat=True, combat=1, combat_target=20)
        row = dict(host=host, guest=dict(host, combat_target=500), host_player=500)
        self.assertFalse(actors.combat_copy(row))
        row["guest"].update(in_combat=False, combat=2, combat_target=20)
        self.assertEqual(len(actors.combat_copy(row)), 3)
        with self.assertRaises(Missing):
            actors.combat({}, False)
        with self.assertRaises(Missing):
            actors.combat({"in_combat": 0}, False)

    def test_guest_must_be_out_before_the_switch_and_the_fight_stops_after_each_target(self):
        ctx = offline()
        ctx.client_on_host.return_value = 88
        ctx.actor_place.return_value = dict(position=[100, 0, 0])
        direct = [dict(combat_target=88), dict(in_combat=True), dict(in_combat=False)]
        host = [dict(combat_target=20), dict(in_combat=True)]
        ctx.ai_state.side_effect = direct + host + [dict(in_combat=False)] + direct
        ai.scenario_guest_player_in_switched_combat(ctx)
        self.assertEqual(ctx.console_on.call_args_list[4], call("", "player.setpos x 1600"))
        ctx.console_on.reset_mock()
        ctx.ai_state.side_effect = direct + host + [dict(in_combat=True)]
        with self.assertRaisesRegex(TestFailure, "stays out"):
            ai.scenario_guest_player_in_switched_combat(ctx)
        self.assertNotIn(call("", "player.setpos x 1600"), ctx.console_on.call_args_list)

    def test_removed_faction_requires_the_exact_negative_rank_on_the_copy(self):
        ctx = offline()
        ctx.stage_host_npc.return_value = 88
        rpc = ctx.game.return_value.rpc
        rpc.side_effect = [dict(ok=True, result=n) for n in (1, 1, 3, 3, -2, -1, -2)]
        ai.scenario_copy_holds_owners_factions(ctx)
        self.assertEqual(rpc.call_args_list[-1], call(dict(cmd="faction_rank", actor=88, faction=POTENTIAL_MARRIAGE)))
        self.assertEqual(ctx.console_on.call_count, 4)
        self.assertTrue(actors.faction(-1, -2))
        self.assertTrue(actors.faction(0, None))
        ctx.console_on.assert_called_with("", f"{VILKAS:X}.setfactionrank {POTENTIAL_MARRIAGE:X} 0")

    def test_leveled_guard_needs_both_the_resolved_level_and_display_name(self):
        owner = dict(name="Guard", level=1000)
        ctx = offline()
        ctx.actor_state.return_value = dict(identity=owner, mod=dict(fade_state=0))
        ctx.player_command.return_value = {}
        with patch.object(npc_choices, "log"):
            npc_choices.compare_choice(ctx, 42, 51)
        self.assertEqual(ctx.actor_state.call_args_list, [call("", 42), call("client", 51)] * 2)
        self.assertEqual(len(actors.identity(dict(host=owner, guest=dict(name="Bandit", level=1)))), 2)
        with self.assertRaises(Missing):
            actors.identity(dict(host={}, guest={}))

    def test_onmunds_enchantment_uses_the_matching_poll_for_judgment_and_reporting(self):
        ctx = offline()
        ctx.spawn_host_npc.return_value = (50, 100, 51)
        ctx.actor_state.return_value = dict(mod=dict(fade_state=0))
        ctx.check_desync.return_value = []
        pool = dict(index=25, permanent=110, temporary=30)
        rpc = ctx.game.return_value.rpc
        rpc.side_effect = [dict(ok=True, pools=[dict(index=24), p]) for p in
                           (pool, pool, dict(pool, temporary=60), pool, dict(pool, temporary=30.5))]
        with patch.object(npc_choices, "log"):
            npc_choices.fortified_pools(ctx)
        self.assertEqual(rpc.call_count, 5)
        ctx.remove_host_npc.assert_called_once_with(50)
        self.assertEqual(len(actors.magicka(dict(host=pool, guest=dict(pool, permanent=111, temporary=60)))), 2)
        with self.assertRaises(Missing):
            actors.magicka(dict(host=pool, guest=dict(pool, permanent=None)))


class FollowerEvidence(unittest.TestCase):
    def test_a_moving_info_row_cannot_confirm_the_wrong_response_to_a_reused_topic(self):
        ctx = offline()
        options = [dict(topic=7, info=8), dict(topic=7, info=9)]
        offered = dict(menu=True, speaker=42, speaker_talking=False, options=options,
                       swf=dict(state=1, allow_progress=1, cursor=7, cursor_index=0))
        ctx.dialogue.side_effect = [offered, dict(offered, options=options[::-1])]
        with self.assertRaisesRegex(TestFailure, "highlighted info"):
            native_followers.pick_line(ctx, "guest", 42, 7, 8)
        ctx.tap_key.assert_not_called()

    def test_trading_cannot_change_either_leader_or_open_the_witness_menu(self):
        row = dict(host=dict(player=41, leader=41), guest=dict(leader=41), menus=["HUD Menu"])
        self.assertEqual(followers.trade(row), [])
        row["menus"].append("ContainerMenu")
        row["host"]["leader"] = row["guest"]["leader"] = 55
        self.assertEqual(len(followers.trade(row)), 3)
        with self.assertRaises(Missing):
            followers.trade(dict(row, menus=None))

    def test_bad_wait_wrong_slot_and_mismatched_native_leader_are_all_reported(self):
        shared = dict(ready=True, life=2, subject=40, member=True, waiting=False, leader=90)
        rows = dict(host=dict(shared, human=42, teammate=True, wait_value=0.0, following=31),
                    guest=dict(shared, player=90))
        args = (rows, {"host": 42}, "human", "guest", 31)
        self.assertFalse(followers.agreement(*args))
        rows["host"].update(human=0, following=20, wait_value=1)
        rows["guest"].update(life=3, waiting=True, leader=91)
        self.assertEqual(len(followers.agreement(*args)), 6)
        rows["guest"] = dict(ready=False)
        self.assertIn("not ready", followers.agreement(*args)[0])

    def test_idle_fails_on_the_first_transient_restart_without_waiting_for_a_better_poll(self):
        ctx = offline()
        status = dict(ready=True, member=True, waiting=False, teammate=True, subject=43, leader=51, life=3, restarts=10)
        actor = dict(subject=43, dead=False, mode="local", model=True, root=[0, 0, 0], position=[1, 2, 3])
        people = dict(actors=[actor, dict(actor, subject=51, mode="copy")])
        ctx.player_command.side_effect = [status, people, dict(status, restarts=11), people]
        with patch.object(native_followers, "recruit", return_value={"host": 1}):
            with self.assertRaisesRegex(TestFailure, "restarts"):
                native_followers.idle(ctx)
        self.assertEqual(ctx.player_command.call_count, 4)

    def test_restored_party_requires_a_new_shared_world_old_hour_and_active_alias(self):
        seat = dict(world=9, online=True, others=[23], player_id=1, has_3d=True, world_ready=True,
                    kill_camera=False, menus=["HUD Menu"], hour=12.1)
        row = dict(host=seat, guest=dict(seat, player_id=2), slot=10, wait=0)
        self.assertFalse(followers.restored(row, 8, 10))
        row["guest"].update(hour=17, others=[], world=7)
        wrong = followers.restored(dict(row, wait=1, slot=0), 9, 10)
        self.assertEqual(len(wrong), 6)
        with self.assertRaises(Missing):
            followers.alias([], 0)
        self.assertEqual(followers.alias([dict(id=0, ref=0)], 0), 0)

    def test_anchor_resolves_the_new_copy_in_the_same_host_world_as_the_path(self):
        ctx = offline()
        def world(target, guest):
            return dict(world={"20": dict(player=True), "30": dict(player=False, ai=dict(follow_target=target)),
                               str(guest): dict(player=True)})
        ctx.game.return_value.read_status.side_effect = [world(1, 2), world(3, 3)]
        story.follows(ctx, 30, "guest")
        self.assertEqual(ctx.game.return_value.read_status.call_count, 2)
        ctx.player_copy.assert_not_called()
        self.assertTrue(followers.follow_target(dict(absent=True, expected=20)))

    def test_arrival_drift_is_horizontal_and_fatal_before_the_follower_settles(self):
        ctx = offline()
        peak = dict(host=0, guest=0)
        story.record_drift(ctx, [0, 0, 0], dict(host=[6, 8, 90], guest=[0, 0, 100]), peak)
        with self.assertRaisesRegex(TestFailure, "host.*guest"):
            story.record_drift(ctx, [0, 0, 0], dict(host=[11, 0, 0], guest=[0, 12, 0]), peak)
        with self.assertRaisesRegex(TestFailure, "guest"):
            story.record_drift(ctx, [0, 0, 0], dict(host=None, guest=[12, 0, 0]), dict(host=0, guest=0))
        self.assertTrue(followers.landed([40, 0, 0], [0, 0, 0]))
        self.assertFalse(followers.landed([39, 0, 80], [0, 0, 0]))


class PopulationEvidence(unittest.TestCase):
    def test_missing_retirement_cannot_prove_collection_and_failures_name_both_screens(self):
        ctx = offline()
        ctx.player_command.return_value = dict(remaining=[dict(form=42, deleted=True)])
        with self.assertRaisesRegex(TestFailure, "host.*guest"):
            town.verify_retirement(ctx, {"host": {42: 99}, "guest": [88]})
        self.assertEqual(ctx.player_command.call_count, 6)
        self.assertEqual(ctx.player_command.call_args_list[0].args[1]["handles"], {"42": 99})
        ctx.player_command.return_value = dict(remaining=None)
        with self.assertRaises(Inconclusive):
            town.verify_retirement(ctx, {"guest": [88]})

    def test_installed_inn_can_replace_both_solo_models_and_reuse_the_chicken_form(self):
        keeper = dict(form=population.ORGNAR, base=15, mode="local", subject=18, model=True, root=[0, 0, 0],
                      dead=False, position=[0, 0, 0], sit=0, yaw=0, graph_tick=0, registration=0, ready=False)
        bird = dict(keeper, form=0xFF000001, base=population.CHICKEN, subject=19)
        original = dict(keeper, subject=0)
        solo = dict(bird, subject=0, handle=30)
        copy = dict(keeper, mode="copy", ready=True, registration=51, graph_tick=200, model_changed=True)
        new = dict(bird, mode="copy", ready=True, registration=2, handle=21)
        host, guest = [keeper, bird], [copy, new]
        with self.assertRaisesRegex(Missing, "host.*chicken"):
            population.inn_problems([keeper], guest)
        self.assertFalse(population.inn_problems(host, guest))
        self.assertTrue(population.inn_problems(host, [copy]))
        self.assertTrue(population.inn_problems(host, guest, solo["form"]))
        copies = {new["form"]: new["handle"]}
        self.assertFalse(population.restoration([original, solo], original, solo["form"], copies))
        for wrong in ([], [dict(solo, handle=21)], [dict(solo, form=0xFF000002)], [dict(solo, model=False)]):
            self.assertTrue(population.restoration([original, *wrong], original, solo["form"], copies))
        copy.update(yaw=1, position=[8, 0, 0], root=[12, 0, 0], sit=1)
        problems = " ".join(population.inn_problems(host, [*guest, dict(solo, form=0xFF000002)]))
        for key in ("chicken", "position gap", "root gap", "yaw", "sit"):
            self.assertIn(key, problems)

    def test_joined_model_generation_must_match_even_if_the_registration_does_not_change(self):
        ctx = offline()
        copy = dict(form=population.ORGNAR, registration=51, model_changed=True)
        rows = dict(guest=dict(actors=[copy]))

        def gait(**changes):
            return dict(actors={str(population.ORGNAR): dict(registration=51, model=42) | changes})

        ctx.player_command.return_value = gait()
        first = town.inn_model(ctx, rows)
        self.assertEqual(first, 42)
        town.inn_model(ctx, rows, first)
        for key in ("model", "registration"):
            ctx.player_command.return_value = gait(**{key: None})
            with self.assertRaises(Inconclusive):
                town.inn_model(ctx, rows, first)
            ctx.player_command.return_value = gait(**{key: 60})
            with self.assertRaisesRegex(TestFailure, key) as failure:
                town.inn_model(ctx, rows, first)
            self.assertEqual(failure.exception.verdict, "FAIL")

    def test_actor_replacement_and_crash_are_not_retried_as_a_slow_model(self):
        ctx = offline()
        first = dict(form=population.ORGNAR, base=1, mode="copy", subject=2, registration=31, position=[1, 2, 3],
                     graph_tick=2, sit=0, model=True, dead=False, root=[1, 2, 3], ready=True)
        ctx.player_command.side_effect = [dict(actors=[]), dict(actors=[dict(first, registration=32)])]
        with self.assertRaisesRegex(TestFailure, "registration changed"):
            town.census(ctx, "still playing", lambda host, guest: [], first=first)
        self.assertEqual(ctx.player_command.call_count, 2)
        ctx.player_command.side_effect = GameCrash("crashed")
        with self.assertRaises(GameCrash):
            town.census(ctx, "still playing", lambda host, guest: [], first=first)
