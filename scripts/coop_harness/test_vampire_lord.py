"""Synthetic harness observations for the optional Dawnguard scene."""
import unittest
from unittest.mock import Mock, call, patch

from .actions import personal_scripts as curse, vampire_lord as lord, visit_exit
from .actions.magic import script_frames
from .checks import Missing, magic
from .checks.magic import GARMENT
from .errors import Inconclusive, TestFailure as Failure
from .offline import polls
from .scenarios.combat import guest_vampire_lord, personal_scripts


ORIGINAL = {"host": 0x13746, "guest": 0x13740}


def sample(state=None):
    def actor(name, spot):
        return dict(visible=True, cell=lord.native_pairs.HALL, position=spot, race=ORIGINAL[name], worn=[])

    host = dict(actor("host", lord.OBSERVER), stage=None, levitation=0)
    guest = dict(actor("guest", lord.STAGE), stage=None, levitation=0)
    copy = dict(actor("guest", lord.STAGE), view={"on_screen": True})
    if state:
        hover = state == lord.HOVER
        guest.update(stage=10, levitation=2 if hover else 1)
        for row in (guest, copy):
            row.update(race=lord.LORD, worn=[GARMENT], states=[state], foot=7002 if hover else 6984)
    return dict(host=host, guest=guest, copy=copy)


def problems(rows, state=None, ground=None):
    return magic.vampire(rows, ORIGINAL, lord.native_pairs.HALL, state, ground)


class VampireLord(unittest.TestCase):
    def test_follows_the_guest_through_replacement_without_guessing_by_race(self):
        actor = dict(role="copy", player=True, mod={"session_id": (1 << 32) | 2})
        host = {"world": {"20": {}, "101": actor, "102": dict(actor, player=False),
                          "103": dict(actor, mod={"session_id": (1 << 32) | 3})}}
        self.assertEqual(lord.guest_copy(host, 2), 101)
        host["world"]["104"] = actor
        self.assertIsNone(lord.guest_copy(host, 2))
        del host["world"]["101"]
        self.assertEqual(lord.guest_copy(host, 2), 104)

    def test_wait_for_a_complete_vm_read_after_the_transform_event(self):
        game = Mock()
        waiting = {"frames": ["Utility.Wait", "DLC1VampireTransformVisual.OnEffectStart"]}
        game.rpc.side_effect = [dict(ok=False), dict(ok=True, truncated=True, stacks=[]),
                                dict(ok=True, truncated=False, stacks=[waiting]),
                                dict(ok=True, truncated=False, stacks=[])]
        prefix = "DLC1VampireTransformVisual"
        with self.assertRaises(Inconclusive):
            script_frames(game, prefix)
        with self.assertRaises(Missing):
            magic.script_finished(script_frames(game, prefix), prefix)
        self.assertTrue(magic.script_finished(script_frames(game, prefix), prefix))
        self.assertFalse(magic.script_finished(script_frames(game, prefix), prefix))

    def test_race_and_naked_skin_do_not_prove_clothing(self):
        rows = sample(lord.GROUND)
        self.assertFalse(problems(rows, lord.GROUND))
        for who, change in (("guest", dict(worn=[])), ("copy", dict(worn=[0x020023F5])),
                            ("copy", dict(view={"on_screen": False})), ("host", dict(stage=10))):
            with self.subTest(who=who, change=change):
                rows = sample(lord.GROUND)
                rows[who].update(change)
                self.assertTrue(problems(rows, lord.GROUND))

    def test_the_first_hover_requires_both_active_poses_before_landing(self):
        rows = sample(lord.HOVER)
        self.assertFalse(problems(rows, lord.HOVER))
        for who in ("guest", "copy"):
            with self.subTest(who=who):
                rows = sample(lord.HOVER)
                rows[who]["states"] = []
                self.assertTrue(problems(rows, lord.HOVER))
                rows = sample(lord.HOVER)
                rows[who]["foot"] = None
                with self.assertRaises(Missing):
                    problems(rows, lord.HOVER)

    def test_active_hover_and_foot_lift_are_both_required(self):
        ground = sample(lord.GROUND)
        rows = sample(lord.HOVER)
        self.assertFalse(problems(rows, lord.HOVER, ground))
        game = Mock()
        game.rpc.side_effect = [
            {"machines": [dict(name="H2HBehavior", active=False, state=lord.HOVER),
                          dict(name="H2HBehavior", active=True, state=lord.GROUND, template_state=lord.HOVER)]},
            {"nodes": [dict(name="NPC L Foot [Lft ]", drawn=True, world=[700, 2048, 7002])]}]
        rows["copy"].update(lord.pose(game, 104))
        self.assertEqual(rows["copy"]["states"], [lord.GROUND])
        self.assertTrue(problems(rows, lord.HOVER, ground))
        rows = sample(lord.HOVER)
        rows["copy"]["position"] = (700, 2048, 6996)  # The entire actor went up by 18.
        self.assertTrue(problems(rows, lord.HOVER, ground))

    def test_both_return_to_the_original_guest_race_without_the_garment(self):
        self.assertFalse(problems(sample()))
        for who, change in (("guest", dict(stage=100)), ("copy", dict(race=ORIGINAL["host"])),
                            ("copy", dict(worn=[GARMENT])), ("host", dict(levitation=2))):
            with self.subTest(who=who, change=change):
                rows = sample()
                rows[who].update(change)
                self.assertTrue(problems(rows))

    def story(self, *, broken=None, first_lift=True):
        """Run the staged change with the powers and observations recorded in order."""
        steps = []
        ctx = Mock(cleanup_errors=[], failure=Failure)
        ctx.console_on.side_effect = lambda who, line: steps.append(line)
        ctx.tap.side_effect = lambda who, button: steps.append(button)

        def observe(_, label, state=None, *args, **options):
            steps.append(label)
            if label == broken:
                raise Failure(label)
            rows = sample(state)
            if label == "first-hover" and not first_lift:
                rows["copy"]["foot"] = sample(lord.GROUND)["copy"]["foot"]
            return rows

        with patch.object(lord, "prepare_stage", return_value=(7, ORIGINAL)), \
                patch.object(lord, "use_power", side_effect=lambda ctx, power: steps.append(power)), \
                patch.object(lord, "start_tracking"), patch.object(lord.VampireLord, "observe", observe):
            if broken:
                with self.assertRaisesRegex(Failure, broken):
                    guest_vampire_lord.run(ctx)
            else:
                guest_vampire_lord.run(ctx)
        return steps

    def test_the_guest_turns_back_once_even_when_the_hover_fails(self):
        learn, forget = (f"player.{verb}spell {lord.CHANGE:X}" for verb in ("add", "remove"))
        whole = ["before", learn, lord.CHANGE, "first-hover", "sneak", "grounded", "sneak", "hover",
                 lord.REVERT, "human", forget]
        self.assertEqual(self.story(), whole)
        self.assertEqual(self.story(broken="first-hover"), whole[:4] + whole[-3:])
        self.assertEqual(self.story(broken="hover"), whole)
        self.assertEqual(self.story(broken="human"), whole)

    def test_first_hover_also_has_to_lift_the_copy_off_the_floor(self):
        with self.assertRaisesRegex(Failure, "copy foot rose"):
            self.story(first_lift=False)


class Party:
    """Two games in the inn. The guest's forgets everything when its process ends, only the host keeps its character."""

    KEPT, MORTAL, VAMPIRE = 0x2A, 3, 5

    def __init__(self, *, returning=None, host_turns=None):
        self.returning, self.host_turns = returning or {}, host_turns
        self.host, self.solo = (dict(race=race, stage=0, days=0, sick=False, timer=False) for race in (2, self.MORTAL))
        self.guest, self.kept, self.place, self.seat = dict(self.solo), None, "solo", 1
        self.hosting, self.session, self.steps = False, dict(state="idle", world_ready=True), []
        self.ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        self.ctx.game.side_effect = lambda who: Mock(rpc=lambda request: self.answer(who, request))
        self.ctx.player_command.side_effect = self.answer
        self.ctx.game_process.side_effect = dict(host=11, guest=12).get
        self.ctx.log_mark.return_value = 1
        for name in ("start_session", "console_on", "type_text", "restart_client_at_main_menu", "joins_picking"):
            getattr(self.ctx, name).side_effect = getattr(self, name)

    def answer(self, who, request):
        return dict(ok=True) | getattr(self, request["cmd"])(who)

    def character(self, who):
        person = getattr(self, who)
        if person is None:
            return dict(ok=False)
        stage = person["stage"]
        return dict(race=person["race"], vampire_stage=stage, player_is_vampire=int(stage > 0), days_since_feed=person["days"],
                    perks=[[0x0200D83A, 1]], spells=[0x02012CCC, *curse.ABILITIES[stage - 1:stage]])

    def status(self, who):
        online = self.hosting if who == "host" else self.place == "visiting"
        session = dict(request="host", port=7, world=1, state="ready", world_ready=True, transfer=False)
        if who == "guest":
            session = self.session
        elif not self.hosting:
            session = dict(state="idle", world_ready=True)
        return dict(player_id=0 if not online else 1 if who == "host" else self.seat, player=dict(has_3d=True), session=session,
                    boot=dict(command=f"coc {curse.INN}"), line=dict(online=online, sent=1, received=1), menus=["HUD Menu"],
                    game=dict(time=dict(scale=20)))

    def death_status(self, who):
        return dict(active=[curse.SANGUINARE_VAMPIRIS] if self.guest["sick"] else [])

    def save_records(self, who):
        if not self.hosting:
            return dict(player=0, characters=[])
        guest = self.guest if self.place == "visiting" else self.kept
        return dict(player=1, characters=[dict(id=1, vampire_stage=self.host["stage"]),
                                          dict(id=self.KEPT, vampire_stage=guest["stage"])])

    def population(self, who):
        ready = dict.fromkeys(("model", "ready", "looks", "outfit", "hands", "state", "process"), True)
        return dict(actors=[dict(ready, subject=(1 << 32) | self.seat, mode="copy", dead=False, root=[0, 0, 0],
                                 registration=8, graph_tick=9, race=self.guest["race"])])

    def log_trail(self, who):
        return dict(lines=[dict(seq=2, text="Local session closed: left")])

    def arrives(self, request):
        self.place, self.seat = "visiting", self.seat + 1
        self.session = dict(request=request, port=7, world=1, state="ready", world_ready=True, transfer=True)

    def start_session(self, command, _game):
        if command == "":
            self.hosting = True
            return self.status("host")["session"]
        self.steps.append(command)
        self.arrives(command)
        return self.session

    def type_text(self, who, text):
        self.steps.append(text)
        self.kept, self.guest, self.place = self.guest, dict(self.solo), "solo"
        self.session = dict(self.session, state="disconnected", world=0, transfer=False)

    def restart_client_at_main_menu(self):
        self.steps.append("new process")
        self.guest, self.place, self.session = None, "menu", {}

    def joins_picking(self, what, kind, key):
        self.steps.append((self.place, kind, key))
        if int(key, 16) != self.KEPT:
            raise Failure(f"no kept character {key}")
        self.guest = self.kept | self.returning
        self.arrives("picked")
        if self.host_turns == "rejoin":
            self.host["stage"] = 1

    def console_on(self, who, line):
        guest = self.guest
        if line == f"player.addspell {curse.SANGUINARE_VAMPIRIS:X}":
            guest["sick"] = True
        elif line == "set timescale to 10000" and guest["sick"]:
            guest.update(sick=False, race=self.VAMPIRE, stage=1, timer=True)
            if self.host_turns == "bite":
                self.host.update(stage=1)
        elif line == "set timescale to 10000" and guest["timer"]:
            guest.update(stage=2, days=1.5)
        elif line == "setstage VC01 200":
            guest.update(race=self.MORTAL, stage=0, timer=False)


class Vampirism(unittest.TestCase):
    def play(self, **changes):
        party = Party(**changes)
        with patch.object(curse, "SKYRIM_VERSION", "1.7.104.0"), patch.object(curse, "log"), patch.object(visit_exit, "log"):
            personal_scripts.run(party.ctx)
        return party

    def test_the_kept_vampire_returns_to_a_new_process_and_is_cured(self):
        party = self.play()
        self.assertEqual(party.steps, ["join 7", "/leave", "new process", ("menu", "kept", "000000000000002a")])
        self.assertEqual((party.guest["race"], party.guest["stage"], party.seat), (party.MORTAL, 0, 3))
        self.assertEqual(party.ctx.console_on.call_args_list.count(call("host", "set timescale to 20")), 2)

    def test_a_guest_back_without_its_race_stage_or_timer_fails(self):
        for lost, error in ((dict(race=Party.MORTAL), "same vampire returns.*race"),
                            (dict(stage=0), "same vampire returns.*VampireStatus"),
                            (dict(timer=False), "restored timer fires.*VampireStatus")):
            with self.subTest(lost=lost), self.assertRaisesRegex(Failure, error):
                self.play(returning=lost)

    def test_the_host_must_stay_mortal_at_the_bite_and_when_the_guest_returns(self):
        # The cure would hide a host that turned while the guest came back.
        for when, error in (("bite", "stage 1.*host saved stage"), ("rejoin", "host stays mortal.*VampireStatus")):
            with self.subTest(when=when), self.assertRaisesRegex(Failure, error):
                self.play(host_turns=when)

    def test_the_solo_game_must_still_be_mortal_before_it_ends(self):
        party = Party()
        party.solo.update(race=Party.VAMPIRE)
        with patch.object(visit_exit, "log"), self.assertRaisesRegex(Failure, "preceding solo game stays mortal.*race"):
            guest = curse.VampireGuest(party.ctx, party.start_session("", None), dict(host=2, guest=Party.MORTAL))
            guest.first_visit()
            guest.leaves()
        party.ctx.restart_client_at_main_menu.assert_not_called()
