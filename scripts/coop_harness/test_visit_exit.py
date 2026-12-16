"""Evidence for a real visit and the return to the solo inn, without starting Skyrim."""
import unittest
from unittest.mock import Mock, call, patch

from .common import ENTER_KEY, INN
from .checks import Missing, visits
from .errors import Inconclusive
from .actions import visit_exit
from .scenarios.session import visit_exit as scenario


class VisitExit(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=AssertionError)
        self.ready = dict(request="first join 2468", state="ready", port=2468, world=17, world_ready=True, transfer=True)
        actor = dict(has_3d=True, position=[18, 20, 24])
        self.live = dict(player_id=2, player=actor, session=self.ready, line=dict(online=True, sent=398, received=412),
                         menus=["HUD Menu"])
        self.solo = dict(player_id=0, player=actor, session=dict(self.ready, state="disconnected", transfer=False, world=0),
                         line=dict(online=False), menus=["HUD Menu"])
        self.fresh = dict(self.solo, boot=dict(command=f"coc {INN}"), session=dict(state="idle", world_ready=True))

    def test_reject_a_loaded_save_an_existing_session_or_the_wrong_cell_before_setup(self):
        for bad in (dict(boot=dict(command="load Save1")), dict(boot=dict(command="coc Riverwood")),
                    dict(session=dict(state="ready", world_ready=True)), dict(session=dict(state="idle", world_ready=False))):
            with self.subTest(bad=bad), self.assertRaisesRegex(Inconclusive, "guest.*start fresh games"):
                self.ctx.player_command.side_effect = [self.fresh, self.fresh | bad]
                visit_exit.inn_guest(self.ctx)
        self.ctx.start_session.assert_not_called()
        self.ctx.console_on.assert_not_called()

    def test_a_new_connection_needs_its_own_world_transfer_and_two_way_enet_traffic(self):
        self.assertEqual([], visits.playing_problems(self.live, self.ready, guest=True))
        self.assertEqual([], visits.playing_problems(dict(self.live, player_id=3), self.ready, guest=True))
        for change in (dict(world=18), dict(port=1), dict(request="older join 2468"), dict(transfer=False),
                       dict(state="joining"), dict(world_ready=False)):
            self.assertTrue(visits.playing_problems(dict(self.live, session=self.ready | change), self.ready, guest=True))
        for change in (dict(player_id=1), dict(player=2), dict(player=None), dict(line=dict(self.live["line"], sent=0)),
                       dict(line=dict(self.live["line"], received=0)), dict(line=dict(self.live["line"], online=False))):
            self.assertTrue(visits.playing_problems(self.live | change, self.ready, guest=True))

    def test_disconnected_alone_cannot_prove_a_return_or_a_host_menu(self):
        self.assertEqual([], visits.departed_problems(self.solo, self.ready, menu=False))
        self.assertTrue(visits.departed_problems(self.solo, self.ready, menu=True))
        menu = dict(self.solo, menus=["Main Menu"], session=dict(self.solo["session"], world_ready=False))
        self.assertTrue(visits.departed_problems(menu, self.ready, menu=True))
        del menu["player"]
        self.assertEqual([], visits.departed_problems(menu, self.ready, menu=True))
        self.assertTrue(visits.departed_problems(dict(menu, player_id=1), self.ready, menu=True))
        self.assertTrue(visits.departed_problems(dict(menu, menus=["Main Menu", "Loading Menu"]), self.ready, menu=True))
        self.assertTrue(visits.departed_problems(menu, self.ready, menu=False))
        for change in (dict(world=17), dict(request="old"), dict(transfer=True), dict(world_ready=False),
                       dict(state="ready")):
            self.assertTrue(visits.departed_problems(dict(self.solo, session=self.solo["session"] | change),
                                                self.ready, menu=False))
        for change in (dict(player_id=2), dict(player=None), dict(player=0),
                       dict(menus=["Loading Menu"]), dict(line=dict(online=True))):
            self.assertTrue(visits.departed_problems(self.solo | change, self.ready, menu=False))
        with self.assertRaisesRegex(Missing, "player_id"):
            visits.departed_problems(dict(self.solo, player_id=False), self.ready)

    def test_a_missing_view_before_the_private_load_cannot_finish_the_return(self):
        early = dict(self.solo, ok=True)
        final = dict(early, frames=91)
        rpc = self.ctx.game.return_value.rpc
        rpc.side_effect = [early, dict(lines=[dict(seq=79, text="Local session closed: ")]),
                           None, dict(early, menus=["Loading Menu"]), final,
                           dict(lines=[dict(seq=81, text="Local session closed: ")])]

        def wait(label, observe, timeout, **kwargs):
            for _ in range(3):
                self.assertIsNone(observe())
            return observe()

        self.ctx.wait_for.side_effect = wait
        with patch.object(visit_exit, "log"):
            seen = visit_exit.wait_status(self.ctx, "guest", "returned", lambda s: visits.departed_problems(
                s, self.ready), closed_since=80)
        self.assertEqual(seen, final)
        rpc.assert_called_with({"cmd": "log_trail", "since": 80})

    def test_preserve_the_host_and_distinguish_a_previous_visit_from_the_new_one(self):
        host = dict(id=71, level=1, gold=0)
        previous = dict(id=72, level=9, gold=60)
        guest = dict(id=73, level=12, gold=101)
        records = dict(player=71, characters=[previous, host, guest])

        def problems(counts, **changes):
            return visits.record_problems(dict(records=dict(records, **changes),
                                               counts={key: counts[key] for key in ("level", "gold")}))

        self.assertEqual(problems(guest), [])
        self.assertTrue(problems(host))
        for other in (dict(guest, id=74), dict(previous, id=73), dict(guest, id=0)):
            self.assertTrue(problems(guest, characters=[host, guest, other]))
        self.assertTrue(problems(guest, player=74))

    def test_the_host_world_or_the_other_backup_cannot_pass_as_the_solo_character(self):
        solo = dict(installed=False, name="Prisoner", gold=37, level=9, race=1, base="inn", base_bytes=50,
                    skills="local", perks=[], spells=[], globals=3, worn=2, favorites=0)
        for change in (dict(installed=True), dict(gold=60), dict(level=12), dict(base="host"), dict(skills="prior")):
            self.ctx.player_command.return_value = solo | change
            with self.subTest(change=change), self.assertRaises(AssertionError):
                visit_exit.same_character(self.ctx, "guest", solo, installed=False)
        for records in (dict(player=717, characters=[]), dict(player=0, characters=[dict(id=717)])):
            self.ctx.player_command.return_value = records
            with self.assertRaises(AssertionError):
                visit_exit.solo_records(self.ctx, "guest")

    def test_guest_submits_leave_once_and_host_uses_the_native_menu(self):
        visit_exit.leave(self.ctx, host_menu=False)
        self.ctx.tap_key.assert_called_once_with("guest", ENTER_KEY)
        self.assertEqual(self.ctx.key.call_args_list, [call("guest", ENTER_KEY, True), call("guest", ENTER_KEY, False)])
        self.ctx.type_text.assert_called_once_with("guest", "/leave")
        self.ctx.player_command.assert_not_called()
        visit_exit.leave(self.ctx, host_menu=True)
        self.ctx.player_command.assert_called_once_with("host", {"cmd": "main_menu"})

    def test_the_host_leaving_is_told_apart_from_a_lost_connection(self):
        notice = dict(state="ended", reason="host_left", message="The host ended the session.", visible=True)
        self.assertEqual(visits.ended_notice(notice), [])
        for change in (dict(reason="lost_connection", message="Lost connection to the host."), dict(visible=False)):
            self.assertTrue(visits.ended_notice(notice | change))
        with self.assertRaises(Missing):
            visits.ended_notice(None)


ID = 2**60 + 17
CHICKEN = 0xFF000003


class InnVisits(unittest.TestCase):
    """Two visits over a small model of both games: what each one plays, and what the host has recorded."""

    def setUp(self):
        ctx = self.ctx = Mock(failure=AssertionError, cleanup_errors=[])
        ctx.wait_for.side_effect = self.observe
        sheet = dict(name="Ana", level=1, gold=0, worn=2, favorites=0, globals=3, race=1, base="own", base_bytes=40,
                     skills="own", perks=[[0x0200D83A, 1]], spells=[0x02012CCC], installed=False)
        self.sheets = dict(host=dict(sheet, name="Prisoner"), guest=sheet)
        self.solo, self.kept, self.visiting = None, None, False
        self.host = dict(request="host", state="ready", port=2468, world=17, world_ready=True, transfer=False)
        ctx.start_session.return_value = self.host
        ctx.joins_picking.side_effect = self.join
        ctx.console_on.side_effect = self.console
        ctx.player_command.side_effect = self.answer
        ctx.menus.return_value = {"HUD Menu"}
        ctx.takes_input.return_value = True
        self.records_id = ID
        for name in ("leave", "wait_status"):
            patched = patch.object(visit_exit, name, side_effect=getattr(self, name))
            setattr(self, name + "_calls", patched.start())
            self.addCleanup(patched.stop)
        for target, name in ((visit_exit.population, "fresh"), (visit_exit.arrival, "healthy")):
            patched = patch.object(target, name)
            patched.start()
            self.addCleanup(patched.stop)

    @staticmethod
    def observe(label, predicate, timeout, *, explain=None, **kwargs):
        for _ in range(3):
            if result := predicate():
                return result
        raise AssertionError(f"{label}: {explain() if explain else ''}")

    def console(self, who, command):
        words = command.split()
        if words[0] == "player.setlevel":
            self.sheets[who] = dict(self.sheets[who], level=int(words[1]))
        elif words[0] == "player.additem":
            self.sheets[who] = dict(self.sheets[who], gold=self.sheets[who]["gold"] + int(words[2]))

    def join(self, what, kind, **row):
        self.visiting, self.solo = True, self.sheets["guest"]
        self.sheets["guest"] = dict(self.solo if kind == "bring" else self.kept, installed=True)

    def leave(self, ctx, *, host_menu):
        self.kept, self.visiting = self.sheets["guest"], False
        self.sheets["guest"] = self.solo

    def wait_status(self, ctx, who, label, problems, timeout=20, *, closed_since=None):
        return dict(player_id=2, game=dict(join=dict(
            state="ended", reason="host_left", message="The host ended the session.", visible=True)))

    def answer(self, who, request):
        command = request["cmd"]
        if command == "character":
            return self.sheets[who]
        if command == "save_records":
            if who == "guest" or not self.visiting:
                return dict(player=0, characters=[])
            guest = self.sheets["guest"]
            return dict(player=33, characters=[dict(id=33, level=1, gold=0), dict(
                id=self.records_id, level=guest["level"], gold=guest["gold"])])
        if command == "population":
            inn = [dict(form=visit_exit.population.ORGNAR, base=1, model=True, mode="local", dead=False, root=[1, 2, 3])]
            placed = any("placeatme" in c.args[1] for c in self.ctx.console_on.call_args_list)
            if who == "guest" and placed:
                inn.append(dict(form=CHICKEN, base=visit_exit.population.CHICKEN, model=True, mode="local", dead=False,
                                root=[1, 2, 3]))
            return dict(actors=[dict(a, subject=0) for a in inn])
        return dict(session=dict(self.host, request="join", transfer=True))

    def test_the_second_visit_is_the_first_visitor_and_each_return_the_unsaved_game(self):
        scenario.run(self.ctx)
        self.assertEqual([(c.args[1], c.kwargs) for c in self.ctx.joins_picking.call_args_list],
                         [("bring", dict(name="Ana")), ("kept", dict(key=f"{ID:016x}"))])
        self.assertEqual([c.kwargs["host_menu"] for c in self.leave_calls.call_args_list], [False, True])
        # 37 alone, 23 on the visit, 37 alone again, and 23 more for the visitor who already had 60.
        self.assertEqual((self.solo["level"], self.solo["gold"]), (12, 74))
        self.assertEqual((self.kept["level"], self.kept["gold"]), (9, 83))
        self.assertFalse(self.ctx.cleanup_errors)

    def test_a_return_with_the_visits_gold_fails(self):
        def leave(ctx, *, host_menu):
            self.visiting = False
            self.sheets["guest"] = dict(self.sheets["guest"], installed=False)

        self.leave_calls.side_effect = leave
        with self.assertRaisesRegex(AssertionError, "installed=False.*gold was 60"):
            scenario.run(self.ctx)

    def test_the_host_must_keep_the_visitor_under_the_same_full_id(self):
        guest = visit_exit.inn_guest(self.ctx)
        guest.plays_alone(level=9, gold=37)
        guest.joins_with_solo_character()
        self.assertEqual(guest.identity, ID)
        self.records_id = 17
        with self.assertRaisesRegex(AssertionError, "found .17."):
            guest.earns(23)

    def test_another_chicken_or_a_leftover_copy_is_not_the_own_inn(self):
        guest = visit_exit.inn_guest(self.ctx)
        bird = dict(form=CHICKEN + 1, base=visit_exit.population.CHICKEN, model=True, mode="local", dead=False,
                    root=[1, 2, 3])
        for actors in ([bird], [dict(bird, form=CHICKEN), dict(bird, form=5, base=7, mode="copy")]):
            with self.subTest(actors=actors), patch.object(visit_exit, "_actors", return_value=actors), \
                    self.assertRaisesRegex(AssertionError, "returns without copies"):
                guest._local_chicken()
