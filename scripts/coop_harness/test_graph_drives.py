"""Graph replay comparisons use recording updates, independent of poll order and local form IDs."""
import unittest
from unittest.mock import Mock, call, patch

from .actions.input import InputActions
from .actions.repro import ReproActions
from .errors import TestFailure as Failure
from .objects import AnimTrace
from .scenarios import dialogue


def stream(role, form, last, *samples, actor="100:2:4", playing=True):
    return dict(role=role, form=form, actor=actor, last=last, hashes=list(samples), on_stream=playing)


def take(*rows):
    return dict(ok=True, actors=list(rows))


class CounterRecovery(unittest.TestCase):
    def test_requires_the_same_owner_and_progress_after_the_interruption(self):
        before = stream("owner", dialogue.LUCAN, 100)
        owner = dict(before, last=140)
        copy = stream("copy", 432, 120)
        self.assertEqual(dialogue.counter_pair([owner], [copy], before), (owner, copy))
        for changed in (dict(last=100), dict(role="owner"), dict(on_stream=False), dict(actor="100:3:4")):
            self.assertIsNone(dialogue.counter_pair([owner], [dict(copy, **changed)], before))
        self.assertIsNone(dialogue.counter_pair([before], [copy], before))
        self.assertIsNone(dialogue.counter_pair([dict(owner, actor="100:2:5")], [dict(copy, actor="100:2:5")], before))

    def test_rejoin_reacquires_the_copy_even_if_another_actor_reuses_its_form(self):
        def once(label, step, timeout):
            value = step()
            self.assertTrue(value, label)
            return value

        ctx = Mock(wait_for=once, failure=Failure)
        visit = dict(port=5010, world=28)
        ctx.player_command.side_effect = [
            dict(session=visit), dict(gold=11, level=3),
            dict(player=7, characters=[dict(id=7), dict(id=33, gold=11, level=3)]),
            dict(ok=True)]
        ctx.start_session.return_value = visit
        owner = stream("owner", dialogue.LUCAN, 100)
        copy = stream("copy", 201, 91)
        reused = dict(copy, actor="101:2:4")
        ctx.graph_stream.side_effect = [take(owner), take(copy), take(reused), take(dict(owner, last=110)),
                                        take(dict(owner, last=140)), take(reused, dict(copy, form=309, last=135))]
        with patch.object(dialogue.visit_exit, "wait_status"), patch.object(dialogue, "AnimTrace") as trace:
            trace.return_value.__enter__.return_value.entries = [
                dict(game=game, kind="clips", clips=[dialogue.COUNTER_CROSSED]) for game in ("client", "")]
            self.assertEqual(dialogue.rejoin_at_counter(ctx), 309)
        ctx.player_command.assert_called_with("guest", {"cmd": "disconnect"})
        ctx.start_session.assert_called_once_with("join 5010 pick host 33", _game=ctx.guest)
        self.assertEqual(ctx.graph_stream.call_args_list, [
            call(game, {}) for game in (ctx.host, ctx.guest, ctx.guest, ctx.host, ctx.host, ctx.guest)])


class GraphReads(unittest.TestCase):
    def setUp(self):
        self.host, self.guest = Mock(), Mock()
        self.host.name, self.guest.name = "", "client"
        self.ctx = Mock(failure=Failure)
        self.ctx.game.side_effect = lambda game: self.guest if game else self.host
        self.ctx.graph_stream = lambda *args: ReproActions.graph_stream(self.ctx, *args)

    def check(self, polls=1):
        def wait(label, step, timeout):
            for _ in range(polls):
                step()
        self.ctx.wait_for = wait
        return ReproActions.graph_stream_check(self.ctx)

    def test_no_answer_or_native_error_is_not_an_empty_stream(self):
        for reply, error in [(None, "no answer"), (dict(ok=False, error="disabled"), "disabled")]:
            self.host.rpc.return_value = reply
            with self.assertRaisesRegex(Failure, error):
                self.check()

    def test_drains_old_results_and_compares_distinct_updates_in_both_directions(self):
        owner = stream("owner", 20, 18, (18, "old"))
        copy = stream("copy", 233, 18, (18, "other old"))
        self.host.rpc.side_effect = [
            take(owner, copy),
            take(stream("owner", 20, 18), stream("copy", 233, 19, (19, "guest"))),
            take(stream("owner", 20, 21, (19, "host"), (21, "next")), stream("copy", 233, 19))]
        self.guest.rpc.side_effect = [
            take(copy, owner),
            take(stream("copy", 233, 19, (19, "host")), stream("owner", 20, 19, (19, "guest"))),
            take(stream("copy", 233, 21, (19, "host"), (21, "next")), stream("owner", 20, 19))]
        result = self.check(polls=2)
        self.assertEqual(result["by_owner"], {20: 2, "guest:20": 1})
        self.assertEqual(result["coverage"], {"E9": (2, 3), "host:E9": (1, 1)})

    def test_replaced_or_interrupted_copy_cannot_use_previous_matches(self):
        owner = stream("owner", 777, 1, (1, "same"))
        copy = stream("copy", 888, 1, (1, "same"))
        for later in (dict(copy, actor="100:2:5"), dict(copy, actor="100:3:4"), dict(copy, on_stream=False)):
            self.host.rpc.side_effect = [take(), take(owner), take(dict(owner, hashes=[]))]
            self.guest.rpc.side_effect = [take(), take(copy), take(later)]
            self.assertFalse(self.check(polls=2)["coverage"])

    def test_first_difference_reads_states_at_each_local_form(self):
        self.host.rpc.side_effect = [take(), take(stream("owner", 71, 4, (4, "a"))),
                                     dict(ok=True, states=["idle", "idle"])]
        self.guest.rpc.side_effect = [take(), take(stream("copy", 72, 4, (4, "b"))),
                                      dict(ok=True, states=["idle", "turn"])]
        with self.assertRaisesRegex(Failure, "at update 4.*owner only .*idle.*copy only .*turn"):
            self.check()
        for game, ref in ((self.host, 71), (self.guest, 72)):
            self.assertEqual(game.rpc.call_args_list, [
                call({"cmd": "graph_stream", "take": True}, timeout=10),
                call({"cmd": "graph_stream", "take": True}, timeout=10),
                call({"cmd": "graph_stream", "states_at": {"form": ref, "update": 4}}, timeout=10)])

    def test_trace_overflow_and_missing_flags_are_failures(self):
        self.guest.rpc.return_value = dict(ok=False, error="trace overflow")
        trace = AnimTrace(self.ctx, "copy", {"client": {72: "copy"}}, video=False)
        with self.assertRaisesRegex(Failure, "trace overflow"):
            trace.take()
        self.ctx.player_command.return_value = dict(values={"bIsSynced": False}, missing=["bIsSynced"])
        with self.assertRaisesRegex(Failure, "bIsSynced"):
            InputActions.graph_bools(self.ctx, "client", "bIsSynced")
