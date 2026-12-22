"""Exercise the quest scenarios with observations from their existing command boundaries."""
import unittest
from unittest.mock import Mock, call, patch

from .actions import native_quests
from .checks import Missing, quests
from .common import CR03_QUEST, GOLDEN_CLAW_QUEST, LUTE_QUEST
from .errors import Inconclusive, TestFailure as Failure
from .actions import party_items
from .offline import polls
from .scenarios.items import golden_claw_party_tag
from .scenarios.world import native_quests as scenario


class NativeQuests(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=Failure, wait_for=polls())
        self.ctx.game.return_value.read_status.return_value = {"session": {"world_ready": True}}
        self.ctx.menu_var.return_value = 2  # an item menu's lists are shown

    def test_pick_line_waits_for_the_next_list_even_when_the_last_one_takes_input(self):
        def visible(info):
            return dict(menu=True, speaker=31, speaker_talking=False, options=[dict(topic=20, info=info)],
                        swf=dict(state=1, allow_progress=1, cursor=20, cursor_index=0))
        self.ctx.dialogue.side_effect = [visible(11), visible(12), visible(12), visible(12)]
        native_quests.native_followers.pick_line(self.ctx, "guest", 31, 20, 12)
        self.assertEqual(self.ctx.dialogue.call_args_list, [call("guest")] * 4)  # the last: the confirm's own read
        self.ctx.tap_key.assert_called_once_with("guest", native_quests.ACTIVATE_KEY)

    def test_valdr_must_be_the_host_quest_speaker_before_admission(self):
        host = dict(flags=1, native_roles=[[3, False, native_quests.VALDR]], stage=10, done=[10],
                    player_location=0x1927E)
        with (patch.object(native_quests.population, "fresh"),
              patch.object(native_quests, "guest_speaker") as join,
              patch.object(native_quests, "read") as quests):
            for change in (dict(flags=0), dict(native_roles=[]), dict(native_roles=[[4, False, native_quests.VALDR]]),
                           dict(player_location=0), dict(stage=0), dict(done=[]), dict(done=[10, 20])):
                with self.subTest(change=change), self.assertRaisesRegex(Failure, "host"):
                    quests.return_value = dict(host=host | change, guest=host)
                    native_quests.prepare_valdr(self.ctx)
                join.assert_not_called()

    def test_valdr_staging_waits_for_the_quest_role_and_the_new_stage(self):
        first = dict(flags=1, native_roles=[], stage=0, done=[], player_location=0x1927E)
        ready = first | dict(native_roles=[[3, False, native_quests.VALDR]])
        staged = ready | dict(stage=10, done=[10])
        home = staged | dict(player_location=0)
        rows = [dict(host=row, guest=first) for row in (first, ready, staged, home | dict(stage=0), home)]
        rows.append(dict(host=home, guest=home))
        with (patch.object(native_quests.population, "fresh"),
              patch.object(native_quests, "guest_speaker", return_value=99),
              patch.object(native_quests, "read", side_effect=rows),
              patch.object(native_quests, "potions", side_effect=[(1, 0), (1, 1)]),
              patch.object(native_quests, "guest_record", return_value=1)):
            self.assertEqual(native_quests.prepare_valdr(self.ctx), (99, (1, 1)))
        self.assertEqual(self.ctx.console_on.call_args_list[:3],
                         [call("host", "player.moveto 411B9"), call("host", "coc QASmoke"),
                          call("host", "setstage 376EE 10")])

    def test_alvors_line_requires_the_right_active_alias_and_the_original_offer(self):
        good = dict(flags=1, done=[40], native_roles=[[3, False, native_quests.ALVOR]])
        self.assertFalse(quests.supplies_ready(good, native_quests.ALVOR))
        for changed in (dict(flags=0), dict(done=[]), dict(done=[40, 50]), dict(native_roles=[]),
                        dict(native_roles=[[4, False, native_quests.ALVOR]]),
                        dict(native_roles=[[3, True, native_quests.ALVOR]])):
            self.assertTrue(quests.supplies_ready(good | changed, native_quests.ALVOR))

    def test_guest_choice_follows_the_host_stack_id_after_the_native_frame_returns(self):
        waiting = dict(id=17, state=3, frames=["Actor.ShowGiftMenu", "tif__000d2325.Fragment_1"])
        returning = dict(waiting, state=5, frames=waiting["frames"][1:])
        other = dict(id=23, state=3, frames=["Utility.Wait", "TIF__00001111.Fragment_0"])
        self.ctx.player_command.side_effect = [
            dict(name="Sweet Roll"), dict(stacks=[other, waiting], truncated=False),
            dict(stacks=[returning, other], truncated=False), dict(stacks=[other], truncated=False)]
        self.ctx.menus.side_effect = [{"GiftMenu"}, set()]
        lists = [4, 2]
        self.ctx.menu_var.side_effect = lambda *_: lists.pop(0)
        self.ctx.select_entry.side_effect = lambda *_: self.assertEqual(lists, [], "a key before the lists show")
        native_quests.choose_gift(self.ctx, native_quests.SWEETROLL)
        self.ctx.select_entry.assert_called_once()
        self.assertEqual(self.ctx.player_command.call_args_list, [
            call("guest", {"cmd": "form", "form": native_quests.SWEETROLL})]
            + [call("host", {"cmd": "script_stacks"})] * 3)
        self.assertEqual(self.ctx.tap_key.call_args_list, [
            call("guest", native_quests.ACTIVATE_KEY), call("guest", native_quests.TAB_KEY)])

    def test_gift_stack_identity_is_independent_of_the_dialogue_script_name(self):
        gift = dict(id=17, frames=["Actor.ShowGiftMenu", "CustomQuest.GiveSupplies"])
        other = dict(id=23, frames=["TIF__0002C44F.Fragment_1"])
        self.ctx.player_command.return_value = dict(stacks=[other, gift], truncated=False)
        self.assertEqual(native_quests.host_gift_stack(self.ctx), 17)

    def test_gift_requires_one_identifiable_host_call_before_the_guest_confirms(self):
        gift = dict(id=17, state=3, frames=["Actor.ShowGiftMenu", "TIF__0002C44F.Fragment_1"])
        for rows, truncated, detail in (
                ([], False, "0 stacks"),
                ([dict(gift, id=0)], False, "TIF__0002C44F"),
                ([gift, dict(gift, id=23)], False, "2 stacks"),
                ([gift], True, "truncated=True")):
            self.ctx.player_command.side_effect = [dict(name="Sweet Roll"), dict(stacks=rows, truncated=truncated)]
            with self.subTest(rows=rows), self.assertRaisesRegex(Failure, detail):
                native_quests.choose_gift(self.ctx, native_quests.SWEETROLL)
        self.ctx.tap_key.assert_not_called()

    def test_closed_menu_cannot_hide_a_stranded_host_fragment(self):
        gift = dict(id=31, state=3, frames=["actor.showgiftmenu", "TIF__00040F7E.Fragment_0"])
        stuck = dict(gift, state=5, frames=gift["frames"][1:])
        self.ctx.player_command.side_effect = [dict(name="Potion"), dict(stacks=[gift], truncated=False)] + [
            dict(stacks=[stuck], truncated=False)] * 3
        self.ctx.menus.return_value = set()
        with self.assertRaisesRegex(Failure, "host gift stack 31.*TIF__00040F7E"):
            native_quests.choose_gift(self.ctx, native_quests.HEALING)
        self.ctx.tap_key.assert_called_once_with("guest", native_quests.ACTIVATE_KEY)

    def test_the_supplies_line_needs_a_transfer_even_when_its_begin_fragment_ran(self):
        row = dict(host=dict(done=[40, 47], fragments=1), guest=dict(done=[40, 47], fragments=0),
                   counts=(2, 6, 2), recorded=6, copied=2)
        before = (2, 5, 3)
        self.assertFalse(quests.transfer(row, before, supplies=True))
        for changed in (dict(recorded=5), dict(copied=0), dict(copied=3),
                        *(dict(counts=counts, copied=counts[2])
                          for counts in (before, (3, 5, 2), (2, 6, 3), (2, 7, 2))),
                        dict(guest=dict(done=[40], fragments=0)), dict(guest=dict(done=[40, 47], fragments=1)),
                        dict(host=dict(done=[40], fragments=1))):
            with self.subTest(changed=changed):
                self.assertTrue(quests.transfer(row | changed, before, supplies=True))
        for lost in (dict(copied=None), dict(counts=(2, 6, None))):
            with self.subTest(lost=lost), self.assertRaises(Missing):
                quests.transfer(row | lost, before, supplies=True)

    def test_guest_gift_requires_one_potion_and_the_host_to_finish_the_line(self):
        row = dict(host=dict(done=[10, 20], fragments=1), guest=dict(done=[10, 20], fragments=0),
                   counts=(4, 1), recorded=1)
        self.assertFalse(quests.transfer(row, (4, 2)))
        for changed in (dict(recorded=2), *(dict(counts=counts, recorded=counts[1])
                                            for counts in ((3, 2), (3, 1), (4, 2), (4, 0))),
                        dict(guest=dict(done=[10], fragments=0)), dict(guest=dict(done=[10, 20], fragments=1)),
                        dict(host=dict(done=[10], fragments=1))):
            with self.subTest(changed=changed):
                self.assertTrue(quests.transfer(row | changed, (4, 2)))
        with self.assertRaises(Missing):
            quests.transfer(row | dict(counts=(4, None)), (4, 2))

class Games:
    """Two journals that answer the scenario's own console, script and status commands."""

    FORMS = {"BardsCollegeLute": LUTE_QUEST, "MS13": GOLDEN_CLAW_QUEST, "CR03": CR03_QUEST}

    def __init__(self):
        self.ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        self.ctx.game.return_value.read_status.return_value = dict(session=dict(world_ready=True))
        self.ctx.console_on.side_effect = self.console
        self.ctx.script_answer.side_effect = self.script
        self.ctx.player_command.side_effect = self.status
        self.joined, self.rolls, self.actions, self.broken = False, 0, [], {}
        self.record, self.own, self.delivered, self.adds = 3, 3, True, True  # the guest's sweet rolls, as both see them
        self.ctx.item_count.side_effect = lambda who, holder, item: self.own
        self.rows = {who: {form: self.empty() for form in self.FORMS.values()} for who in ("host", "guest")}

    @staticmethod
    def empty():
        return dict(flags=0, stage=0, done=[], objectives=[], roles=[], history=[], listed=0,
                    stages=0, skipped=0, fragments=0)

    def stage(self, form, stage):
        row = self.rows["host"][form]
        row.update(flags=row["flags"] | 1, stage=stage, done=row["done"] + [stage], objectives=[[stage, 1]],
                   listed=1, history=row["history"] + [[stage, 0]])
        row["stages"] += 1
        row["fragments"] += 1
        if self.joined:
            self.rows["guest"][form]["stages"] += 1
            self.rows["guest"][form]["skipped"] += 1

    def share(self):
        for form, row in self.rows["host"].items():
            self.rows["guest"][form].update({key: row[key] for key in (
                "flags", "stage", "done", "objectives", "roles", "history", "listed")})

    def join(self, ctx):
        self.joined = True
        self.actions.append("join")
        self.share()

    def console(self, who, line):
        self.actions.append((who, line))
        if who == "guest":
            if self.adds and line.startswith("player.additem"):
                self.own += 1
                self.record += self.delivered
            elif line.startswith("player.removeitem"):
                self.own -= 1
                self.record -= 1
            return
        command, name, *stage = line.split()
        form = self.FORMS[name]
        row = self.rows["host"][form]
        if command == "setstage":
            self.stage(form, int(stage[0]))
        elif command == "startquest":
            self.rolls += 1
            row.update(flags=1, roles=[[3, False, 98 + self.rolls]])
        elif command == "stopquest":
            row.update(flags=0, roles=[])
        elif command == "completequest":
            row.update(flags=3, objectives=[[index, 3] for index, _ in row["objectives"]])
        else:
            row.update({key: value for key, value in self.empty().items()
                        if key not in ("stages", "skipped", "fragments")})
        if self.joined:
            self.share()

    def script(self, who, klass, function, args, on):
        # A guest's world script is no personal stage request: only the host's sets the stage.
        self.actions.append((who, f"{klass}.{function} {args[0]}"))
        if who == "host":
            self.stage(on, args[0])
            self.share()

    def status(self, who, request):
        if request.get("cmd") == "guest_item_count":
            return dict(count=self.record)  # None: the guest is unavailable
        if request.get("stop"):
            self.actions.append((who, "stop"))
            return {}
        if request.get("arm"):
            for row in self.rows[who].values():
                row.update(stages=0, skipped=0, fragments=0)
        row = dict(self.rows[who][request["quest"]])
        actor, after, change = self.broken.get(request["quest"], (None, None, None))
        return row | change if who == actor and after in self.actions else row

    def play(self, launch=None):
        with patch.object(native_quests.population, "fresh"), patch.object(scenario, "connect", self.join):
            (launch or scenario.run)(self.ctx)


class QuestScenario(unittest.TestCase):
    ATTEMPT = ("guest", "setstage BardsCollegeLute 20")
    SHOWN = ("host", "setstage BardsCollegeLute 20")
    FINISHED = ("host", "completequest BardsCollegeLute")
    SCRIPT = ("guest", "Quest.SetCurrentStageID 15")
    HOST_SCRIPT = ("host", "Quest.SetCurrentStageID 15")
    ROUND_TRIP = [("guest", "player.additem 64B3D 1"), ("guest", "player.removeitem 64B3D 1")]

    def test_each_input_is_sent_once_in_the_players_order(self):
        games = Games()
        games.play()
        lute, claw, job = "BardsCollegeLute", "MS13", "CR03"
        self.assertEqual(games.actions, [
            ("host", f"resetquest {lute}"), ("host", f"setstage {lute} 15"),
            ("host", f"startquest {claw}"), ("host", f"completequest {claw}"),
            ("host", f"stopquest {job}"), ("host", f"startquest {job}"), "join",
            self.ATTEMPT, self.SHOWN, self.FINISHED, ("host", f"resetquest {lute}"),
            self.SCRIPT, *self.ROUND_TRIP, self.HOST_SCRIPT, ("host", f"resetquest {lute}"),
            ("host", f"stopquest {job}"), ("host", "stop"), ("guest", "stop")])
        self.assertEqual(games.ctx.cleanup_errors, [])

    def test_the_second_launch_starts_the_job_once_after_the_join(self):
        # Skyrim leaves CR03 in StageWait when it starts again in the same process, vanilla too: one start a launch.
        self.assertEqual([launch.name for launch in scenario.ROUNDS], ["native-quests-job-in-session"])
        games = Games()
        games.play(scenario.job_starts_in_session)
        self.assertEqual(games.actions, ["join", ("host", "startquest CR03"), ("host", "stopquest CR03"),
                                         ("host", "stop"), ("guest", "stop")])
        for after, change, label in (
                (("host", "startquest CR03"), dict(roles=[]), "the guest takes the host's random targets"),
                (("host", "startquest CR03"), dict(roles=[[3, False, 5]]), "the guest takes the host's random targets"),
                (("host", "stopquest CR03"), dict(flags=1), "stopped in both journals")):
            games = Games()
            games.broken[CR03_QUEST] = ("guest", after, change)
            with self.subTest(after=after, change=change), self.assertRaisesRegex(Failure, label):
                games.play(scenario.job_starts_in_session)
            self.assertEqual(games.actions[-2:], [("host", "stop"), ("guest", "stop")])

    def broken(self, quest, after, change, label, who="guest"):
        games = Games()
        games.broken[quest] = (who, after, change)
        with self.subTest(after=after, change=change), self.assertRaisesRegex(Failure, label) as caught:
            games.play()
        self.assertEqual(games.actions[-2:], [("host", "stop"), ("guest", "stop")])
        return caught.exception

    def test_wrong_journals_fail_the_step_that_shows_them(self):
        for quest, after, change, label in (
                (LUTE_QUEST, "join", dict(stage=0), "joins at stage 15"),
                (LUTE_QUEST, "join", dict(done=[]), "joins at stage 15"),
                (LUTE_QUEST, "join", dict(objectives=[]), "joins at stage 15"),
                (LUTE_QUEST, "join", dict(fragments=1), "joins at stage 15"),
                (GOLDEN_CLAW_QUEST, "join", dict(flags=1), "MS13: the guest joins with it completed"),
                (GOLDEN_CLAW_QUEST, "join", dict(stages=1), "MS13: the guest joins with it completed"),
                (CR03_QUEST, "join", dict(roles=[[3, False, 5]]), "joins with the host's random targets"),
                (LUTE_QUEST, self.ATTEMPT, dict(stage=20), "cannot advance"),
                (LUTE_QUEST, self.SHOWN, dict(listed=0), "show the objective"),
                (LUTE_QUEST, self.FINISHED, dict(flags=1), "completed in both"),
                (LUTE_QUEST, self.SCRIPT, dict(stage=15, done=[15]), "a guest's world script leaves both journals"),
                (LUTE_QUEST, self.SCRIPT, dict(fragments=1), "a guest's world script leaves both journals"),
                (LUTE_QUEST, self.HOST_SCRIPT, dict(fragments=1), "the host's world script sets the stage once")):
            self.assertEqual(self.broken(quest, after, change, label).verdict, "FAIL")

    def test_a_guest_world_script_s_stage_reaches_neither_journal_and_the_host_s_runs_once(self):
        for after, change, label in ((self.SCRIPT, dict(fragments=1), "leaves both journals reset"),
                                     (self.HOST_SCRIPT, dict(fragments=0), "host fragments 0, expected 1"),
                                     (self.HOST_SCRIPT, dict(fragments=2), "host fragments 2, expected 1")):
            self.assertEqual(self.broken(LUTE_QUEST, after, change, label, who="host").verdict, "FAIL")

    def test_the_guest_s_call_is_proven_handled_by_a_later_round_trip(self):
        games = Games()
        games.delivered = False  # the host never records the guest's later sweet roll: no proof, no verdict
        with self.assertRaisesRegex(Inconclusive, "the host records the guest's later sweet roll"):
            games.play()
        self.assertIn(("guest", "player.removeitem 64B3D 1"), games.actions)
        self.assertEqual(games.own, 3)  # its own roll taken back, the 3 it had kept

    def test_an_unavailable_record_or_a_roll_never_added_removes_nothing(self):
        for setup, label in ((dict(record=None), "the host.s record of the guest.s sweet rolls"), (dict(adds=False), "holds its added")):
            games = Games()
            games.__dict__.update(setup)
            with self.subTest(setup=setup), self.assertRaisesRegex(Inconclusive, label):
                games.play()
            self.assertNotIn(("guest", "player.removeitem 64B3D 1"), games.actions)
            self.assertEqual(games.own, 3)

    def test_unreadable_journals_are_inconclusive(self):
        for after, change in (("join", dict(objectives=None)), (self.ATTEMPT, dict(stages=None)),
                              (self.SHOWN, dict(listed=None)), (self.SCRIPT, dict(fragments=None))):
            self.assertEqual(self.broken(LUTE_QUEST, after, change, "BardsCollegeLute").verdict, "INCONCLUSIVE")

    def test_a_guest_already_at_the_hosts_state_cannot_prove_the_join(self):
        completed = dict(flags=3, roles=[[3, False, 99]])
        error = self.broken(GOLDEN_CLAW_QUEST, ("host", "completequest MS13"), completed, "already has")
        self.assertIsInstance(error, Inconclusive)

    def test_reset_must_also_clear_the_stage_a_guest_script_set(self):
        left = dict(Games.empty(), done=[15])
        self.assertIn("15 in host done", " ".join(quests.reset(dict(host=left, guest=left))))
        with self.assertRaises(Missing):
            quests.reset(dict(host=dict(left, done=None), guest=left))


class ArvelsJournal(unittest.TestCase):
    book = dict(item=party_items.ARVELS_JOURNAL, name="[Q] Arvel's Journal", count=1)
    claw = dict(item=party_items.GOLDEN_CLAW, name="[Q] Golden Claw", count=1)

    def loot(self, guest_stacks, count=1, *, host_stacks=None):
        ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        ctx.player_copy.side_effect = AssertionError("A visual copy is not a player inventory")
        bags = {"host": [self.book] if host_stacks is None else host_stacks, "guest": guest_stacks}
        ctx.item_stacks.side_effect = lambda game: [self.claw, *bags[game]]
        ctx.item_count.side_effect = lambda game, holder, item: 0 if not ctx.take.called else (
            count if game == "guest" and item == party_items.ARVELS_JOURNAL else 1)
        ctx.player_command.side_effect = lambda game, request: dict(count=int(ctx.take.called))
        # The host sets 10 and 30. Finding the claw sets 40.
        ctx.quest_stage.side_effect = lambda game, quest: 40 if ctx.take.called else [
            int(c.args[1].split()[-1]) for c in ctx.console_on.call_args_list if "setstage" in c.args[1]][-1]
        golden_claw_party_tag.run(ctx)
        self.assertEqual(ctx.cleanup_errors, [])
        return ctx

    def test_both_local_bags_and_the_real_host_alias_are_required(self):
        ctx = self.loot([self.book])
        ctx.take.assert_called_once_with("client", "arvel")
        ctx.expect_stack_extra.assert_called_with("host", 0x14, party_items.ARVELS_JOURNAL, party_items.ALIAS_EXTRA)
        self.assertEqual({call.args for call in ctx.item_stacks.call_args_list}, {("host",), ("guest",)})
        with self.assertRaisesRegex(Failure, "Arvel's Journal"):
            self.loot([self.book], host_stacks=[dict(self.book, name="")])

    def test_already_held_journal_cannot_prove_a_new_transfer(self):
        ctx = Mock(failure=Failure, wait_for=polls())
        ctx.item_count.side_effect = lambda game, holder, item: int(item == party_items.ARVELS_JOURNAL)
        ctx.player_command.side_effect = lambda game, request: dict(
            count=int(request["item"] == party_items.ARVELS_JOURNAL))
        with self.assertRaisesRegex(Failure, f"neither player starts with {party_items.ARVELS_JOURNAL:X}"):
            golden_claw_party_tag.run(ctx)
        ctx.take.assert_not_called()
        ctx.console_on.assert_not_called()

    def test_missing_duplicate_or_mistagged_guest_journal_fails(self):
        for stacks, count in (([], 0), ([self.book], None), ([self.book], 2),
                              ([dict(self.book, name="[Q] Other")], 1), ([dict(self.book, count=2)], 2),
                              ([self.book, dict(self.book, name="")], 2)):
            with self.subTest(stacks=stacks, count=count), self.assertRaisesRegex(Failure, "Arvel's Journal"):
                self.loot(stacks, count)


class WorldScriptStage(unittest.TestCase):
    def test_a_reset_journal_has_stage_0_on_both_games_and_no_fragment(self):
        row = Games.empty()
        rows = dict(host=dict(row), guest=dict(row))
        self.assertEqual(quests.guest_world_script_ignored(rows), [])
        for who in ("host", "guest"):
            changed = dict(rows, **{who: dict(row, stage=15)})  # current stage set, nothing done: still not reset
            self.assertIn(f"{who} stage 15, expected 0", quests.guest_world_script_ignored(changed))

    def test_the_dungeon_reads_the_fragment_runs_its_reset_armed(self):
        # quest_status.fragments counts only while quest_status is armed; reset_lute_quest arms quest_fragments.
        from .actions import dungeon
        ctx = Mock()
        ctx.quest_fragments.side_effect = lambda who, quest: dict(host=1, guest=0)[who]
        row = dict(Games.empty(), fragments=0)
        with patch.object(dungeon, "journals", return_value=dict(host=row, guest=row)):
            rows = dungeon.DungeonTrip(ctx).fragment_runs()
        self.assertEqual((rows["host"]["fragments"], rows["guest"]["fragments"]), (1, 0))
        self.assertIn("host fragments 1, expected 0", quests.guest_world_script_ignored(rows))
