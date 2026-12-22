"""Replay actor, follower and population observations through the scenario checks."""
from contextlib import nullcontext
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, call, patch

from .actions.actors import ActorsActions, host_npc, wait_copy
from .actions.combat import CombatActions
from .actions.input import InputActions
from .checks import Missing, actors, counter, followers, npcs, population
from .common import FIREBOLT, MENU_ACCEPT_KEY, WAIT_KEY
from .errors import GameCrash, Inconclusive, TestFailure
from .evidence import check
from .actions import inn_visit, lucan_counter, native_followers, riverwood_wolf, stored_package
from .actions import followers as story
from .actions import population as town
from .scenarios.combat import enchanted_npc_pools_match_owner as onmund, party_aggro_host_first as aggro
from .scenarios.movement import copy_unloads_with_stored_package as package, npc_counter_copy_falls_back_in as lucan
from .scenarios.movement import npc_copies
from .scenarios.world import host_ahead_npcs_reach_guest as wolf
from .test_live_oracles import wait
from .test_native_evidence import actor as resident


def offline():
    return Mock(wait_for=wait, failure=TestFailure, cleanup_errors=[])


class SpawnStaging(unittest.TestCase):
    def test_a_staged_npc_is_compared_before_it_goes_unless_the_run_already_failed(self):
        for error in (None, TestFailure("missed"), GameCrash("gone")):
            ctx = offline()
            ctx.spawn_host_npc.return_value = (11, 2, 12)
            with self.assertRaises(type(error)) if error else nullcontext():
                with host_npc(ctx, "A2C8E", restrained=True) as forms:
                    self.assertEqual(forms, (11, 2, 12))
                    if error:
                        raise error
            self.assertEqual(ctx.remove_host_npc.call_args_list, [] if error else [call(11)])
            self.assertEqual([c.args[1] for c in ctx.console_on.call_args_list],
                             ["0000000B.disable", "0000000B.markfordelete"] if error else [])

    def test_a_base_given_as_a_number_is_placed_by_its_hex_form_id(self):
        # dragon-soul-reaches-party: ENC_DRAGON = 0x1CA03 went to the console as 117251, "Item '117251' not found".
        from .actions import actors as staging
        for base in (0x1CA03, "0001CA03"):
            ctx = Mock()
            with patch.object(staging, "host_actors", return_value={}), \
                 patch.object(staging, "sample"):
                ctx.wait_for.return_value = 0xFF000900
                staging.spawn_actor(ctx, base)
            ctx.console_on.assert_called_once_with("", "player.placeatme 0001CA03 1")

    def test_a_spawn_stays_restrained_until_its_copy_is_on_the_stage(self):
        from .actions import actors as staging
        for restrained, after in ((True, []), (False, [call.console_on("", "FF000830.setrestrained 0")])):
            ctx = offline()
            ctx.host_npc_state.side_effect = [dict(position=[-400.0, -70.0, 0.0]), dict(position=[0.0, 0.0, 0.0])]
            with patch.object(staging, "spawn_actor", return_value=0xFF000830), \
                 patch.object(staging, "spawn_session", return_value=7), \
                 patch.object(staging, "copy_on_stage", side_effect=lambda *args: ctx.copy_seen() and 0xFF000DB0):
                spawned = ActorsActions.spawn_host_npc(ctx, 0x23AB7, restrained=restrained, goal=[0.0, 0.0, 0.0])
            self.assertEqual(spawned, (0xFF000830, 7, 0xFF000DB0))
            steps = [c for c in ctx.mock_calls if c[0] in ("console_on", "place", "copy_seen")]
            self.assertEqual(steps, [call.console_on("", "FF000830.setrestrained 1"),
                                     call.place("", "FF000830", [0.0, 0.0, 0.0], [-400.0, -70.0, 0.0]),
                                     call.copy_seen(), *after])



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

    def test_stacks_must_hold_each_wanted_set_exactly(self):
        self.assertEqual(actors.stacks_exactly([[22, 142, 61], [142]], [142, 22, 61], [142]), [])
        self.assertEqual(actors.stacks_exactly([[142, 22], [142]], [142, 22, 61], [142]),
                         ["no stack has exactly [22, 61, 142] (stacks [[22, 142], [142]])"])
        for malformed in (None, [None], [["22"]]):
            with self.assertRaises(Missing):
                actors.stacks_exactly(malformed, [142])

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

    def test_a_turn_reader_is_our_held_reader_of_an_action_or_movement_set(self):
        copy = 0xFF000DBC
        process = dict(live=True, kind=3, stage="pending", owner=copy, owner_gone=False, callback_held=None)
        held = dict(live=True, kind=3, stage="pending", owner=0, copy=copy, reader=2, owner_gone=False,
                    callback_held=True)
        self.assertEqual(actors.turn_readers([process], copy), [], "a process-only load is no turn reader")
        self.assertEqual(actors.turn_readers([process, held], copy), [2])
        self.assertEqual(actors.turn_readers([dict(held, kind=47, reader=5)], copy), [5])
        self.assertEqual(actors.turn_readers([dict(held, kind=4)], copy), [], "an instant set is another check's")
        self.assertEqual(actors.turn_readers([dict(held, callback_held=False)], copy), [])
        self.assertEqual(actors.turn_readers([dict(held, owner_gone=True)], copy), [])
        self.assertEqual(actors.turn_readers([dict(held, copy=copy + 1)], copy), [])

    def test_the_same_turn_reader_keeps_its_lock_and_callback_through_deletion(self):
        copy = 0xFF000DBC
        held = dict(live=True, kind=3, stage="pending", owner=0, copy=copy, reader=2, owner_gone=False,
                    callback_held=True)
        row = dict(before=[2], copy=copy)
        self.assertEqual(actors.retained_readers(dict(row, after=[held])), [])
        self.assertEqual(actors.retained_readers(dict(row, after=[dict(held, kind=47)])), [])
        self.assertIn("lost its queued turn reader 2", actors.retained_readers(dict(row, after=[]))[0])
        self.assertIn("lost its queued turn reader 2",
                      actors.retained_readers(dict(row, after=[dict(held, reader=3)]))[0], "another reader")
        self.assertIn("lost its queued turn reader 2",
                      actors.retained_readers(dict(row, after=[dict(held, live=False)]))[0], "cancelled")
        process = dict(live=True, kind=3, stage="pending", owner=copy, owner_gone=True, callback_held=None)
        self.assertIn("lost its queued turn reader 2", actors.retained_readers(dict(row, after=[process]))[0])
        for broken in (dict(owner_gone=True), dict(callback_held=False), dict(callback_held=None)):
            self.assertIn("lost its lock or callback",
                          actors.retained_readers(dict(row, after=[dict(held, **broken)]))[0], broken)

    def test_a_turn_still_queued_in_either_set_is_not_finished(self):
        copy = 0xFF000DBC
        held = dict(live=True, kind=3, stage="pending", copy=copy, reader=2, owner_gone=True, callback_held=False)
        self.assertEqual(actors.turn_finished([], copy), [])
        self.assertEqual(len(actors.turn_finished([held], copy)), 1)
        self.assertEqual(len(actors.turn_finished([dict(held, kind=47)], copy)), 1)
        self.assertEqual(actors.turn_finished([dict(held, live=False)], copy), [])
        self.assertEqual(actors.turn_finished([dict(held, kind=4)], copy), [])

    def test_onmunds_enchantment_uses_the_matching_poll_for_judgment_and_reporting(self):
        ctx = offline()
        ctx.spawn_host_npc.return_value = (50, 100, 51)
        ctx.actor_state.return_value = dict(mod=dict(fade_state=0))
        ctx.check_desync.return_value = []
        pool = dict(index=25, permanent=110, temporary=30)
        rpc = ctx.game.return_value.rpc
        rpc.side_effect = [dict(ok=True, pools=[dict(index=24), p]) for p in
                           (pool, pool, dict(pool, temporary=60), pool, dict(pool, temporary=30.5))]
        onmund.run(ctx)
        self.assertEqual(rpc.call_count, 5)
        ctx.remove_host_npc.assert_called_once_with(50)
        self.assertEqual(len(actors.magicka(dict(host=pool, guest=dict(pool, permanent=111, temporary=60)))), 2)
        with self.assertRaises(Missing):
            actors.magicka(dict(host=pool, guest=dict(pool, permanent=None)))


class PartyAggro(unittest.TestCase):
    """The whole scenario on two games that number their actors differently."""
    WOLF, GUEST = {"": 11, "client": 12}, {"": 71, "client": 0x14}
    HOST = {"": 0x14, "client": 91}

    def play(self, **fault):
        """`fault` changes one thing the games show. Nothing of the scenario or its actions is replaced."""
        ctx = offline()
        ctx.hit_lands = CombatActions.hit_lands.__get__(ctx)
        state = SimpleNamespace(hurt={}, health=5000, frames=0, bolts=[], console=[], menu={}, cell={"": 7, "client": 7},
                                chat={"": [], "client": []}, hud={"": [], "client": []})
        self.state = state

        def target():
            if fault.get("keeps_first"):
                return next(iter(state.hurt), None)
            return max(state.hurt, key=state.hurt.get, default=None)

        def form(who, game):
            return (self.HOST if who == "host" else self.GUEST)[game]

        def live(game, who, rate):
            fighting = bool(state.hurt) or fault.get("never_ends", False)
            if fault.get("only_its_target") and who != "wolf":
                fighting = fighting and target() == who
            if fault.get("copy_disagrees") and who != "wolf" and who not in state.hurt and form(who, game) != 0x14:
                fighting = not fighting
            if rate is None:  # 38460: a player's combat rate only while its own flag says it fights
                rate = fault.get("player_rate", 1.75) if fighting else 5.0
            return dict(player=who != "wolf", ai_state=dict(in_combat=fighting), values=dict(stamina_regen=dict(rate=rate)))

        def world(game):
            rows = {str(form(who, game)): live(game, who, None) for who in ("host", "guest")}
            wolf = live(game, "wolf", 3.5875)
            after = target()
            shown = fault.get("guest_shows", after) if game else after
            wolf["ai" if not game else "ai_state"] = dict(wolf["ai_state"], combat_target=after and form(shown, game))
            rows[str(self.WOLF[game])] = wolf
            if game and fault.get("guest_unreadable"):
                rows["20"].pop("ai_state")
            return rows

        def reader(game):
            def read_status(**_):
                state.frames += 100
                menus = ["HUD Menu"] + (["Sleep/Wait Menu"] if game in state.menu else [])
                return dict(world=world(game), actors={"game": game}, frames=dict(frames=state.frames),
                            session=dict(world_ready=True), player_id=1, player=dict(has_3d=True), menus=menus,
                            kill_camera=False)
            return Mock(read_status=read_status)

        def tap(game, key, *_):
            # 40443 near the wolf: the owner answers 37534 for every player, a copy only for a player its fight lists.
            if key == WAIT_KEY:
                listed = live(game, "guest" if game else "host", None)["ai_state"]["in_combat"]
                if state.hurt and (listed if game else not fault.get("menu_opens")):
                    state.hud[game].append("You cannot wait when enemies are nearby.")
                else:
                    state.menu[game] = 1
            elif key == MENU_ACCEPT_KEY and state.menu.pop(game, None) and state.hurt and not fault.get("lets_wait"):
                state.chat[game].append("You cannot wait while the party is in combat.")

        def travel(game, line):
            if state.hurt and not fault.get("lets_travel"):
                for chat in state.chat.values():
                    chat.append("Host is in combat. The party cannot fast travel.")
            else:
                state.cell[game] = 9

        def cast(game, wolf, spell):
            self.assertEqual((wolf, spell), (self.WOLF[game], FIREBOLT))
            who = "guest" if game else "host"
            state.bolts.append(who)
            state.health -= 25
            state.hurt[who] = state.hurt.get(who, 0) + 25

        def console(game, line):
            state.console.append((game, line))
            if line.endswith(".stopcombat"):
                state.hurt = {}
            if line.startswith("fasttravel "):
                travel(game, line)

        games = {game: reader(game) for game in ("", "client")}
        ctx.game = games.__getitem__
        ctx.host_world = lambda npc: world("")[str(npc)]
        ctx.other_player = lambda actors: 91 if actors["game"] else 71
        ctx.client_on_host.return_value = 71
        ctx.host_npc_health = lambda npc: state.health
        ctx.spawn_host_npc.return_value = (11, 2, 12)
        ctx.check_desync.return_value = []
        ctx.cast_spell, ctx.console_on, ctx.tap_key = cast, console, tap
        ctx.remove_host_npc = lambda npc: console("", f"{npc:08X}.markfordelete")
        ctx.crime_command = lambda game, command, **_: dict(level=fault.get("detected", -7))
        ctx.game_state = lambda game: dict(wait_hours=state.menu[game]) if game in state.menu else dict(time={})
        ctx.player_command = lambda game, command: dict(messages=state.hud[game][-32:], shown=len(state.hud[game]))
        ctx.shared_wait_menu = lambda game: game in state.menu
        ctx.system_chat = state.chat.__getitem__
        ctx.player_cell = state.cell.__getitem__
        aggro.run(ctx)

    def test_the_stronger_attacker_holds_the_wolf_both_ways_while_both_players_fight(self):
        self.play()
        self.assertEqual(self.state.bolts, ["host"] + ["guest"] * 5 + ["host"] * 4)
        self.assertEqual(self.state.console.count(("", "0000000B.markfordelete")), 2)
        for game in ("", "client"):
            self.assertEqual(self.state.console.count((game, "tgm")), 4)

    def test_each_wrong_fight_is_named_and_the_wolf_is_still_removed(self):
        for fault, error, reason in (
                (dict(only_its_target=True, detected=58), TestFailure, "detects the guest .level 58. but the guest is"),
                (dict(copy_disagrees=True), TestFailure, "the guest's copy disagrees with its owner"),
                (dict(menu_opens=True), TestFailure, "did not refuse the wait for the NPC's owner"),
                (dict(only_its_target=True, lets_wait=True), TestFailure, "party refuses the wait"),
                (dict(lets_travel=True), TestFailure, "both games refuse the guest's fast travel"),
                (dict(only_its_target=True), TestFailure, "both players are in the fight"),
                (dict(guest_unreadable=True), Inconclusive, "guest in combat unreadable"),
                (dict(guest_shows="guest"), TestFailure, "guest target"),
                (dict(keeps_first=True), TestFailure, "goes for the guest"),
                (dict(player_rate=5), TestFailure, "stamina"),
                (dict(never_ends=True), TestFailure, "out of the fight")):
            with self.subTest(fault=fault):
                with self.assertRaisesRegex(error, reason):
                    self.play(**fault)
                self.assertEqual(self.state.console[-3:], [("", "0000000B.markfordelete"), ("", "tgm"), ("client", "tgm")])


class FollowerEvidence(unittest.TestCase):
    def test_a_moving_info_row_cannot_confirm_the_wrong_response_to_a_reused_topic(self):
        ctx = offline()
        options = [dict(topic=7, info=8), dict(topic=7, info=9)]
        offered = dict(menu=True, speaker=42, speaker_talking=False, options=options,
                       swf=dict(state=1, allow_progress=1, cursor=7, cursor_index=0))
        ctx.dialogue.side_effect = [offered] + [dict(offered, options=options[::-1])] * 10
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
        first = dict(status=status, actors=[actor, dict(actor, subject=51, mode="copy")])
        self.assertEqual(followers.idle(first), [])
        restarted = dict(first, status=dict(status, restarts=11))
        with self.assertRaisesRegex(TestFailure, "restarts"):
            check(ctx, "idle beside the guest", restarted, lambda row: followers.idle(row, first))
        ctx.observe.assert_called_once()
        self.assertEqual(ctx.observe.call_args.kwargs["row"], restarted)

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
        story.record_drift(ctx, [0, 0, 0], dict(host=[30, 40, 90], guest=[0, 0, 100]), peak)  # a 50-unit nudge
        with self.assertRaisesRegex(TestFailure, "host.*guest"):
            story.record_drift(ctx, [0, 0, 0], dict(host=[51, 0, 0], guest=[0, 52, 0]), peak)
        with self.assertRaisesRegex(TestFailure, "guest"):
            story.record_drift(ctx, [0, 0, 0], dict(host=None, guest=[52, 0, 0]), dict(host=0, guest=0))
        self.assertTrue(followers.landed([40, 0, 0], [0, 0, 0]))
        self.assertFalse(followers.landed([39, 0, 80], [0, 0, 0]))


class PopulationEvidence(unittest.TestCase):
    def test_population_needs_a_live_interval_in_the_same_world(self):
        first = dict(player_id=2, world=7, heartbeat_ms=5, frames=7, frame_ms=5, wire=100)
        last = dict(first, heartbeat_ms=55, frames=20, frame_ms=60)
        self.assertFalse(population.interval_problems(first, last))
        self.assertTrue(population.interval_problems(first, dict(last, world=8)))
        for wrong in (dict(last, frame_ms=5), dict(last, frames=None), dict(last, wire=99)):
            with self.assertRaises(Missing):
                population.interval_problems(first, wrong)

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
        first = inn_visit.inn_model(ctx, rows)
        self.assertEqual(first, 42)
        inn_visit.inn_model(ctx, rows, first)
        for key in ("model", "registration"):
            ctx.player_command.return_value = gait(**{key: None})
            with self.assertRaises(Inconclusive):
                inn_visit.inn_model(ctx, rows, first)
            ctx.player_command.return_value = gait(**{key: 60})
            with self.assertRaisesRegex(TestFailure, key) as failure:
                inn_visit.inn_model(ctx, rows, first)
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

    def test_every_placed_npc_needs_its_one_copy_and_leveled_bases_are_left_to_their_names(self):
        owner = dict(form=100, base=7, mode="local", subject=100, model=True, root=[0, 0, 0], dead=False, position=[0, 0, 0])
        copy = dict(owner, mode="copy", ready=True, registration=3)
        leveled = dict(owner, form=101, subject=101, base=0xFF000001)
        self.assertFalse(population.placed_npcs([owner, leveled], [copy]))
        for wrong in ([], [dict(copy, ready=False)], [dict(copy, form=102)], [copy, dict(owner, form=103, subject=0)]):
            with self.subTest(wrong=wrong):
                self.assertTrue(population.placed_npcs([owner], wrong))
        with self.assertRaisesRegex(Missing, "no placed NPC"):
            population.placed_npcs([leveled], [])


def actor(number, name="Wolf", *, role="own", level=2, leveled=True, shown=True, sit=0, at=(0, 0, 0)):
    return dict(role=role, player=False, mod=dict(session_id=number), state=dict(sit_sleep=sit),
                identity=dict(name=name, level=level, race=19, temporary_base=leveled),
                placement=dict(has_3d=shown, position=list(at)))


def world(**actors):
    player = dict(role="own", player=True, mod=dict(session_id=1), placement=dict(has_3d=True, position=[0, 0, 0]))
    return {"20": player, **{form[1:]: row for form, row in actors.items()}}


class NpcEvidence(unittest.TestCase):
    def test_wildlife_needs_distinct_host_actors_and_matching_copies(self):
        host = world(_50=actor(7), _51=actor(8))
        guest = world(_90=actor(7, role="copy"), _91=actor(8, role="copy"))
        self.assertFalse(npcs.same_npcs(dict(host=host, guest=guest)))
        guest["90"]["identity"].update(name="Fox", race=20)
        del guest["91"]
        self.assertEqual(len(npcs.same_npcs(dict(host=host, guest=guest))), 3)
        for invalid in (-1, 7):
            with self.subTest(invalid=invalid), self.assertRaises(Missing):
                host["51"]["mod"]["session_id"] = invalid
                npcs.same_npcs(dict(host=host, guest=world(_90=actor(7, role="copy"))))

    def test_every_npc_has_one_copy_with_the_hosts_name_level_and_race(self):
        host = world(_50=actor(7), _51=actor(8, "Embry", leveled=False))
        embry = actor(8, "Embry", role="copy")
        self.assertFalse(npcs.same_npcs(dict(host=host, guest=world(_90=actor(7, role="copy"), _51=embry))))
        for wrong, reason in ((dict(_90=actor(7, "Fox", role="copy")), "'Fox'"),
                              (dict(_90=actor(7, "wolf", role="copy")), "name"),
                              (dict(_90=actor(7, role="copy", shown=False)), "no model"),
                              (dict(_90=actor(7, role="copy", level=9)), "level"), ({}, "0 guest copies"),
                              (dict(_90=actor(7, role="copy"), _91=actor(7, role="copy")), "2 guest copies")):
            with self.subTest(reason=reason):
                self.assertIn(reason, " ".join(npcs.same_npcs(dict(host=host, guest=world(_51=embry, **wrong)))))
        for gap in (dict(host={}, guest=host), dict(host=host, guest={}),
                    dict(host=world(_51=actor(8, leveled=False)), guest=world(_51=embry))):
            with self.assertRaises(Missing):
                npcs.same_npcs(gap)

    def test_a_standing_copy_of_a_seated_npc_fails_but_a_standing_host_proves_nothing(self):
        host = world(_50=actor(7, sit=3))
        self.assertFalse(npcs.seated(dict(host=host, guest=world(_50=actor(7, role="copy", sit=3))), 50))
        for guest in (world(_50=actor(7, role="copy")), world(_50=actor(7, role="own", sit=3)), world()):
            self.assertTrue(npcs.seated(dict(host=host, guest=guest), 50))
        for row in (dict(host=world(_50=actor(7)), guest=host), dict(host=host, guest={}), dict(host=world(), guest=host)):
            with self.assertRaises(Missing):
                npcs.seated(row, 50)

    def test_only_a_copy_seen_moving_in_furniture_can_shake(self):
        steady = dict(copy=True, frames=1200, furniture=40, furniture_path=30.0, place=dict(reversals=10),
                      furniture_reversals=10, most_reversals_60=10, furniture_backtrack=10.0, most_backtrack_60=10.0)
        names = {50: "Embry", 51: "Hod"}
        self.assertFalse(npcs.steady_in_furniture({"50": steady}, names, 1200))
        self.assertIn("Hod", npcs.steady_in_furniture(
            {"50": steady, "51": dict(steady, furniture=90, place=dict(reversals=55), furniture_reversals=55,
                                      furniture_backtrack=40.0)}, names, 1200)[0])
        for idle in ({}, dict(steady, furniture=0), dict(steady, furniture_path=0.0), dict(steady, copy=False),
                     dict(steady, frames=500), dict(steady, place={}), dict(steady, furniture_reversals=None),
                     dict(steady, most_reversals_60=None), dict(steady, most_backtrack_60=None)):
            with self.subTest(idle=idle), self.assertRaises(Missing):
                npcs.steady_in_furniture({"50": idle} if idle else {}, names, 1200)

    def test_shaking_is_how_far_a_copy_steps_back_not_how_often(self):
        # chair-both-evidence 20261221-010420: 22 sub-unit turns (2.9 units in 60 frames) are not seen; a one-frame
        # pop of 47 units and back with only 2 turns is; the old shake, 29 turns of about a unit, still fails.
        watched = dict(copy=True, frames=1202, furniture=111, furniture_path=30.0, place=dict(reversals=30),
                       furniture_reversals=3, most_reversals_60=4, furniture_backtrack=0.9, most_backtrack_60=1.2)
        names = {50: "Embry", 51: "Hod"}
        self.assertFalse(npcs.steady_in_furniture({"50": watched}, names, 1200))
        wiggle = dict(watched, furniture_reversals=13, most_reversals_60=22, furniture_backtrack=3.4, most_backtrack_60=2.9)
        self.assertFalse(npcs.steady_in_furniture({"50": wiggle}, names, 1200))
        pop = dict(watched, furniture_reversals=2, most_reversals_60=2, furniture_backtrack=47.3, most_backtrack_60=47.3)
        problems = npcs.steady_in_furniture({"50": pop}, names, 1200)
        self.assertIn("47.3 units in furniture (2 turns)", problems[0])
        self.assertIn("in 60 frames", problems[1])
        shake = dict(watched, place=dict(reversals=50), furniture_reversals=0, most_reversals_60=29,
                     furniture_backtrack=0.0, most_backtrack_60=31.0)
        self.assertIn("31.0 units in 60 frames (29 turns)", npcs.steady_in_furniture({"50": shake}, names, 1200)[0])
        problems = npcs.steady_in_furniture({"50": pop, "51": dict(watched, most_backtrack_60=None)}, names, 1200)
        self.assertIn("most_backtrack_60", problems[-1])

    def test_a_released_npc_needs_a_package_of_its_own(self):
        self.assertFalse(npcs.chose_package(6, 27))
        for kind in (-1, 27):
            self.assertTrue(npcs.chose_package(kind, 27))
        with self.assertRaises(Missing):
            npcs.chose_package(None, 27)

    def test_the_hosts_wolf_starts_unseen_and_then_needs_one_drawn_copy(self):
        host = world(_50=actor(7, at=(300, 0, 0)), _51=actor(8, at=(90, 0, 0)), _52=actor(9, at=(9000, 0, 0)), _53=actor(10, "Elk"))
        found = npcs.unseen_by_guest(dict(host=host, guest=world(_80=actor(8, role="copy"))), "Wolf")
        self.assertEqual(found, [dict(form=50, subject=7)])
        self.assertEqual(len(npcs.unseen_by_guest(dict(host=host, guest=world(_80=actor(8, role="copy", shown=False))), "Wolf")), 2)
        shown = world(_80=actor(7, role="copy"))
        self.assertFalse(npcs.shown_to_guest(dict(host=host, guest=shown), found[0]))
        for guest in (world(), world(_80=actor(7, role="copy", shown=False))):
            self.assertTrue(npcs.shown_to_guest(dict(host=host, guest=guest), found[0]))
        with self.assertRaises(Missing):
            npcs.shown_to_guest(dict(host=world(), guest=shown), found[0])
        with self.assertRaises(Missing):
            npcs.unseen_by_guest(dict(host=host, guest={}), "Wolf")


def inn_games(case):
    """A guest whose solo inn returns after the visit. Every population reading plays 5.2 seconds more."""
    ctx = offline()
    state = SimpleNamespace(joined=False, left=False, x=0, tick=0, package=27, retired=True, calls=[], embry={},
                            film=dict(copy=True, frames=1200, furniture=111, furniture_path=30.0, place=dict(reversals=12),
                                      furniture_reversals=3, most_reversals_60=4, furniture_backtrack=0.9,
                                      most_backtrack_60=1.2))
    keeper = dict(form=population.ORGNAR, base=5, mode="local", subject=40, model=True, dead=False, ready=False,
                  registration=0, sit=0, yaw=0.0, handle=3)
    bird = dict(keeper, form=0xFF000001, base=population.CHICKEN, subject=41, handle=8)
    person = dict(keeper, base=7, mode="copy", ready=True, registration=9, handle=4,
                  **dict.fromkeys(("looks", "outfit", "hands", "state", "process"), True))

    def copied(row):
        return dict(row, mode="copy", ready=True, registration=12)

    def rows(who):
        mine = [dict(keeper, subject=0), dict(bird, form=0xFF000007, subject=0, handle=6)]
        if who == "guest" and (state.left or not state.joined):
            people = mine
        elif not state.joined:
            people = [keeper]
        else:
            other = dict(person, form=0xFF000020, subject=(1 << 32) | (2 if who == "host" else 1))
            people = [keeper, bird, other] if who == "host" else [copied(keeper), copied(bird), other]
            if state.embry:
                resident = dict(keeper, form=inn_visit.EMBRY, base=0x3550B, subject=7, handle=5, sit=state.embry[who])
                people.append(resident if who == "host" else copied(resident))
        return [dict(a, graph_tick=state.tick, position=[state.x, 0, 0], root=[state.x, 0, 0]) for a in people]

    def command(who, request):
        kind = request["cmd"]
        if kind == "population":
            state.tick += 5200 if who == "host" else 0
            return dict(actors=rows(who), frames=state.tick, frame_ms=state.tick)
        if kind == "gait":
            return dict(actors={str(population.ORGNAR): dict(registration=12, model=87)})
        if kind == "retirement":
            state.calls.append((who, request["forms"]))
            return dict(remaining=[] if state.retired else [dict(form=1)], frames=500, left_frame=400,
                        collected_frame=401, first_copy=0xFF000030)
        if kind == "status":
            on = state.joined and not (state.left and who == "guest")
            return dict(player_id=(1 if who == "host" else 2) if on else 0, player=dict(has_3d=True),
                        boot=dict(command=f"coc {inn_visit.INN}"), line=dict(online=on, sent=0), heartbeat_ms=state.tick,
                        session=dict(state="ready" if on else "disconnected" if state.left else "idle", active=on, world_ready=True, world=5))
        state.left |= kind == "disconnect"
        state.calls.append((who, kind))
        if kind == "jitter":
            return dict(frames=1200, actors={str(inn_visit.EMBRY): state.film})
        return dict(ok=True)

    def console(who, line):
        state.calls.append((who, line))
        if ".setpos x" in line:
            state.x = int(line.split()[-1])

    def join(_):
        state.joined = True

    ctx.player_command, ctx.console_on = command, console
    ctx.actor_on.side_effect = lambda who, form: dict(mod=dict(package_type=6 if state.left else state.package))
    ctx.session_port.return_value = 10
    clock = iter(range(0, 100000, 6))
    for item in (patch.object(inn_visit.pickup, "connect", join), patch.object(town, "log"),
                 patch.object(town, "player_loaded", lambda status: status["player"]["has_3d"]),
                 patch.object(town, "monotonic", lambda: next(clock)), patch.object(inn_visit, "monotonic", lambda: 0)):
        item.start()
        case.addCleanup(item.stop)
    return ctx, state


class NpcStories(unittest.TestCase):
    def test_embrys_copy_is_checked_when_his_owner_sits_during_the_visit(self):
        def visit(states, guest_sit):
            ctx = offline()
            inn = inn_visit.Visit(ctx)
            form = inn_visit.EMBRY
            readings = iter(states)
            observed = []
            seat = states[0]

            def census(*args, **kwargs):
                nonlocal seat
                seat = next(readings)
                observed.append(seat)
                return dict(host=dict(actors=[dict(form=form, sit=seat)]))

            def worlds(*, live):
                owner, copy = world(), world()
                owner[str(form)] = actor(7, sit=seat)
                copy[str(form)] = actor(7, role="copy", sit=guest_sit)
                return owner, copy

            ctx.worlds.side_effect = worlds
            with (patch.object(town, "census", census), patch.object(town, "sample_interval"),
                  patch.object(inn_visit, "through_door"), patch.object(inn, "expect_same_names_levels_and_races")):
                npc_copies.guest_leads_through_the_door_and_back(inn)
            self.assertEqual(observed, states)
            ctx.worlds.assert_called_once_with(live=True)

        visit([3, 3, 3, 3], 3)
        visit([2, 2, 3, 3], 3)
        with self.assertRaises(Inconclusive):
            visit([2, 2, 2, 2], 2)
        with self.assertRaisesRegex(TestFailure, "sit state"):
            visit([2, 3, 3, 3], 0)
        with self.assertRaisesRegex(TestFailure, "sit state"):
            visit([3, 0, 0, 0], 2)

    def test_the_guest_follows_after_the_host_alone_has_the_wolf_and_both_turn_mortal(self):
        ctx = offline()
        host = world(_50=actor(7))
        together = (host, world(_80=actor(7, role="copy")))
        ctx.worlds.side_effect = [(host, world()), together, together, together]
        with (patch.object(riverwood_wolf.expectations, "agreement") as agreement, patch.object(riverwood_wolf, "log"),
              patch.object(riverwood_wolf, "monotonic", side_effect=[0, 4.9, 5.0])):
            wolf.run(ctx)
            self.assertEqual(agreement.call_args_list, [call(ctx, "wolf")] * 2)
        ctx.name_handle.assert_called_once_with("wolf", {"host": 50, "guest": 80})
        self.assertEqual(ctx.console_on.call_args_list[0], call("", "player.setpos z 3000"))
        self.assertEqual([c.args[0] for c in ctx.console_on.call_args_list], [""] * 3 + ["client"] * 6)
        self.assertEqual(ctx.god_mode.call_args_list[-2:], [call("", False), call("client", False)])
        ctx.unstage.assert_called_once()

    def test_a_wolf_the_guest_already_sees_is_no_evidence(self):
        ctx = offline()
        ctx.worlds.return_value = (world(_50=actor(7)), world(_80=actor(7, role="copy")))
        with self.assertRaises(Inconclusive):
            wolf.run(ctx)
        self.assertEqual(ctx.console_on.call_count, 3)
        ctx.unstage.assert_called_once()

    def package_story(self, *, talks=True, ends_after_join=False, copy=(), runtime=(), let_go=True, forgotten=True):
        """The host's talk lasts while both animals are frozen. A join gives the guest what the host has at that moment."""
        ctx = offline()
        frozen, both = set(), {stored_package.RABBIT, stored_package.OTHER_RABBIT}
        state = SimpleNamespace(talking=False, guest={}, held=False)

        def pair(on):
            return dict(persistent=False, extra_package=on, extra_package_data=on)

        def freeze(who, npc, on=True):
            (frozen.add if on else frozen.discard)(npc)

        def console(who, line):
            state.talking = state.talking or talks and "StartConversation" in line

        def join():
            state.guest = dict(pair(state.talking and frozen == both), **dict(runtime))
            state.talking = state.talking and not ends_after_join

        def row(who, form):
            state.talking = state.talking and frozen == both
            if who == "host":
                return dict(mod=dict(runtime=pair(state.talking)))
            held = dict(state.guest, persistent=state.held or state.guest["persistent"])
            return dict(dict(role="copy", mod=dict(process_me=True, runtime=held)), **dict(copy))

        def command(who, request):
            if request["cmd"] in ("promote_reference", "demote_reference"):
                state.held = request["cmd"] == "promote_reference"
            return dict(ok=True, let_go=let_go)

        ctx.freeze, ctx.console_on.side_effect, ctx.rejoin_client.side_effect = freeze, console, join
        ctx.actor_on.side_effect, ctx.player_command.side_effect = row, command
        ctx.actor_place.side_effect = lambda who, form: dict(persistent=state.held, copy=True, cell_attached=False)
        ctx.game.return_value.rpc.return_value = dict(ok=True)
        ctx.in_memory.return_value = not forgotten
        self.frozen = frozen
        return ctx

    def test_a_guest_joins_during_the_talk_and_its_game_forgets_the_copy_the_alias_let_go(self):
        ctx = self.package_story()
        package.run(ctx)
        ctx.in_memory.assert_called_with("guest", stored_package.RABBIT)
        self.assertFalse(self.frozen or ctx.cleanup_errors)
        self.assertEqual([c.args[0] for c in ctx.both_go.call_args_list], [stored_package.OUTDOOR_CELL, stored_package.HOME_CELL])

    def test_half_the_pair_on_the_guest_is_a_failure_and_the_party_still_goes_home(self):
        ctx = self.package_story(runtime=dict(extra_package=False))
        with self.assertRaisesRegex(TestFailure, "extra_package False") as failure:
            package.run(ctx)
        self.assertNotIsInstance(failure.exception, Inconclusive)
        self.assertEqual(ctx.player_command.call_args.args[1]["cmd"], "demote_reference")
        self.assertEqual(ctx.both_go.call_args, call(stored_package.HOME_CELL))
        self.assertFalse(ctx.cleanup_errors)

    def test_a_copy_that_proves_nothing_is_no_verdict(self):
        for changes, error in ((dict(talks=False), "host.*extra_package False"),
                             (dict(ends_after_join=True), "host.*extra_package False"),
                             (dict(runtime=dict(extra_package_data=False)), "extra_package_data False"),
                             (dict(runtime=dict(persistent=True)), "persistent True"),
                             (dict(copy=dict(role="local")), "role local"),
                             (dict(copy=dict(mod=dict(process_me=False, runtime=dict(persistent=False, extra_package_data=True)))),
                              "process_me False"),
                             (dict(let_go=False), "let_go"), (dict(forgotten=False), "in memory")):
            ctx = self.package_story(**changes)
            with self.subTest(changes=changes), self.assertRaisesRegex(Inconclusive, error):
                package.run(ctx)
            self.assertFalse(self.frozen)
            self.assertEqual(ctx.both_go.call_args, call(stored_package.HOME_CELL))
            self.assertEqual(ctx.rejoin_client.called, "talks" not in changes)

    def test_the_counter_films_compare_clips_coverage_and_the_second_crossing(self):
        def clips(game, at, *names):
            return dict(game=game, who="Lucan", kind="clips", time=at, clips=list(names),
                        detail={name: dict(local_time=0.0, duration=2.0, loaded=True, at_end=False) for name in names})

        arms, crossed = lucan_counter.CROSSES_ARMS, lucan_counter.ARMS_CROSSED
        film = [row for game in ("", "client") for row in (clips(game, 1.0, "Lean"), clips(game, 5.0, arms), clips(game, 9.0, crossed))]
        row = dict(games=["", "client"], entries=film)
        filmed = {"": {1: "Lucan"}, "client": {2: "Lucan"}}
        self.assertEqual(counter.crossings(film, "client", arms), [5.0])
        self.assertFalse(counter.latest_clips(row, [crossed]))
        self.assertTrue(counter.latest_clips(row, [arms]))
        self.assertFalse(counter.plays_clip(row, lucan_counter.COUNTER_IDLES))
        self.assertTrue(counter.plays_clip(dict(row, entries=film[:3]), lucan_counter.COUNTER_IDLES))
        self.assertFalse(counter.watched_through(row, 9.0))
        self.assertEqual(len(counter.watched_through(row, 9.5)), 2)
        self.assertFalse(counter.same_clips(film, filmed, 1.0))
        self.assertIn(arms, " ".join(counter.same_clips([*film[:4], film[5]], filmed, 1.0)))
        with self.assertRaisesRegex(Missing, "guest|client"):
            counter.same_clips(film[:3], filmed, 1.0)
        with self.assertRaises(Missing):
            counter.crossings([], "", arms)
        with self.assertRaises(Missing):
            counter.readable_heading(None)
        self.assertTrue(counter.graph_retired([dict(actor="1:2", on_stream=True)], dict(actor="1:2")))
        # The harness keeps the last row of a graph that no longer plays.
        self.assertFalse(counter.graph_retired([dict(actor="1:2", on_stream=False)], dict(actor="1:2")))
        with self.assertRaises(Missing):
            counter.graph_retired([dict(actor="1:2")], dict(actor="1:2"))
        self.assertFalse(counter.graph_retired([], dict(actor="1:2")))

    def counter_visit(self):
        ctx = offline()
        session = dict(world=3, port=4, request="joined")
        records = dict(player=1, characters=[dict(id=2, level=5, gold=7), dict(id=1), dict(id=9, level=2, gold=3)])
        ctx.player_command.side_effect = [dict(session=session), dict(level=2, gold=3), records, dict(ok=True),
                                          dict(session=session), dict(session=dict(session, world=5))]
        status = patch.object(lucan_counter.visit_exit, "wait_status")
        self.addCleanup(status.stop)
        return ctx, status.start()

    def test_lucans_party_goes_home_only_once_the_guest_is_back(self):
        ctx, status = self.counter_visit()
        owner = dict(role="owner", form=lucan_counter.LUCAN, actor="1:2", on_stream=True, last=10)
        copy = dict(owner, role="copy", form=77)
        ctx.graph_stream.side_effect = [dict(actors=[owner]), dict(actors=[copy])]
        status.side_effect = TestFailure("still leaving")
        with patch.object(lucan_counter.Lucan, "expect_at_counter_on_both_games"), self.assertRaisesRegex(TestFailure, "leaving"):
            lucan.run(ctx)
        self.assertEqual([c.args[0] for c in ctx.both_go.call_args_list], ["Lucan's shop"])

    def test_the_returning_guest_needs_a_new_copy_of_the_same_animation_even_if_its_old_form_is_reused(self):
        ctx, status = self.counter_visit()
        before = dict(role="owner", form=lucan_counter.LUCAN, actor="1:2", on_stream=True, last=10)
        owner = dict(before, last=40)
        old = dict(before, role="copy", form=77)
        reused = dict(old, actor="9:2", last=50)
        back = dict(old, form=90, last=35)

        def graphs(*pairs):
            return [dict(actors=rows) for rows in pairs]

        story = lucan_counter.Lucan(ctx)
        ctx.graph_stream.side_effect = graphs([before], [old], [old, reused], [reused], [owner], [reused])
        story.expect_copy_plays()
        self.assertEqual(story.copy, 77)
        story.guest_leaves()
        self.assertTrue(story.guest_away)
        with patch.object(lucan_counter, "AnimTrace") as film:
            film.return_value.__enter__.return_value = Mock(
                actors={"": {}}, entries=[dict(game="", kind="clips", clips=[lucan_counter.ARMS_CROSSED])])
            story.expect_arms_crossed_while_alone()
        story.guest_rejoins()
        ctx.joins_picking.assert_called_once_with("returns to Lucan's shop", "kept", key="0000000000000009")
        self.assertEqual(status.call_count, 2)
        ctx.graph_stream.side_effect = graphs([dict(owner, last=60)], [reused],
                                              [dict(owner, last=60)], [reused, dict(back, last=45)])
        story.expect_copy_plays()
        self.assertEqual(story.copy, 90)
        with self.assertRaisesRegex(TestFailure, "world"):
            story.guest_rejoins()

    def test_a_failed_arrival_stops_both_motion_films(self):
        ctx = offline()
        visit = inn_visit.Visit(ctx)
        with self.assertRaisesRegex(TestFailure, "door"), visit.nobody_streaks_on_arrival():
            raise TestFailure("door")
        self.assertEqual(ctx.player_command.call_args_list,
                         [call(who, {"cmd": "jitter", "stop": True}) for who in ("host", "guest")])
        ctx.expect_no_copy_races.assert_not_called()
        with visit.nobody_streaks_on_arrival():
            pass
        ctx.expect_no_copy_races.assert_called_once_with(seconds=4, frames=1)

    def test_the_inn_visit_leaves_once_with_its_temporary_copies_and_once_at_the_first_copy(self):
        visit = Mock()
        visit.nobody_streaks_on_arrival.return_value.__enter__ = Mock()
        visit.nobody_streaks_on_arrival.return_value.__exit__ = Mock(return_value=False)
        with patch.object(npc_copies, "riverwood_inn", return_value=visit):
            npc_copies.run(offline())
        story_order = [c[0] for c in visit.method_calls]
        self.assertEqual(visit.nobody_streaks_on_arrival.call_count, 2)
        self.assertLess(story_order.index("expect_no_copies_left"), story_order.index("guest_rejoins_and_leaves_at_once"))
        self.assertEqual(story_order[-1], "expect_first_copy_gone")

    def test_market_round_tracks_the_original_twenty_through_the_interior_and_releases_lucan(self):
        part, = npc_copies.ROUNDS
        self.assertEqual((part.name, part.fixture, part.cell), ("npc-copies-exterior", "loaded", "WhiterunOrigin"))

        def play(*, missing=False, loads=1, package=6):
            ctx, state = inn_games(self)
            command = ctx.player_command
            state.market = 0

            def market(who, request):
                if request["cmd"] != "population":
                    return command(who, request)
                state.market += who == "host"
                state.tick = state.market * 5200
                back = state.market >= 7
                rows = [resident(i, i, state.joined and who == "guest") for i in range(100, 120)]
                if back and missing:
                    rows[0] = resident(201, 201, who == "guest")
                if state.joined:
                    rows.append(resident(0xff000010, (1 << 32) | (2 if who == "host" else 1), True))
                return dict(actors=rows, cell_loads=loads if back else 0, frames=state.tick, frame_ms=state.tick)

            ctx.player_command = market
            ctx.actor_on.side_effect = [dict(role="copy"), dict(mod=dict(package_type=27)),
                                        *[dict(mod=dict(package_type=package))] * 3]
            with patch.object(town, "fresh") as fresh:
                part.run(ctx)
            fresh.assert_called_once_with(ctx, "WhiterunOrigin")
            self.assertEqual(state.market, 7)
            self.assertEqual(ctx.expect_no_copy_races.call_args_list, [call(seconds=4, frames=1)] * 2)
            self.assertEqual(ctx.disconnect_client.call_count, 2)
            ctx.actor_on.assert_called_with("guest", inn_visit.LUCAN)

        play()
        for change, reason in ((dict(missing=True), "only 19"), (dict(loads=0), "no interior load"),
                               (dict(package=27), "package type 27")):
            with self.subTest(change=change), self.assertRaisesRegex(TestFailure, reason) as failed:
                play(**change)
            self.assertEqual(failed.exception.verdict, "FAIL")

    def test_orgnar_is_followed_and_the_guest_gets_its_own_inn_back(self):
        ctx, state = inn_games(self)
        visit = inn_visit.riverwood_inn(ctx)
        npc_copies.guest_joins_the_inn(visit)
        self.assertEqual([c for c in state.calls if "setpos" in c[1]], [("host", "13486.setpos x 96")])
        visit.guest_leaves()
        visit.expect_guests_own_orgnar_and_chicken()
        visit.expect_orgnar_takes_up_his_day()
        visit.expect_no_copies_left()
        self.assertEqual(state.calls[-2:], [("host", [0xFF000020]), ("guest", [0xFF000001, 0xFF000020])])
        npc_copies.guest_rejoins_and_leaves_at_once(visit)
        ctx.start_session.assert_called_once_with("join 10", _game=ctx.guest, until="disconnected")

    def test_a_stuck_orgnar_or_an_uncollected_copy_fails_after_leaving(self):
        ctx, state = inn_games(self)
        visit = inn_visit.riverwood_inn(ctx)
        npc_copies.guest_joins_the_inn(visit)
        visit.guest_leaves()
        ctx.actor_on.side_effect = lambda who, form: dict(mod=dict(package_type=27))
        with self.assertRaisesRegex(TestFailure, "package type 27"):
            visit.expect_orgnar_takes_up_his_day()
        ctx.actor_on.side_effect = lambda who, form: {}
        with self.assertRaises(Inconclusive):
            visit.expect_orgnar_takes_up_his_day()
        state.retired = False
        with self.assertRaisesRegex(TestFailure, "host.*guest"):
            visit.expect_no_copies_left()
