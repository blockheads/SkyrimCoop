"""The guest shows one copy for each of the host's NPCs."""
import unittest
from unittest.mock import patch

from coop_harness import Session
from coop_harness.errors import Inconclusive, TestFailure


class NpcCopies(unittest.TestCase):
    guest_only = 0xFF000800

    @staticmethod
    def player(number):
        return dict(subject=(1 << 32) | number, form=0xFF000812, handle=72, base=0, mode="copy", registration=7, ready=True,
                    dead=False, model=True, root=[0, 0, 0], position=[0, 0, 0], graph_tick=400, sit=0,
                    state=True, looks=True, outfit=True, hands=True, process=True)

    def rows(self, x=0, tick=100):
        from coop_harness.checks.population import CHICKEN, ORGNAR
        owner = dict(form=ORGNAR, handle=11, base=0x13479, subject=ORGNAR, mode="local", model=True,
                     ready=False, dead=False, position=[x, 0, 0], root=[x, 0, 0], yaw=0, graph_tick=0,
                     registration=0, sit=3)
        # The two games independently chose the same temporary form.
        bird = dict(owner, form=self.guest_only, base=CHICKEN, subject=2**63 + self.guest_only, sit=0)
        hidden = dict(bird, subject=0, mode="hidden", model=False, root=None)
        return [owner, bird, self.player(2)], [
            dict(owner, mode="copy", registration=1, graph_tick=tick, ready=True), hidden,
            dict(bird, form=self.guest_only + 1, handle=42, mode="copy", registration=2, ready=True), self.player(1)]

    def test_guest_native_model_is_gone_and_each_host_actor_has_one_representative(self):
        from coop_harness.checks.population import inn_problems
        host, guest = self.rows()
        self.assertFalse(inn_problems(host, guest))
        for bad in (guest[1:], guest[:2] + guest[3:], guest + [dict(guest[0], form=99, subject=99)],
                    guest + [dict(guest[2], form=100)], guest + [dict(guest[2], base=99, form=100)]):
            self.assertTrue(inn_problems(host, bad))
        for index, change in ((0, dict(form=99)), (0, dict(graph_tick=0)), (0, dict(sit=0)),
                              (0, dict(yaw=1)), (0, dict(root=None)), (0, dict(position=[30, 0, 0])),
                              (1, dict(mode="local")), (1, dict(model=True)), (1, dict(root=[0, 0, 0])), (1, dict(subject=7)),
                              (2, dict(subject=99)), (2, dict(mode="local")), (2, dict(ready=False))):
            with self.subTest(index=index, change=change):
                bad = guest.copy()
                bad[index] = dict(bad[index], **change)
                self.assertTrue(inn_problems(host, bad))

    def test_loaded_innkeeper_requires_matching_host_and_advancing_guest_graph(self):
        from coop_harness.checks.population import innkeeper, playing
        host, guest = self.rows()
        first = innkeeper(host, guest)
        self.assertEqual(first, guest[0])
        self.assertIsNone(innkeeper([], guest))
        self.assertIsNone(innkeeper(*self.rows(tick=0)))
        self.assertFalse(playing(first, first))
        self.assertTrue(playing(first, innkeeper(*self.rows(tick=351)), .25))
        self.assertFalse(playing(first, dict(first, registration=22, graph_tick=501)))

    def test_same_placed_model_moves_to_the_requested_spot_and_keeps_playing(self):
        from coop_harness.checks.population import inn_problems
        first = self.rows()[1][0]
        host, guest = self.rows(96, 6000)
        self.assertFalse(inn_problems(host, guest, first=first, target=96, seconds=5))
        self.assertIn("expected over 10s", " ".join(inn_problems(host, guest, first=first, target=96, seconds=10)))
        self.assertIn("expected within 8 of 96", " ".join(inn_problems(*self.rows(tick=6000), first=first, target=96)))
        for change in (dict(registration=7), dict(subject=9), dict(graph_tick=100),
                       dict(root=first["root"]), dict(position=[60, 0, 0])):
            with self.subTest(change=change):
                self.assertTrue(inn_problems(host, [dict(guest[0], **change), *guest[1:]], first=first, target=96))

    def test_a_rendered_player_can_still_be_unready(self):
        from coop_harness.checks.population import player_problems
        row = self.player(2)
        self.assertFalse(player_problems([row], 2))
        self.assertTrue(player_problems([row], 1))
        for change in (dict(state=False, ready=False, graph_tick=0), dict(ready=False), dict(state=False),
                       dict(root=None), dict(graph_tick=0), dict(registration=0)):
            self.assertTrue(player_problems([dict(row, **change)], 2))

    def test_restoration_needs_the_original_two_references_with_models_and_no_surviving_copy(self):
        from coop_harness.checks.population import restoration
        host, guest = self.rows()
        original, bird = [dict(a, subject=0) for a in host[:2]]
        temporary = {row["form"]: row["handle"] for row in guest[2:]}
        self.assertFalse(restoration([original, bird], original, self.guest_only, temporary))
        for bad in ([original], [original, dict(bird, model=False)], [original, dict(bird, form=99)],
                    [dict(original, registration=2), bird], [guest[0], bird], [original, bird, guest[2]],
                    [original, bird, dict(guest[3], mode="local", subject=0, registration=0)]):
            self.assertTrue(restoration(bad, original, self.guest_only, temporary))

    def test_timeout_names_the_stuck_copy_and_state_difference_without_dumping_the_whole_town(self):
        from coop_harness.checks.population import describe
        _, guest = self.rows(-1213)
        guest[-1].update(state=False, ready=False, graph_tick=0, observed={"level": 1}, expected={"level": 2})
        detail = describe({"guest": dict(actors=guest + [guest[1]] * 2000, changed_models=1, pending_clips=0)})
        self.assertIn("00013486", detail)
        self.assertIn("root_x=-1213", detail)
        self.assertIn("level=1 expected 2", detail)
        self.assertLess(len(detail), 1024)

    def test_quick_leave_needs_a_real_first_copy_and_an_empty_form_table_after_a_second_of_frames(self):
        from coop_harness.checks.population import ORGNAR, retirement
        row = dict(remaining=[], frames=453, left_frame=393, collected_frame=395, first_copy=0xFF000834)
        self.assertFalse(retirement(dict(row, reused=[0xFF000834]), True))
        self.assertTrue(retirement(dict(row, remaining=[dict(handle=123)], reused=[0xFF000834]), True))
        for change in (dict(remaining=[dict(disabled=True, deleted=True)]), dict(frames=452),
                       dict(first_copy=0), dict(first_copy=ORGNAR), dict(left_frame=0), dict(collected_frame=396)):
            self.assertTrue(retirement(dict(row, **change), True))
        self.assertTrue(retirement(dict(row, remaining=[dict(disabled=True, deleted=True)]), False))

    def test_town_pairs_distinct_placed_npcs_even_when_distant_graphs_are_idle(self):
        from coop_harness.checks.population import placed_npcs
        host, guest = self.rows()
        owners = [dict(host[0], form=i, subject=i) for i in range(100, 120)] + host[2:]
        town = [dict(guest[0], form=i, subject=i, registration=i, graph_tick=0) for i in range(100, 120)] + guest[3:]
        self.assertFalse(placed_npcs(owners, town))
        for change in (dict(ready=False), dict(base=0), dict(form=101), dict(subject=101), dict(root=None)):
            with self.subTest(change=change):
                self.assertIn("00000064", " ".join(placed_npcs(owners, [dict(town[0], **change), *town[1:]])))
        self.assertIn("outside the copies", " ".join(placed_npcs(owners, [*town, dict(host[0], form=300, subject=0)])))

    def story(self, **changes):
        """The registered scenario against two fake games. The shared door and walking actions have tests of their own."""
        from coop_harness.actions import inn_visit
        from coop_harness.test_actor_evidence import actor, inn_games, world
        ctx, state = inn_games(self)
        embry, guard = f"_{inn_visit.EMBRY}", f"_{inn_visit.PLAINS_GUARD}"
        npcs = {embry: dict(number=7, name="Embry", leveled=False, sit=3), guard: dict(number=8, name="Guard", level=1000)}
        people = {"host": {form: actor(**npc) for form, npc in npcs.items()},
                  "guest": {form: actor(role="copy", **dict(npc, **changes.get("copies", {}))) for form, npc in npcs.items()}}
        ctx.worlds.side_effect = lambda live: tuple(world(**people[who]) for who in ("host", "guest"))
        released = ctx.actor_on.side_effect
        ctx.actor_on.side_effect = lambda who, form: (people[who][guard] if form == inn_visit.PLAINS_GUARD else released(who, form))
        ctx.actor_state.return_value = dict(mod=dict(fade_state=0))
        ctx.unwatched = Session.unwatched.__get__(ctx)
        state.film.update(changes.get("film", {}))
        ctx.both_go.side_effect = lambda cell, command: state.calls.append(("travel", cell))

        def door(ctx, leader, follower, ref, where):
            state.calls.append((leader, ref))
            state.embry = ({who: rows[embry]["state"]["sit_sleep"] for who, rows in people.items()}
                           if ref == inn_visit.INN_DOOR_INSIDE else {})

        def walks(ctx, cell, walked):
            state.calls.append(("walks", cell))
            walked.update(changes.get("walked", dict(host=200, client=200)))

        flow = Session()
        self.addCleanup(flow.close)
        flow = flow.registry["npc-copies"]
        self.assertEqual((flow.fixture, flow.cell), ("loaded", inn_visit.INN))
        with patch.object(inn_visit, "through_door", door), patch.object(inn_visit, "watch_walks", walks):
            try:
                flow.run(ctx)
            finally:
                self.story_calls = state.calls
        return ctx

    def test_one_visit_covers_the_door_the_town_the_guard_and_both_departures(self):
        ctx = self.story()
        embry = "player.moveto 3550C"
        copies = [("host", [0xFF000020]), ("guest", [0xFF000001, 0xFF000020])]
        self.assertEqual([call for call in self.story_calls if call[1] != "jitter"], [
            ("guest", "player.placeatme 000FA6D9 1"), ("host", "player.placeatme 000FA6D9 1"), ("host", "13486.setpos x 96"),
            ("client", 0x13419), ("client", 0x13424), ("walks", "Riverwood"),
            ("host", embry), ("guest", embry), ("host", "3550C.resetai"), ("host", "1348B.resetai"), ("host", "1348A.resetai"),
            ("travel", "Whiterun plains"), ("host", "D8C56.enable"), ("walks", "RiverwoodSleepingGiantInn"),
            ("guest", "copy_do_nothing"), ("guest", "disconnect"), *copies, ("guest", "leave_on_copy"), ("guest", [])])
        self.assertEqual(ctx.expect_no_copy_races.call_count, 2)
        ctx.expect_props.assert_called_once_with(least=1, seconds=15)
        ctx.start_session.assert_called_once_with("join 10", _game=ctx.guest, until="disconnected")

    def test_a_wrong_copy_stops_the_visit_and_an_unseen_walk_proves_nothing(self):
        for changes, error, reason in (
                (dict(copies=dict(sit=0)), TestFailure, "sit state"),
                (dict(copies=dict(level=1)), TestFailure, "level"),
                (dict(film=dict(place=dict(reversals=55), furniture_reversals=55, furniture_backtrack=40.0)), TestFailure,
                 "stepped back 40.0 units in furniture"),
                (dict(film=dict(place=dict(reversals=50), furniture_reversals=0, most_reversals_60=29,
                                most_backtrack_60=31.0)), TestFailure, "stepped back 31.0 units in 60 frames"),
                (dict(film=dict(furniture=0)), Inconclusive, "no copy moved in furniture"),
                (dict(walked=dict(host=200)), Inconclusive, "client.*no actor walked")):
            with self.subTest(changes=changes), self.assertRaisesRegex(error, reason) as failure:
                self.story(**changes)
            self.assertEqual(failure.exception.verdict, error.verdict)
            self.assertNotIn(("guest", "disconnect"), self.story_calls)
