"""Checks that single scenarios rely on, on recorded readings."""
import copy
import time
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

from coop_harness import Session
from coop_harness.errors import TestFailure
from coop_harness.checks import Missing
from coop_harness.actions import carry
from coop_harness.offline import Failed, polls
from coop_harness.test_join_world import KEPT, heartbeat


class KeyboardCarry(unittest.TestCase):
    def test_real_press_waits_out_the_guest_arrival_fade(self):
        ctx = Session()
        ready = dict(session=dict(world_ready=True), player_id=2, player=dict(has_3d=True),
                     menus=["HUD Menu"], kill_camera=False)
        guest = ctx.game("guest")
        guest.read_status = Mock(side_effect=[dict(ready, menus=["HUD Menu", "Fader Menu"]), ready])
        ctx.check_for_crash = Mock()
        ctx.hold_key = Mock(side_effect=lambda *_: self.assertEqual(guest.read_status.call_count, 2))
        carry.key(ctx, "guest", "e", 1)
        ctx.hold_key.assert_called_once_with("guest", "e", 1)

    def test_a_sliding_copy_or_stale_measurement_cannot_pass_as_graph_playback(self):
        from coop_harness.checks import carry as checks
        copy = dict(form=0xFF000808, registration=2, model=4, graph=7)
        gait = dict(registration=2, model=4, graph=7, frames=20, travelled=65, feet=40, first_tick=400, played_tick=840)
        self.assertEqual(checks.walking(dict(copy=copy, gait=gait)), [])
        for field, value in (("registration", 3), ("model", 5), ("graph", 8), ("travelled", 5),
                             ("feet", 10), ("first_tick", 0), ("played_tick", 400), ("frames", 1)):
            with self.subTest(field=field):
                problems = checks.walking(dict(copy=copy, gait={**gait, field: value}))
                self.assertIn("expected walking feet", " ".join(problems))
        for unread in (None, {}, dict(gait, feet=None)):
            with self.subTest(unread=unread), self.assertRaises(Missing):
                checks.walking(dict(copy=copy, gait=unread))

    @staticmethod
    def rows(distance, heading):
        pos = [distance, 0, 0]
        copy = dict(ready=True, player=2, process=True, registration=42, form=0xFF000808, position=pos, root=pos,
                    yaw=heading, looks=True, hands=True, outfit=True, state=True)
        common = dict(present=True, holder=2, body=[distance, 60, 80], carried_base=3, expected_base=3)
        return dict(host=dict(common, held=False, copies=[copy]),
                    guest=dict(common, held=True, position=pos, yaw=heading))

    def test_two_real_positions_and_the_same_actor_are_required(self):
        from coop_harness.checks import carry as checks
        before, after = self.rows(0, 0), self.rows(42, 0.3)
        self.assertEqual(checks.carrying_problems(after, before, 2), [])
        self.assertEqual(checks.continuity(before["host"], after["host"]), [])
        self.assertEqual(checks.travel(before["host"], after["host"]), [])
        after["host"]["body"] = before["host"]["body"]
        self.assertIn("tankard bodies 42.00 apart", " ".join(checks.carrying_problems(after, before, 2)))
        self.assertIn("tankard travelled 0.00", " ".join(checks.travel(before["host"], after["host"])))
        for field, value, compare, problem in (
            ("registration", 9, checks.continuity, "registration"),
            ("yaw", 0, checks.travel, "copy turned"),
            ("root", [0, 0, 0], checks.travel, "copy travelled"),
        ):
            after = self.rows(42, 0.3)
            after["host"]["copies"][0][field] = value
            with self.subTest(field=field):
                self.assertIn(problem, " ".join(compare(before["host"], after["host"])))
                after["host"]["copies"][0][field] = None
                with self.assertRaises(Missing):
                    compare(before["host"], after["host"])

    def test_a_release_or_second_grab_cannot_pass_as_a_refusal(self):
        from coop_harness.checks import carry as checks
        before = self.rows(0, 0)
        for player, field, value in (("host", "held", True), ("guest", "held", False),
                                     ("guest", "holder", 1), ("host", "carried_base", 4)):
            after = self.rows(42, 0.3)
            after[player][field] = value
            with self.subTest(player=player, field=field):
                # The same reading ends the live carry at once, before a later poll can hide it.
                for problems in (checks.carrying_problems(after, before, 2),
                                 checks.uninterrupted(after, before, 2, before)):
                    self.assertIn(f"{player} {field}", " ".join(problems))
                after[player][field] = None
                with self.assertRaises(Missing):
                    checks.carrying_problems(after, before, 2)


class VoiceWatching(unittest.TestCase):
    """coop_harness/voice_watch.py and the voice verbs: one watch's samples, layered lines, cleanup."""

    def test_a_line_started_over_one_still_playing_is_layered(self):
        from coop_harness.voice_watch import layered
        rows = [{"sound": 1, "seconds": 8.0}, {"sound": 2, "before_left": 0.03}, {"sound": 3, "before_left": 4.2}]
        self.assertEqual([row["sound"] for row in layered(rows)], [3])

    def test_a_watch_records_each_new_sound_once(self):
        from coop_harness.voice_watch import VoiceWatch
        reads = iter([{"sound": 5, "seconds": 2.0}] * 3 + [{"sound": -1}] + [{"sound": 6, "seconds": 3.0}] * 50)
        watch = VoiceWatch(lambda: next(reads, {"sound": 6, "seconds": 3.0}), interval=0.001)
        deadline = time.monotonic() + 2
        while watch.sounds[-1] != 6 and time.monotonic() < deadline:
            time.sleep(0.005)
        result = watch.stop()
        self.assertEqual(result["sounds"], [5, 6])
        self.assertEqual(result["rows"][1]["before_left"], -1)  # the line before had ended (-1: no sound read last)

    def test_marking_again_stops_the_first_watch_and_unstage_stops_the_last(self):
        session = Session.__new__(Session)
        session.voice = lambda instance, form: {"sound": form, "seconds": 1.0}
        session.resolve = lambda name, game: {"a": 11, "b": 22}[name]
        session.freeze_world = Mock()
        self.addCleanup(session.voice_unwatch)
        session.voice_mark("a")
        first = session.VOICE_WATCH
        session.voice_mark("b")
        self.assertFalse(first._thread.is_alive())
        time.sleep(0.15)
        self.assertEqual(session.voice_lines()["sounds"], [22])
        session.voice_mark("a")
        manual = session.VOICE_WATCH
        self.assertEqual(session.voice_unwatch()["sounds"], [11])
        self.assertFalse(manual._thread.is_alive())
        session.voice_mark("b")
        last = session.VOICE_WATCH
        session.unstage()
        self.assertFalse(last._thread.is_alive())
        self.assertIsNone(session.voice_unwatch())
        session.freeze_world.assert_called_once_with(False)

    def test_expecting_needs_a_line_at_the_mark(self):
        session = Session.__new__(Session)
        session.voice = lambda instance, form: {"sound": -1}
        session.resolve = lambda name, game: 1
        session.failure = Failed
        self.addCleanup(session.voice_unwatch)
        session.voice_mark("a", wait=0)
        with self.assertRaises(Failed):
            session.expect_no_line_layered()


class BountyMessage(unittest.TestCase):
    """expect_bounty_message counts only lines shown after the mark (docs/re/systems/crime.md, "Every player hears the bounty")."""

    def run_expect(self, host, guest):
        session = Session()
        self.addCleanup(session.close)
        replies = {"": host, "client": guest}
        session.player_command = lambda instance, command: dict(replies[instance], ok=True)
        return session.expect_bounty_message(mark={"host": 3, "guest": 3}, seconds=0.2)

    def test_a_stale_identical_guest_line_does_not_count(self):
        line = "5 bounty added to Whiterun"
        with self.assertRaises(TestFailure):
            self.run_expect({"messages": ["a", line, "b", line], "shown": 4},
                            {"messages": [line, "x", "y"], "shown": 3})

    def test_a_new_guest_line_counts(self):
        line = "5 bounty added to Whiterun"
        self.assertEqual(self.run_expect({"messages": ["a", "b", "c", line], "shown": 4},
                                         {"messages": ["x", "y", "z", line], "shown": 4}), {"line": line})

    def test_a_host_line_before_the_mark_is_not_the_report(self):
        with self.assertRaises(TestFailure):
            self.run_expect({"messages": ["5 bounty added to Whiterun", "b", "c"], "shown": 3},
                            {"messages": ["5 bounty added to Whiterun"], "shown": 4})


class TestAuditScenarioFixes(unittest.TestCase):
    def setUp(self):
        self.session = Session()
        self.addCleanup(self.session.close)

    def test_strafe_stutters_skips_uneven_frames_and_catches_real_stutters(self):
        from coop_harness.checks.movement import strafe_stutters
        dt = 1.0 / 60.0
        owner = [(i * dt, i * dt * 400.0) for i in range(90)]
        owner_lengths = {t: dt for t, _ in owner}
        # Genuine 60 fps stutter on frame 45: speed drops to 120 (< 400 * 0.65) while frame gaps stay <= 30 ms.
        copy = [(i * dt, i * dt * 400.0) for i in range(90)]
        copy[45] = (45 * dt, copy[44][1] + 2.0)
        copy[46:] = [(i * dt, copy[45][1] + (i - 45) * dt * 400.0) for i in range(46, 90)]
        copy_lengths = {t: dt for t, _ in copy}
        found, judged = strafe_stutters(owner, copy, 0.0, owner_lengths=owner_lengths, copy_lengths=copy_lengths)
        self.assertTrue(found)
        self.assertGreater(judged, 30)
        # A wall-clock gap > 30 ms on the copy masks that frame and its immediate neighbours.
        stalled = [(i * dt if i < 45 else i * dt + 0.05, x) for i, (_, x) in enumerate(copy)]
        stalled_lengths = {t: (0.04 if i == 45 else dt) for i, (t, _) in enumerate(stalled)}
        self.assertEqual(
            strafe_stutters(owner, stalled, 0.0, owner_lengths=owner_lengths, copy_lengths=stalled_lengths)[0], [],
        )
        # The owner's game stopped for 60 ms just before, so no sample came. One it made 0.7 s earlier excuses nothing.
        for stop, excused in ((40, True), (2, False)):
            hitched = [(t if i < stop else t + 0.06, x) for i, (t, x) in enumerate(owner)]
            late = [(t + 0.06, x) for t, x in copy]
            found, _ = strafe_stutters(hitched, late, 0.0, owner_lengths={t: dt for t, _ in hitched},
                                       copy_lengths={t: dt for t, _ in late})
            self.assertEqual(not found, excused)
        # A copy at 25 fps has no even frame: nothing found, and nothing judged either, which the scenario fails on.
        slow = [(i * 0.04, 0.0) for i in range(40)]
        self.assertEqual(strafe_stutters(owner, slow, 0.0, owner_lengths=owner_lengths,
                                         copy_lengths={t: 0.04 for t, _ in slow}), ([], 0))

    def test_crime_spawn_npc_and_guest_theft_witness_bearing(self):
        from coop_harness.actions import theft as crime
        ctx = Mock()
        orgnar = {"identity": {"base": 0x13479}}
        ctx.local_player.side_effect = [{"local_actors": {}}, {"local_actors": {str(0xFF000064): orgnar}}]
        ctx.wait_for.side_effect = polls(1)
        spawned = []
        crime.spawn_npc(ctx, 0x13479, spawned, at=0xABC)
        cmds = [c.args for c in ctx.console_on.call_args_list]
        self.assertIn(("", "ABC.placeatme 13479 1"), cmds)
        self.assertIn(("", "FF000064.moveto ABC"), cmds)
        ctx.console_on.reset_mock()
        ctx.local_player.side_effect = [{"local_actors": {}}, {"local_actors": {str(0xFF0000C8): orgnar}}]
        crime.spawn_npc(ctx, 0x13479, spawned, at=None)
        self.assertEqual(ctx.console_on.call_args_list[0].args, ("", "player.placeatme 13479 1"))

        # Check the guest's placement bearing (45 deg, not 20 deg) via an early sentinel after placement.
        t_ctx = Mock()
        # The host east of Orgnar: north was blocked.
        t_ctx.local_player.return_value = {"local_actors": {"999": {"session_id": 1}}, "position": [100, 0, 0]}
        t_ctx.host_npc_state.return_value = {"session_id": 1, "position": [0, 0, 0]}
        t_ctx.copy_of.return_value = 0x555
        t_ctx.wait_for.side_effect = TestFailure("stop_after_placement")
        with patch.object(crime, "spawn_npc", return_value=0x999):
            with self.assertRaises(TestFailure):
                crime.isolate_guest(t_ctx, [])
        client_places = [c for c in t_ctx.place_before.call_args_list if c.args[0] == "client"]
        # The guest 45 deg on from the host's side, not from a fixed north: a north fallback near the host bumps it.
        self.assertEqual(client_places[0].kwargs.get("bearing"), 135)
        # Orgnar turns to where the host stands (east), not to a fixed north a blocked bearing misses.
        self.assertIn(("", "999.setangle z 90.0"), [c.args for c in t_ctx.console_on.call_args_list])

    def test_crime_stand_by_takes_a_clear_bearing(self):
        from coop_harness.actions.crime import CrimeActions
        ctx = Mock()
        ctx.clear_way.side_effect = lambda _game, bearings, _gap: bearings[1]
        # The host's copy stands 40 units off the guest: the NPC goes where the guest's rays looked, not off the copy.
        places = {("client", 0x14): [0, 0, 0], ("client", 0xBEEF): [0, 50, 0], ("", 0xC0): [40, 0, 0]}
        ctx.place_of.side_effect = lambda game, ref: places[(game, ref)]
        ctx.wait_for.side_effect = polls(1)
        def placed():
            return [c.args for c in ctx.console_on.call_args_list[-3:]]
        # North first, the next clear bearing when the rays find it blocked: 45 here, 100 units north-east.
        self.assertEqual(CrimeActions.stand_by(ctx, 0xAB, 0xC0, "client", 100), 45)
        self.assertEqual(placed(), [("", "AB.moveto C0"), ("", "AB.setpos x 71"), ("", "AB.setpos y 71")])
        self.assertEqual(ctx.clear_way.call_args.args[0], "client")
        # Aside of what the player faces (north): beside it first (east, west), never ahead in its way.
        CrimeActions.stand_by(ctx, 0xAB, 0xC0, "client", 100, aside_of=0xBEEF)
        self.assertEqual(ctx.clear_way.call_args.args[1], [90, 270, 135, 225, 180])
        self.assertEqual(placed()[1:], [("", "AB.setpos x -100"), ("", "AB.setpos y 0")])

    def test_crime_guard_arrest_stocks_the_chest_it_steals_from(self):
        from coop_harness.actions import theft
        from coop_harness.scenarios.items import guest_guard_arrest_fine
        ctx, chest = Mock(cleanup_errors=[], failure=Failed), {}
        ctx.wait_for.side_effect = polls(1)
        ctx.item_count.side_effect = lambda game, holder, item: chest.get(item)
        ctx.game.return_value.read_status.return_value = dict(menus=[])

        def console(game, line):
            _, item, count = line.split()
            chest[int(item, 16)] = int(count)

        ctx.console_on.side_effect = console
        # The chest never opens. An emptied one's take-all steals nothing: the flow stocks it before the guest opens it.
        ctx.activate_ref.side_effect = lambda *_: self.assertEqual(chest, {theft.SWEETROLL: theft.ROLLS, theft.GOLD: theft.COINS})
        with patch.object(guest_guard_arrest_fine, "guards_chest") as staged, \
                patch.object(theft.Arrest, "guest_steps_into_view"), self.assertRaisesRegex(Failed, "lists the chest"):
            staged.return_value.__enter__.return_value = theft.Arrest(ctx, 0x999, 0x998, 7, 0, 0x123)
            staged.return_value.__exit__.return_value = False
            guest_guard_arrest_fine.run(ctx)
        ctx.activate_ref.assert_called_once_with("client", theft.SMALL_CHEST, "chest")
        ctx.tap_key.assert_not_called()

    def test_guest_cannot_load_checks_empty_load_list_and_closes_journal_on_error(self):
        from coop_harness.actions.join import JoinActions
        from coop_harness.actions.save_refusals import new_guest_visit
        from coop_harness.common import ENTER_KEY, ESCAPE_KEY, LOAD_REFUSAL
        from coop_harness.scenarios.session.guest_cannot_save import loads_are_refused
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            checkpoint = tmp / "host.ess"
            quick = tmp / "quick.ess"
            target = tmp / "guest_target.ess"
            quick_target = tmp / "guest_quick.ess"

            def make_ctx(rows, saves=0):
                checkpoint.write_bytes(b"TESV_SAVEGAME")
                checkpoint.with_suffix(".skse").write_bytes(b"SKSE")
                quick.write_bytes(b"qess")
                quick.with_suffix(".skse").write_bytes(b"qskse")
                ctx = Mock(cleanup_errors=[])
                ctx.journal_new_save.return_value = checkpoint
                ctx.make_host_quicksave.return_value = quick
                ctx.save_file.side_effect = lambda _inst, name: target if "GuestLoadRefused_" in name else quick_target
                page = {"open": False, "system": [LOAD_REFUSAL]}

                def key(_instance, code):
                    if code == ENTER_KEY:
                        page["open"] = True
                    elif code == ESCAPE_KEY:
                        page["open"] = False

                def refuse(*_args):
                    page["system"].append(LOAD_REFUSAL)

                ctx.guest.read_status.return_value = heartbeat()
                ctx.system_chat.return_value = []
                ctx.session_ui.side_effect = lambda _instance: copy.deepcopy(page)
                ctx.tap_key.side_effect = key
                ctx.console_on.side_effect = refuse
                ctx.press_key.side_effect = refuse
                ctx.wait_for.side_effect = polls(1)
                ctx.journal_character_rows.return_value = {"rows": rows, "saves": saves}
                ctx.menus.return_value = set()
                ctx.takes_input.return_value = True
                ctx.game_state.return_value = {"online": True}
                ctx.failure = Failed
                return ctx

            for rows, saves in (([], 0), (["0BADF00D"], 0), ([], 2)):
                with self.subTest(rows=rows, saves=saves):
                    ctx = make_ctx(rows, saves)
                    if rows or saves:
                        with self.assertRaisesRegex(Failed, "Journal Load still lists"):
                            with new_guest_visit(ctx) as guest:
                                loads_are_refused(guest)
                    else:
                        with new_guest_visit(ctx) as guest:
                            loads_are_refused(guest)
                        self.assertEqual(ctx.takes_input.call_count, 4)
                    self.assertFalse(ctx.cleanup_errors)
                    self.assertEqual(ctx.tap_key.call_count, 6)
                    self.assertFalse(ctx.session_ui("client")["open"])
                    ctx.journal_character_rows.assert_called_once_with("client")
                    for path in (checkpoint, target, quick_target):
                        self.assertFalse(path.exists())
                        self.assertFalse(path.with_suffix(".skse").exists())
                    self.assertEqual(quick.read_bytes(), b"qess")
                    self.assertEqual(quick.with_suffix(".skse").read_bytes(), b"qskse")

        # journal_character_rows closes the Journal whether its list or the way to it fails.
        for opening in ({"return_value": lambda _f: 0}, {"side_effect": TestFailure("no system tab")}):
            j_ctx = Mock()
            menus = iter([{"Journal Menu"}, set()])
            j_ctx.menus.side_effect = lambda _inst: next(menus, set())
            j_ctx.wait_for.side_effect = TestFailure("stuck")
            with patch.object(JoinActions, "open_journal_load", **opening), \
                 patch("coop_harness.actions.join.time.sleep"):
                with self.assertRaises(TestFailure):
                    JoinActions.journal_character_rows(j_ctx, "client")
            j_ctx.tap_key.assert_called_once_with("client", 0x01)

    def test_finishes_join_waits_for_fader_menu_to_clear(self):
        from coop_harness.actions.join import JoinActions
        ctx = Mock()
        ctx.host.read_status.return_value = dict(heartbeat("hosting", transfer=False), player_id=1)
        ctx.guest.read_status.side_effect = [dict(heartbeat(), menus=["HUD Menu", "Fader Menu"]), heartbeat()]
        ctx.player_record.return_value = {"key": KEPT["key"]}
        ctx.both_see_each_other.return_value = {"host": {21: [1, 2, 3]}, "client": {22: [4, 5, 6]}}
        ctx.world_sync_problems.return_value = []
        ctx.menus.side_effect = [{"HUD Menu", "Fader Menu"}, {"HUD Menu"}]
        waits = []

        def fake_wait(what, fn, timeout, *, explain=None):
            observations = [fn()]
            if not observations[-1]:
                observations.append(fn())
            self.assertTrue(observations[-1], what)
            waits.append((what, observations))
            return observations[-1]

        ctx.wait_for.side_effect = fake_wait
        JoinActions.finishes_join(ctx, "joins", attempt=("current", 2468))
        self.assertEqual(waits[0][1], [False, True])
        ctx.player_record.assert_called_once_with("client")
        self.assertIn("fade is over", waits[-1][0])
        self.assertEqual(waits[-1][1], [False, True])
        ctx.apply_pack_world_memcap.assert_called_once_with(_game=ctx.guest)
