"""Late-save fixtures retain the story's weather and actors while detecting new leftovers."""
import contextlib
import itertools
import json
from pathlib import Path
import re
import unittest
from unittest.mock import Mock, patch

from coop_harness import Session
from coop_harness.common import CLEAR_WEATHER
from coop_harness.errors import TestFailure


class LateBaseline(unittest.TestCase):
    def setUp(self):
        self.session = Session()
        self.addCleanup(self.session.close)

    def fixture(self):
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        self.time = dict(year=201, month=7, day=18, hour=19.5, scale=20, raw_days=16.8, days_passed=16.8)
        self.player = dict(placement=dict(position=[10, 20, 30], rotation=[0, 0, 1], cell=44),
                           equipment=[], values={key: 100 for key in
                                                 ('health', 'magicka', 'stamina', 'max_health',
                                                  'max_magicka', 'max_stamina')}, state={})
        self.home = dict(position=[10, 20, 30], heading=1, equipment=[], level=20, cell=44,
                         values=dict(health=100, magicka=100, stamina=100),
                         world=dict(weather=0x10A244, time=self.time), npcs=[0x1A67F], copies=[0x1A67F])
        functions = dict(calendar=Mock(return_value=self.time),
                         game_state=Mock(return_value=dict(online=True, level=20, death=dict(down=False),
                                                           weather=0x10A244, time=self.time)),
                         player_snapshot=Mock(return_value=self.player),
                         owned_npcs=Mock(return_value=[0x1A67F]),
                         remote_npcs=Mock(return_value={0x1A67F}),
                         copy_subjects=Mock(return_value={0x1A67F}),
                         shown_copy_subjects=Mock(return_value=[0x1A67F]),
                         actors_on=Mock(return_value={}), other_player=Mock(return_value=1),
                         load_home=Mock(return_value=self.home), player_cell=Mock(return_value=44),
                         dialogue=Mock(return_value={}), reset_player=Mock(), reset_world=Mock(),
                         console_on=Mock(), check_desync=Mock(return_value=[]),
                         carried_items=Mock(return_value={}), takes_input=Mock(return_value=True),
                         apply_session_inis=Mock(), clock_speed=Mock(return_value=1.0),
                         player_record=Mock(return_value=dict(magic=dict(left="0:0", right="0:0", shout="0:0"))),
                         sky=Mock(side_effect=lambda name, region=0: self.sky(functions, name)),
                         atomic_write=Mock(), log=Mock())
        for name, function in functions.items():
            target = 'coop_harness.fixtures.' + name if name in ('atomic_write', 'log') else None
            stack.enter_context(patch(target, function) if target else patch.object(self.session, name, function))
        return functions

    @staticmethod
    def sky(functions, name):
        """Each game's sky as game_state's weather: held as shown, no region (both under one sky)."""
        weather = functions['game_state'](name)['weather']
        return dict(weather=weather, override=weather, set=0, region=0, region_weather=0, last=0, pct=1.0, allowed=True)

    def test_saved_world_keeps_its_quest_weather_time_and_npcs(self):
        functions = self.fixture()
        with patch.object(self.session, 'local_player', return_value={}):
            self.session.save_home(cell_name=None)
        for call in functions['atomic_write'].call_args_list:
            home = json.loads(call.args[1])
            self.assertEqual(home['world']['weather'], 0x10A244)
            self.assertEqual(home['world']['time']['hour'], 19.5)
            self.assertEqual(home.get('npcs'), [0x1A67F])
            self.assertEqual(home.get('copies'), [0x1A67F])

    def test_only_a_story_copy_known_to_be_far_at_recording_can_vanish_with_its_owner(self):
        functions = self.fixture()
        functions['copy_subjects'].return_value = {0x1A67F, 0x32DB7, 0x1A680}
        actors = {'near': dict(session_id=0x1A67F, position=[20, 20, 30]),
                  'far': dict(session_id=0x32DB7, position=[10, 31713, 30])}
        with patch.object(self.session, 'local_player', return_value=dict(local_actors=actors)):
            self.session.save_home(cell_name=None)
        host, guest = (json.loads(call.args[1]) for call in functions['atomic_write'].call_args_list)
        self.assertIn(0x32DB7, host['copies'])
        self.assertEqual(guest['copies'], [0x1A67F, 0x1A680])
        self.home = guest
        self.assertIn("client: no longer shows NPC copies ['0001A67F']", ' | '.join(self.guest_shows({0x1A680: 0x1A680})))

    def test_a_far_npc_made_before_the_recording_is_not_new_later(self):
        functions = self.fixture()
        made, other = 0xFF000801, 0xFF000802
        functions['copy_subjects'].return_value = {0x1A67F, made}
        actors = {'far': dict(session_id=made, position=[10, 31713, 30])}
        with patch.object(self.session, 'local_player', return_value=dict(local_actors=actors)):
            self.session.save_home(cell_name=None)
        self.home = json.loads(functions['atomic_write'].call_args_list[1].args[1])
        self.assertEqual(self.home['copies'], [0x1A67F, made])
        self.assertNotIn('still shows', str(self.guest_shows({0x1A67F: 0x1A67F, made: made})))
        self.assertIn(f"still shows NPC copies ['{other:08X}']",
                      str(self.guest_shows({0x1A67F: 0x1A67F, made: made, other: other})))

    def test_qasmoke_still_uses_clear_noon_without_story_actors(self):
        functions = self.fixture()
        self.session.save_home()
        for call in functions['atomic_write'].call_args_list:
            home = json.loads(call.args[1])
            self.assertEqual(home['world']['weather'], CLEAR_WEATHER)
            self.assertEqual(home['world']['time']['hour'], 12)
            self.assertEqual(home.get('npcs', []), [])

    def test_qasmoke_pack_keeps_resident_plugin_actors_and_drops_spawned(self):
        functions = self.fixture()
        functions['owned_npcs'].return_value = [0x1A67F, 0xFF000800]
        functions['copy_subjects'].return_value = {0x1A67F, 0xFF000801}
        with patch('coop_harness.fixtures.PACK', {'name': 'sample'}):
            self.session.save_home()
        for call in functions['atomic_write'].call_args_list:
            home = json.loads(call.args[1])
            self.assertEqual(home.get('npcs'), [0x1A67F])
            self.assertEqual(home.get('copies'), [0x1A67F])

    def test_cleanup_removes_new_test_actors_and_keeps_saved_story_actors(self):
        functions = self.fixture()
        functions['owned_npcs'].side_effect = lambda name: [0x1A67F, 0xFF000800] if not name else []
        self.session.reset_baseline()
        commands = functions['console_on'].call_args_list
        self.assertEqual([call.args for call in commands],
                         [('', 'FF000800.disable'), ('', 'FF000800.markfordelete')])

    def test_cleanup_goes_home_first_and_never_deletes_a_placed_npc(self):
        # Deleting the world's NPCs where a scenario left the party preceded both guest load crashes (2026-10-30).
        functions = self.fixture()
        self.home['cell_name'] = 'QASmoke'
        cells = iter([7, 44])
        functions['player_cell'].side_effect = lambda name: next(cells, 44)
        functions['owned_npcs'].side_effect = lambda name: [0x1A67F, 0xD8C56, 0xFF000800] if not name else []
        order = Mock()
        order.attach_mock(functions['console_on'], 'console_on')
        with patch.object(self.session, 'player_command', order.player_command), \
                patch.object(self.session, 'wait_for', Mock()):
            self.session.reset_baseline()
        self.assertEqual([(c[0], c.args) for c in order.mock_calls],
                         [('console_on', ('', 'coc QASmoke')),
                          ('player_command', ('', {'cmd': 'move_actor', 'actor': 0xD8C56, 'home': True})),
                          ('console_on', ('', 'FF000800.disable')), ('console_on', ('', 'FF000800.markfordelete'))])

    def test_saved_story_actors_are_part_of_the_initial_baseline(self):
        self.fixture()
        self.assertEqual(self.session.check_baseline(), [])

    def test_new_actors_and_copies_still_fail_the_baseline(self):
        functions = self.fixture()
        self.home['world']['live'] = True
        functions['owned_npcs'].return_value = [0x1A67F, 0xFF000800]
        functions['copy_subjects'].return_value = {0x1A67F, 0xFF000801}
        problems = self.session.check_baseline()
        self.assertTrue(any('FF000800' in problem for problem in problems))
        self.assertTrue(any('FF000801' in problem for problem in problems))
        self.assertFalse(any('0001A67F' in problem for problem in problems))

    def test_story_weather_and_time_can_advance_together(self):
        functions = self.fixture()
        self.home['world']['live'] = True
        functions['game_state'].return_value.update(weather=0x10A245, time={**self.time, 'hour': 20})
        self.assertEqual(self.session.check_baseline(), [])

    def test_story_weather_disagreement_still_fails(self):
        functions = self.fixture()
        self.home['world']['live'] = True
        functions['game_state'].side_effect = lambda name: dict(online=True, level=20, time=self.time,
                                                              weather=0x10A244 if not name else 0x10A245)
        self.assertTrue(any('weather' in problem for problem in self.session.check_baseline()))

    def test_story_reset_does_not_force_weather_over_a_running_quest(self):
        reset_world = self.session.reset_world
        functions = self.fixture()
        self.home['world']['live'] = True
        reset_world(self.home)
        functions['console_on'].assert_not_called()

    def test_late_arriving_placed_story_actor_is_not_deleted(self):
        functions = self.fixture()
        self.home['world']['live'] = True
        self.home['npcs'] = []
        self.home['copies'] = []
        self.session.reset_baseline()
        functions['console_on'].assert_not_called()
        self.assertEqual(self.session.check_baseline(), [])

    def test_pack_qasmoke_resident_added_later_and_ff_cleanup(self):
        functions = self.fixture()
        self.home['world'].pop('live', None)
        functions['owned_npcs'].side_effect = lambda name: [0x1A67F, 0xD8C56, 0xFF000800] if not name else []
        functions['copy_subjects'].return_value = {0x1A67F, 0xD8C56, 0xFF000801}
        with patch('coop_harness.fixtures.PACK', {'name': 'sample'}):
            self.session.reset_baseline()
            commands = [call.args for call in functions['console_on'].call_args_list]
            self.assertEqual(commands, [('', 'FF000800.disable'), ('', 'FF000800.markfordelete')])
            problems = self.session.check_baseline()
            self.assertTrue(any('FF000800' in problem for problem in problems))
            self.assertTrue(any('FF000801' in problem for problem in problems))
            self.assertFalse(any('000D8C56' in problem for problem in problems))

            functions['owned_npcs'].side_effect = lambda name: [0x1A67F, 0xD8C56] if not name else []
            functions['copy_subjects'].return_value = {0x1A67F, 0xD8C56}
            self.assertEqual(self.session.check_baseline(), [])

    def test_cleanup_reloads_the_booted_save_when_a_player_left_its_cell(self):
        # elder-scroll ends inside the vision: a late save's home has no coc name, so the party loads the save again.
        functions = self.fixture()
        cells = {"": 7, "client": 7}
        functions['player_cell'].side_effect = lambda name: cells[name]
        def load_party(save):
            cells.update({"": 44, "client": 44})
        # The settled baseline's save: the late save itself asks about Survival Mode again.
        saves = {'coop-baseline': True}
        saved = lambda instance, name: Mock(exists=Mock(return_value=saves.get(name, False)))
        with patch.object(self.session, 'booted_save', return_value='LateAfterElderKnowledge'), \
                patch.object(self.session, 'save_file', side_effect=saved), \
                patch.object(self.session, 'load_party', side_effect=load_party) as reload:
            self.session.reset_baseline()
            reload.assert_called_once_with('coop-baseline')
            saves.clear()
            cells.update({"": 7, "client": 7})
            self.session.reset_baseline()
            reload.assert_called_with('LateAfterElderKnowledge')

    def test_cleanup_in_the_home_cell_never_reloads(self):
        self.fixture()
        with patch.object(self.session, 'booted_save', return_value='LateAfterElderKnowledge'), \
                patch.object(self.session, 'load_party') as reload:
            self.session.reset_baseline()
        reload.assert_not_called()

    def test_cleanup_outside_an_unnamed_home_without_a_save_still_fails(self):
        functions = self.fixture()
        functions['player_cell'].return_value = 7
        with patch.object(self.session, 'booted_save', return_value=None), \
                patch.object(self.session, 'load_party') as reload, \
                self.assertRaisesRegex(TestFailure, "has no coc name"):
            self.session.reset_baseline()
        reload.assert_not_called()

    def deaths(self, functions, *states):
        """death_state per call: each game's in turn, one state each round."""
        rounds = iter(states)
        current = {}
        def death_state(name):
            if name == "":
                current.update(next(rounds, current))
            return current.get(name, {})
        patcher = patch.object(self.session, 'death_state', side_effect=death_state)
        self.addCleanup(patcher.stop)
        return patcher.start()

    def test_cleanup_waits_for_a_downed_player_before_going_home(self):
        functions = self.fixture()
        order = []
        functions['console_on'].side_effect = lambda name, command: order.append((name, command))
        functions['reset_player'].side_effect = lambda name, home: order.append((name, 'home'))
        self.deaths(functions, {"": dict(down=True), "client": dict(down=False)},
                    {"": dict(down=True), "client": dict(down=False)},
                    {"": dict(down=False), "client": dict(down=False)})
        self.session.reset_baseline()
        self.assertEqual(order[-3:], [("client", "player.stopcombat"), ("", "home"), ("client", "home")])

    def test_cleanup_stops_a_baseline_npc_fighting_the_standing_player(self):
        functions = self.fixture()
        order = []
        functions['console_on'].side_effect = lambda name, command: order.append((name, command))
        with patch.object(self.session, 'host_world', side_effect=lambda npc: dict(ai=dict(combat_target=0x14))):
            self.deaths(functions, {"": dict(down=False), "client": dict(down=True)},
                        {"": dict(down=False), "client": dict(down=False)})
            self.session.reset_baseline()
        self.assertIn(("", "1A67F.stopcombat"), order)

    def test_cleanup_fails_at_once_when_the_survivor_falls_while_waiting(self):
        functions = self.fixture()
        self.deaths(functions, {"": dict(down=True), "client": dict(down=False)},
                    {"": dict(down=True), "client": dict(down=True)})
        with self.assertRaisesRegex(TestFailure, "a wipe"):
            self.session.reset_baseline()
        functions['reset_player'].assert_not_called()

    def test_cleanup_after_a_wipe_fails_at_once_for_the_save_load(self):
        functions = self.fixture()
        self.deaths(functions, {"": dict(down=True), "client": dict(down=True)})
        with self.assertRaisesRegex(TestFailure, "a wipe"):
            self.session.reset_baseline()
        functions['reset_player'].assert_not_called()

    def test_cleanup_without_a_death_state_fails(self):
        functions = self.fixture()
        self.deaths(functions, {"": {}, "client": dict(down=False)})
        with self.assertRaisesRegex(TestFailure, "no death state from \\['host'\\]"):
            self.session.reset_baseline()
        functions['reset_player'].assert_not_called()

    def test_dismiss_pack_popups_handles_stacked_notices_choices_and_wait_failures(self):
        # Non-pack mode never touches MessageBoxMenu.
        with patch.object(self.session, 'menus', return_value=['MessageBoxMenu']), \
             patch.object(self.session, 'presses_box_button') as click_mock, \
             patch('coop_harness.fixtures.PACK', None):
            self.session.dismiss_pack_popups()
            click_mock.assert_not_called()

        # Stacked single-button notices (menu stays open while body text advances) click until closed.
        host_states = [
            ('Notice 1', 100.0, None),
            ('Notice 2', 100.0, None),
            None,
        ]
        host_idx = {'i': 0}

        def host_menus(name):
            if name == '':
                return ['MessageBoxMenu'] if host_states[host_idx['i']] is not None else []
            return ['HUD Menu']

        def host_var(name, menu, path):
            state = host_states[host_idx['i']]
            if path == '_root.MessageMenu.MessageText.text':
                return state[0]
            if path == '_root.MessageMenu.Buttons.Button0._x':
                return state[1]
            if path == '_root.MessageMenu.Buttons.Button1._x':
                return state[2]
            return None

        def click(name, button):
            host_idx['i'] += 1

        with patch.object(self.session, 'menus', side_effect=host_menus), \
             patch.object(self.session, 'menu_var', side_effect=host_var), \
             patch.object(self.session, 'presses_box_button', side_effect=click) as click_mock, \
             patch.object(self.session, 'check_for_crash'), \
             patch('coop_harness.runtime.time.sleep'), \
             patch('coop_harness.fixtures.PACK', {'name': 'sample'}):
            self.session.dismiss_pack_popups()
        self.assertEqual(click_mock.call_args_list, [(('', 0),), (('', 0),)])

        # Multi-option choice (Button1 present) and startup_notices mismatch leave box untouched.
        with patch.object(self.session, 'menus', return_value=['MessageBoxMenu']), \
             patch.object(self.session, 'menu_var', side_effect=lambda n, m, p: 'Choose' if 'MessageText' in p else 10.0), \
             patch.object(self.session, 'presses_box_button') as click_mock, \
             patch('coop_harness.fixtures.PACK', {'name': 'sample'}):
            self.session.dismiss_pack_popups()
        click_mock.assert_not_called()

        with patch.object(self.session, 'menus', return_value=['MessageBoxMenu']), \
             patch.object(self.session, 'menu_var', side_effect=lambda n, m, p: 'Other mod popup' if 'MessageText' in p else (10.0 if 'Button0' in p else None)), \
             patch.object(self.session, 'presses_box_button') as click_mock, \
             patch('coop_harness.fixtures.PACK', {'name': 'sample', 'startup_notices': ['Expected notice']}):
            self.session.dismiss_pack_popups()
        click_mock.assert_not_called()

        # Real wait_for timeout propagates instead of being swallowed.
        with patch.object(self.session, 'menus', return_value=['MessageBoxMenu']), \
             patch.object(self.session, 'menu_var', side_effect=lambda n, m, p: 'Stuck notice' if 'MessageText' in p else (10.0 if 'Button0' in p else None)), \
             patch.object(self.session, 'presses_box_button'), \
             patch.object(self.session, 'check_for_crash'), \
             patch('coop_harness.runtime.time.sleep'), \
             patch('coop_harness.runtime.time.monotonic', side_effect=itertools.count(0.0, 1.0)), \
             patch('coop_harness.fixtures.PACK', {'name': 'sample'}):
            with self.assertRaises(TestFailure):
                self.session.dismiss_pack_popups()

    def test_world_snapshot_reads_high_process_actors_only(self):
        # Middle-high actors belong to detached cells in Skyrim's cell buffer (TES::IsCellLoaded(cell, true) == false).
        # WorldSnapshot must read highActorHandleArray only, matching dc4d621a2's GetLoadedActorFormIds.
        snapshot = (Path(__file__).resolve().parent.parent / 'Code/plugin/Diagnostics/Snapshot.cpp').read_text()
        match = re.search(r'nlohmann::json WorldSnapshot\([^)]*\)\s*\{(.*?)\n\}', snapshot, re.S)
        self.assertIsNotNone(match)
        body = match.group(1)
        self.assertIn('highActorHandleArray', body)
        self.assertNotIn('middleHighActorHandleArray', body)

    def test_high_list_npc_left_in_qasmoke_still_fails_baseline(self):
        self.fixture()
        self.home['npcs'] = []
        self.home['copies'] = []
        host_status = dict(
            player=dict(local_actors={'108142': dict(session_id=108142, position=[10, 20, 30], dead=False, health=100)}),
            actors={'4278192180': dict(other_player=True, has_3d=True)},
        )
        client_status = dict(
            player=dict(local_actors={}),
            actors={'4278192181': dict(other_player=True, has_3d=True)},
        )
        statuses = {'': host_status, 'client': client_status}
        with patch.object(self.session, 'owned_npcs', Session.owned_npcs.__get__(self.session)), \
             patch.object(self.session, 'remote_npcs', Session.remote_npcs.__get__(self.session)), \
             patch.object(self.session, 'copy_subjects', Session.copy_subjects.__get__(self.session)), \
             patch.object(self.session, 'shown_copy_subjects', Session.shown_copy_subjects.__get__(self.session)), \
             patch.object(self.session, 'actors_on', Session.actors_on.__get__(self.session)), \
             patch.object(self.session, 'local_player', side_effect=lambda name: statuses[name]['player']), \
             patch.object(self.session.host, 'read_status', return_value=host_status), \
             patch.object(self.session.guest, 'read_status', return_value=client_status):
            problems = self.session.check_baseline()
        self.assertIn("host: still owns NPCs ['0001A66E']", problems)

    def test_copy_still_shown_near_player_still_fails_baseline(self):
        self.fixture()
        self.home['npcs'] = []
        self.home['copies'] = []
        host_status = dict(
            player=dict(local_actors={}),
            actors={'4278192180': dict(other_player=True, has_3d=True)},
        )
        client_status = dict(
            player=dict(local_actors={}),
            actors={
                '4278192181': dict(other_player=True, has_3d=True),
                '108142': dict(other_player=False, has_3d=True, actual=[10, 20, 30], session_id=108142),
                '108145': dict(other_player=False, has_3d=False, actual=[10, 20, 30], session_id=108145),
            },
        )
        statuses = {'': host_status, 'client': client_status}
        with patch.object(self.session, 'owned_npcs', Session.owned_npcs.__get__(self.session)), \
             patch.object(self.session, 'remote_npcs', Session.remote_npcs.__get__(self.session)), \
             patch.object(self.session, 'copy_subjects', Session.copy_subjects.__get__(self.session)), \
             patch.object(self.session, 'shown_copy_subjects', Session.shown_copy_subjects.__get__(self.session)), \
             patch.object(self.session, 'actors_on', Session.actors_on.__get__(self.session)), \
             patch.object(self.session, 'local_player', side_effect=lambda name: statuses[name]['player']), \
             patch.object(self.session.host, 'read_status', return_value=host_status), \
             patch.object(self.session.guest, 'read_status', return_value=client_status):
            problems = self.session.check_baseline()
        self.assertIn("client: still shows NPC copies ['0001A66E']", problems)
        self.assertFalse(any('0001A671' in problem for problem in problems))


    def guest_shows(self, actors, host_actors=None):
        """check_baseline on the guest showing `actors` ({local form: shared subject}), the host owning nothing new."""
        host_status = dict(player=dict(local_actors=host_actors or {}), actors={'4278192180': dict(other_player=True, has_3d=True)})
        client_status = dict(player=dict(local_actors={}), actors={
            '4278192181': dict(other_player=True, has_3d=True, session_id=0x100000001),
            **{str(form): dict(other_player=False, has_3d=True, session_id=subject) for form, subject in actors.items()}})
        statuses = {'': host_status, 'client': client_status}
        homes = {'': {**self.home, 'copies': []}, 'client': self.home}  # the host owns its NPCs: no copies
        with patch.object(self.session, 'copy_subjects', Session.copy_subjects.__get__(self.session)), \
             patch.object(self.session, 'shown_copy_subjects', Session.shown_copy_subjects.__get__(self.session)), \
             patch.object(self.session, 'actors_on', Session.actors_on.__get__(self.session)), \
             patch.object(self.session, 'load_home', side_effect=lambda name: homes[name]), \
             patch.object(self.session, 'local_player', side_effect=lambda name: statuses[name]['player']), \
             patch.object(self.session.host, 'read_status', return_value=host_status), \
             patch.object(self.session.guest, 'read_status', return_value=client_status):
            return self.session.check_baseline()

    def test_a_copy_renumbered_by_a_load_is_the_same_copy(self):
        # A party load gives Lydia's copy a new local form (FF000A78, then FF001132); her subject stays (2026-12-17).
        self.fixture()
        lydia = 0x80000000FF000CC1
        self.home['world']['live'] = True
        self.home['copies'] = [0x1A67F, lydia]
        problems = self.guest_shows({0x1A67F: 0x1A67F, 0xFF001132: lydia})
        self.assertFalse(any('copies' in problem for problem in problems), problems)
        problems = self.guest_shows({0x1A67F: 0x1A67F, 0xFF001132: lydia, 0xFF001140: 0x80000000FF000D00})
        self.assertIn("client: still shows NPC copies ['80000000FF000D00']", problems)

    def test_a_baseline_copy_no_longer_shown_fails_placed_or_created(self):
        self.fixture()
        lydia = 0x80000000FF000CC1
        self.home['world']['live'] = True
        self.home['copies'] = [0x1A67F, lydia]
        self.assertIn("client: no longer shows NPC copies ['80000000FF000CC1']",
                      ' | '.join(self.guest_shows({0x1A67F: 0x1A67F})))
        self.assertIn("client: no longer shows NPC copies ['0001A67F']",
                      ' | '.join(self.guest_shows({0xFF001132: lydia})))


    def test_a_story_npc_the_host_has_out_of_range_may_leave(self):
        # LateOutsideHelgen's Alduin, 0x32DB7, flies past: 28,000 units from the party on the host (2026-12-18).
        self.fixture()
        self.home['world']['live'] = True
        self.home['copies'] = [0x1A67F, 0x32DB7]
        gone = "client: no longer shows NPC copies ['00032DB7']"
        here = self.home['position']
        for off, excused in ((28000, True), (9000, False), (None, False)):
            row = {} if off is None else {'208311': dict(session_id=0x32DB7, position=[here[0], here[1] + off, here[2]])}
            with self.subTest(off=off):
                problems = ' | '.join(self.guest_shows({0x1A67F: 0x1A67F}, host_actors=row))
                self.assertEqual(gone not in problems, excused, problems)
        self.home['world']['live'] = False
        far = {'208311': dict(session_id=0x32DB7, position=[here[0], here[1] + 28000, here[2]])}
        self.assertIn(gone, ' | '.join(self.guest_shows({0x1A67F: 0x1A67F}, host_actors=far)))

    def test_two_copies_of_one_npc_still_fail(self):
        # The old check caught a second copy by its new local form; the subjects alone would not.
        self.fixture()
        self.home['world']['live'] = True
        self.home['copies'] = [0x1A67F]
        self.assertIn("client: shows more than one copy of NPC ['0001A67F']",
                      self.guest_shows({0x1A67F: 0x1A67F, 0xFF001140: 0x1A67F}))


if __name__ == '__main__':
    unittest.main()
