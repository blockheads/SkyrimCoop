"""Check the observations used by the native scenarios with scripted replies."""
import unittest
from unittest.mock import Mock, call, patch

from .actions.repro import ReproActions
from .errors import TestFailure as Failure
from .registrations import register_flows
from .registry import Registry
from .scenarios import party_conditions, party_save


def wait(label, observe, timeout, *, explain=None):
    for _ in range(3):
        if result := observe():
            return result
    raise Failure(f"{label} after {timeout}s: {explain() if explain else ''}")


class LiveOracles(unittest.TestCase):
    def setUp(self):
        self.ctx = Mock(failure=Failure, wait_for=wait)

    def test_party_save_starts_with_the_full_native_refusal_report(self):
        reasons = ("guest_save", "guest_load", "unsettled", "busy", "native_failure", "record_failure",
                   "missing_record", "cleaning_up", "question")
        counts = {reason: dict(total=0, autosaves=0) for reason in reasons}
        self.ctx.player_command.return_value = {"session": {"save_refusals": counts}}
        with patch.object(party_save, "log"):
            party_save.refusals(self.ctx, 0)
            counts["cleaning_up"]["total"] = 1
            with self.assertRaises(Failure):
                party_save.refusals(self.ctx, 0)

    def test_package_checks_a_guest_alone_then_neither_player_in_range(self):
        registry = Registry()
        register_flows(registry)
        flow = registry["party-conditions"]
        self.assertEqual(flow.fixture, "loaded")
        subject = {"actors": [{"form": 41, "position": [100, 0, 0]}]}
        near = dict(ready=True, host=1100, guests=[dict(distance=200)], near=True, far=False)
        far = dict(near, guests=[dict(distance=1250)], near=False, far=True)
        self.ctx.player_command.side_effect = [subject, dict(ready=False), near, subject, dict(far, far=None), far]
        with (patch.object(party_conditions.population, "fresh") as fresh,
              patch.object(party_conditions.pickup, "connect"),
              patch.object(party_conditions.native_followers, "spawn", return_value={"host": 41}),
              patch.object(party_conditions, "log")):
            flow.run(self.ctx)
        fresh.assert_called_once_with(self.ctx, "Riverwood")
        self.assertEqual(self.ctx.console_on.call_args_list, [
            call("host", "player.setpos x 1200"), call("guest", "player.setpos x 1350")])
        self.assertEqual(self.ctx.player_command.call_args_list.count(
            call("host", {"cmd": "package_condition", "actor": 41})), 4)

    def test_golden_claw_waits_for_the_guest_without_replaying_the_take(self):
        self.ctx.quest_stage.side_effect = [40, 30, 40, 40]
        result = ReproActions.expect(self.ctx, "39645", "stage", value=[40], seconds=10)
        self.assertEqual(result, {"stages": {"host": 40, "guest": 40}})
        self.assertEqual(self.ctx.quest_stage.call_args_list, [call("", 0x39645), call("client", 0x39645)] * 2)
        self.ctx.console_on.assert_not_called()

    def test_both_games_must_be_at_the_stage_in_the_same_poll(self):
        self.ctx.quest_stage.side_effect = [40, 30, 50, 40, 50, 40]
        with self.assertRaisesRegex(Failure, "10s.*host.*50.*guest.*40"):
            ReproActions.expect(self.ctx, "39645", "stage", value=[40], seconds=10)

    def test_editor_id_without_a_wait_still_checks_both_games_immediately(self):
        self.ctx.console_on.side_effect = [[">> 10.00"], [">> 0.00"]]
        with self.assertRaisesRegex(Failure, "FreeformRiverwood01.*guest.*0"):
            ReproActions.expect(self.ctx, "FreeformRiverwood01", "stage", value=[10])
        self.ctx.quest_stage.assert_not_called()
