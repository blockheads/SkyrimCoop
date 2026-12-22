"""Replay party items, drops, quest counts and story rewards through the real scenarios without a game."""
from contextlib import nullcontext
import unittest
from unittest.mock import Mock, call, patch

from .actions import bystander, party_items as party, rewards as story
from .actions import input as input_actions
from .actions.input import InputActions
from .actions.inventory import InventoryActions, bags
from .actions.play import PlayActions
from .checks import Missing, inventory, items, rewards
from .common import ACTIVATE_KEY, DOWN_KEY, IRON_SWORD, MENU_RIGHT_KEY, NIGHTSHADE, PLAYER_BASE
from .errors import Inconclusive, TestFailure as Failure
from .offline import polls
from .scenarios.dialogue import quest_gold_turn_in_guest
from .scenarios.items import golden_claw_party_tag, guest_items_reach_quest_count, quest_dresses_every_player
from .scenarios.physics import alias_item_guest_drops, dropped_item_handed_back


def bag(host, guest, record=None):
    return dict(host=host, guest=guest, record=guest if record is None else record)


class Party:
    """Two bags, the host's record and what lies in each world. `faults` replaces one outcome."""

    def __init__(self, **faults):
        self.faults = faults
        self.bags = {"host": {}, "guest": {}}
        self.floor = {"host": {}, "guest": {}}
        self.next = 100
        self.marked = set()
        self.stages = {"host": 0, "guest": 0}
        self.log = []
        ctx = self.ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        ctx.player_copy.side_effect = AssertionError("a copy wears an outfit, it carries no bag")
        ctx.item_count.side_effect = self.count
        ctx.item_stacks.side_effect = self.stacks
        ctx.world_state.side_effect = lambda who, ids=None: {ref: dict(base=item, flags=0, alias=0x39645 << 32 | 16)
                                                             for ref, item in self.floor[self.who(who)].items()}
        ctx.console_on.side_effect = self.console
        ctx.player_command.side_effect = self.command
        ctx.alias_item.side_effect = self.alias_item
        ctx.script_call.side_effect = lambda *args, **kw: self.everyone(args[3][0]["form"], 0)
        ctx.quest_stage.side_effect = lambda who, quest: self.stages[self.who(who)]
        ctx.global_value.side_effect = lambda who, form: float(
            self.faults.get("counted", sum(self.bags[g].get(NIGHTSHADE, 0) for g in self.bags)))
        ctx.take.side_effect = self.loot

    @staticmethod
    def who(game):
        return "guest" if game in ("guest", "client") else "host"

    def count(self, who, holder, item):
        assert holder == 0x14, "only a player's own game knows its bag"
        return self.bags[self.who(who)].get(item, 0)

    def stacks(self, who):
        who = self.who(who)
        return [dict(item=item, count=count, worn=False,
                     name=items.MARK + party.NAMES[item] if item in self.marked and self.faults.get("plain") != who else "")
                for item, count in self.bags[who].items() if count]

    def everyone(self, item, count):
        for who in self.bags:
            if self.faults.get("keeps") != who or count:
                self.bags[who][item] = count

    def lay(self, item, host=None):
        refs = {}
        for who in self.floor:
            refs[who] = host if host and who == "host" else self.next
            self.next += 1
            self.floor[who][refs[who]] = item
        return refs

    def console(self, who, command):
        self.log.append((who, command))
        words = command.split()
        if words[0] == "player.placeatme":
            self.lay(int(words[1], 16))
        elif words[0] == "player.removeitem":
            item = int(words[1], 16)
            self.bags[self.who(who)][item] = 0
            if item == party.BUCKET and not self.faults.get("kept_bucket"):
                self.everyone(item, 0)
        elif words[0] == "setstage":
            self.stages = dict.fromkeys(self.stages, int(words[2]))

    def alias_item(self, item, **options):
        self.marked.add(item)
        self.original = self.lay(item)["host"]
        return dict(ref=self.original)

    def command(self, who, request):
        self.log.append((who, request))
        if request["cmd"] == "guest_item_count":
            return dict(count=self.faults.get("record", self.bags["guest"].get(request["item"], 0)))
        item = request.get("item")
        if request["cmd"] == "activate":
            item = self.floor[who].pop(request["object"])
            for floor in self.floor.values():
                for ref in [r for r, base in floor.items() if base == item]:
                    del floor[ref]
            if game := self.faults.get("left_loose"):
                self.floor[game][999] = item
            if item in self.marked:
                self.everyone(item, 1)
            else:
                self.bags[who][item] = self.bags[who].get(item, 0) + 1
        elif request["cmd"] == "drop":
            if item in self.marked:
                self.everyone(item, 0)
                self.lay(item, self.faults.get("replacement", self.original))
            else:
                self.bags[who][item] -= 1
                self.lay(item)
        return dict(ok=True)

    def loot(self, *args):
        self.stages = {"host": 40, "guest": self.faults.get("guest_stage", 40)}
        for item in (party.GOLDEN_CLAW, party.ARVELS_JOURNAL):
            self.marked.add(item)
            self.everyone(item, 1)


class QuestItems(unittest.TestCase):
    def test_setup_never_removes_an_existing_quest_item(self):
        for item in (party.BUCKET, party.GOLDEN_CLAW, IRON_SWORD):
            games = Party()
            games.marked.add(item)
            games.bags["guest"][item] = 1
            with self.subTest(item=item), self.assertRaises(Inconclusive), party.quest_item(games.ctx, item):
                self.fail("the existing stack belongs to the player")
            games.ctx.alias_item.assert_not_called()
            games.ctx.console_on.assert_not_called()

    def test_bucket_removal_without_a_stack_list_precedes_the_sword_trade(self):
        games = Party()
        with patch.object(alias_item_guest_drops, "guest_sells_and_host_buys_back") as trade:
            alias_item_guest_drops.run(games.ctx)
        self.assertEqual([c.args[0] for c in games.ctx.alias_item.call_args_list],
                         [party.GOLDEN_CLAW, party.BUCKET, IRON_SWORD])
        games.ctx.console_on.assert_any_call("host", "player.removeitem 747FB 1")
        trade.assert_called_once()
        games.ctx.script_call.assert_called_once()
        self.assertFalse(games.ctx.cleanup_errors)
        with self.assertRaisesRegex(Failure, "RemoveItem.*guest 1"):
            alias_item_guest_drops.run(Party(kept_bucket=True).ctx)

    def test_the_claw_must_still_be_one_after_the_marker(self):
        games = Party()
        games.ctx.screen_marker.side_effect = lambda *_: games.everyone(party.GOLDEN_CLAW, 2)
        with self.assertRaisesRegex(Failure, "still one Golden Claw.*guest 2"):
            alias_item_guest_drops.run(games.ctx)

    def test_a_second_loose_ref_or_a_replacement_after_pickup_fails(self):
        games = Party()
        loose = party.LooseItems(games.ctx, party.BUCKET)
        games.lay(party.BUCKET)
        games.lay(party.BUCKET)
        with self.assertRaisesRegex(Failure, "loose items 2"):
            loose.pick_up("guest")
        games.ctx.player_command.assert_not_called()
        for game in party.PLAYERS:
            with self.subTest(game=game), self.assertRaisesRegex(Failure, "loose items .*999"):
                self.drop_and_find(left_loose=game)

    def test_unreadable_stack_counts_cannot_prove_an_item_is_plain(self):
        for count in (0, -1, True):
            with self.subTest(count=count), self.assertRaises(Missing):
                items.unmarked(dict(host=[], guest=[dict(name="[Q] Bucket", count=count)]))

    def drop_and_find(self, **faults):
        games = Party(**faults)
        with party.quest_item(games.ctx, IRON_SWORD) as sword:
            alias_item_guest_drops.guest_drops_and_finds_it_again(sword)
            sword.script_takes()
            sword.expect_nobody_carries_one()
        return games

    def test_found_dropped_found_again_and_taken_by_a_script(self):
        games = self.drop_and_find()
        acts = [(who, r["cmd"]) for who, r in games.log if isinstance(r, dict) and r["cmd"] != "guest_item_count"]
        self.assertEqual(acts, [("guest", "activate"), ("guest", "drop"), ("guest", "activate")])
        games.ctx.script_call.assert_called_once_with(
            "host", "ObjectReference", "RemoveItem", [{"form": IRON_SWORD}, 1, True, None], on="player")
        self.assertEqual(games.ctx.expect_stack_extra.call_args_list,
                         [call("host", 0x14, IRON_SWORD, party.ALIAS_EXTRA)] * 2)
        self.assertIn(("host", f"resetquest {party.CLAW_QUEST:X}"), games.log)
        self.assertFalse(games.ctx.cleanup_errors)

    def test_a_kept_unmarked_unrecorded_or_replaced_item_fails(self):
        for faults, message in ((dict(keeps="host"), "nobody carries.*host 1"), (dict(keeps="guest"), "nobody carries.*guest 1"),
                                (dict(plain="guest"), "guest stacks"), (dict(plain="host"), "host stacks"),
                                (dict(record=0), "record 0"), (dict(replacement=999), "own .* lies in its world")):
            with self.subTest(faults=faults), self.assertRaisesRegex(Failure, message) as caught:
                self.drop_and_find(**faults)
            self.assertEqual(caught.exception.verdict, "FAIL")

    def test_an_unreadable_record_is_no_verdict(self):
        games = Party(record="?")
        with self.assertRaises(Inconclusive):
            with party.quest_item(games.ctx, IRON_SWORD):
                pass
        games.ctx.alias_item.assert_not_called()


class Shop(unittest.TestCase):
    """The scenario's own sale and buy-back against a scripted Belethor."""

    def trade(self, seller_gain=8, other_gain=0, sword_left=True, duplicate=0):
        games = Party()
        ctx = games.ctx
        ctx.spawn_host_npc.return_value = (40, 1, 41)
        gold = bag(500, 500)
        ctx.carried_gold.side_effect = lambda: dict(gold, record=gold["guest"])
        carried = 1 + duplicate

        # Away from his shop Belethor has no vendor faction, so no chest (080033). He sells what he carries.
        ctx.item_count.side_effect = lambda who, holder, item: (
            carried if (who, holder) == ("host", 40) else games.count(who, holder, item))

        def trade(trader, owner):
            nonlocal carried
            games.trades.append((trader.game, trader.merchant, owner))
            selling = owner != "Belethor"
            games.everyone(IRON_SWORD, 0 if selling else 1)
            if selling:
                gold["guest"] += seller_gain
                gold["host"] += other_gain
            else:
                gold["host"] -= 20
                carried -= sword_left
            return 8 if selling else 20

        games.trades = []
        ctx.player_command.side_effect = lambda who, request: (
            # Skyrim names the player on its base. The reference has no name of its own.
            dict(name="Ana" if request["form"] == PLAYER_BASE else "")
            if request["cmd"] == "form" else games.command(who, request))
        games.marked.add(IRON_SWORD)
        sword = party.QuestItem(ctx, IRON_SWORD, None, 0)
        with (patch.object(party.SwordTrader, "open_menu"), patch.object(party.SwordTrader, "close_menu"),
              patch.object(party.SwordTrader, "trade", trade)):
            alias_item_guest_drops.guest_sells_and_host_buys_back(ctx, sword)
        return games

    def test_the_seller_is_paid_and_the_buyer_pays(self):
        games = self.trade()
        self.assertEqual(games.trades, [("guest", 41, "Ana"), ("host", 40, "Belethor")])
        games.ctx.remove_host_npc.assert_called_once_with(40)
        self.assertFalse(games.ctx.cleanup_errors)

    def test_belethor_cannot_keep_a_second_sword(self):
        with self.assertRaisesRegex(Failure, "carried swords 1, expected 0"):
            self.trade(duplicate=1)

    def test_each_player_leaves_with_its_own_gold(self):
        ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        ctx.carried_gold.return_value = bag(100, 250)
        ctx.item_count.side_effect = [175, 250]
        with self.assertRaisesRegex(Failure, "the trade"), party.own_gold_kept(ctx):
            raise Failure("the trade")
        ctx.console_on.assert_called_once_with("host", "player.removeitem f 75")

    def test_shared_missing_or_wrong_payment_and_a_duplicate_sword_fail(self):
        for options, message in ((dict(other_gain=8), "host 508, expected 500"), (dict(seller_gain=0), "guest 500, expected 508"),
                                 (dict(seller_gain=9), "guest 509"), (dict(sword_left=False), "carried swords 1, expected 0")):
            with self.subTest(options=options), self.assertRaisesRegex(Failure, message) as caught:
                self.trade(**options)
            self.assertEqual(caught.exception.verdict, "FAIL")

    def test_a_trade_walks_to_the_right_owners_category_and_presses_once(self):
        ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        names = ["Belethor", "WEAPONS", "Ana", "WEAPONS"]
        trader = party.SwordTrader(ctx, "guest", 41, 90)

        def menu(game, name, path):
            if path.endswith("itemInfo.name"):
                return "[Q] Iron Sword"
            if path.endswith("itemInfo.value"):
                return 8.0
            if path.endswith(".selectedIndex"):
                return ctx.tap_key.call_args_list.count(call("guest", DOWN_KEY))
            if path.endswith(".length"):
                return len(names)
            return names[int(path.split(".")[-2])]

        ctx.menu_var.side_effect = menu
        ctx.game.return_value.rpc.return_value = dict(ok=True, value=0.0)
        with patch.object(trader, "wait_for_panel"):
            self.assertEqual(trader.trade("Ana"), 8)
        keys = [DOWN_KEY] * 3 + [MENU_RIGHT_KEY, ACTIVATE_KEY]
        self.assertEqual(ctx.tap_key.call_args_list, [call("guest", key) for key in keys])
        self.assertEqual(ctx.select_entry.call_args.args[-1], "[Q] Iron Sword")


class Fixtures(unittest.TestCase):
    def test_counts_are_read_on_each_own_game_and_the_hosts_record(self):
        games = Party()
        games.marked.add(IRON_SWORD)
        games.everyone(IRON_SWORD, 1)
        self.assertEqual(bags(games.ctx, IRON_SWORD), bag(1, 1))
        stacks = party.stacks(games.ctx, IRON_SWORD)
        self.assertEqual({who: items.stack_names(rows) for who, rows in stacks.items()},
                         {"host": ["[Q] Iron Sword"], "guest": ["[Q] Iron Sword"]})
        games.ctx.player_command.assert_called_once_with("host", {"cmd": "guest_item_count", "item": IRON_SWORD})
        self.assertEqual(games.ctx.item_count.call_args_list, [call(who, 0x14, IRON_SWORD) for who in ("host", "guest")])
        self.assertEqual(games.ctx.item_stacks.call_args_list, [call("host"), call("guest")])
        games.ctx.player_copy.assert_not_called()

    def test_an_alias_item_starts_its_quest_over_before_placing_it(self):
        games = Party()
        games.ctx.run_console.side_effect = lambda command: games.console("host", command)
        games.ctx.quest_snapshot.return_value = dict(aliases={16: (100, "ArvelsJournal")})
        placed = InventoryActions.alias_item(games.ctx, IRON_SWORD)
        self.assertEqual(placed, dict(ref=100, twin=101))
        self.assertEqual([c.args[0] for c in games.ctx.run_console.call_args_list],
                         ["resetquest 39645", "setstage 39645 10", "player.placeatme 12EB7 1"])

    def test_a_guests_item_is_the_quests_once_it_has_the_aliass_name(self):
        self.assertEqual(inventory.named_by_alias(dict(alias=0x39645 << 32 | 11), 0x39645, 11), [])
        self.assertTrue(inventory.named_by_alias(dict(alias=0x39645 << 32 | 16), 0x39645, 11))
        with self.assertRaises(Missing):
            inventory.named_by_alias({}, 0x39645, 11)


class Gathering(unittest.TestCase):
    def test_both_bags_count_together_and_each_drop_counts_down(self):
        games = Party()
        guest_items_reach_quest_count.run(games.ctx)
        acts = [(who, r["cmd"]) for who, r in games.log if isinstance(r, dict) and r["cmd"] != "guest_item_count"]
        self.assertEqual(acts, [("guest", "activate"), ("host", "activate"), ("guest", "drop"), ("host", "drop")])
        self.assertFalse(games.ctx.cleanup_errors)

    def test_the_last_finders_count_alone_fails(self):
        games = Party(counted=1)  # what today's quest shows once each player holds one
        with self.assertRaisesRegex(Failure, "quest count 1.0, expected 2") as caught:
            guest_items_reach_quest_count.run(games.ctx)
        self.assertEqual(caught.exception.verdict, "FAIL")


class ArvelsPockets(unittest.TestCase):
    def test_one_take_gives_both_players_both_items(self):
        games = Party()
        golden_claw_party_tag.run(games.ctx)
        games.ctx.take.assert_called_once_with("client", "arvel")
        self.assertEqual(games.ctx.expect_stack_extra.call_args_list,
                         [call("host", 0x14, item, party.ALIAS_EXTRA) for item in (party.GOLDEN_CLAW, party.ARVELS_JOURNAL)])
        games.ctx.unstage.assert_called_once()
        self.assertFalse(games.ctx.cleanup_errors)

    def test_the_kill_returns_once_the_guests_copy_of_the_body_lies_still(self):
        # Arvel's body rolled 235 units down the stage's slope after the kill (2026-12-17): a take aimed where it had been.
        ctx = Mock(cleanup_errors=[])
        ctx.resolve.return_value = party.ARVEL
        ctx.host_npc_state.return_value = dict(dead=True)
        path = iter([[12104, -71508, 6040], [12050, -71300, 5900], [11958, -71090, 5785]] + [[11958, -71090, 5785]] * 9)
        ctx.ragdoll_of.side_effect = [[dict(awake=True)], [dict(awake=False)]]
        ctx.actors_on.side_effect = lambda game: {str(party.ARVEL): dict(dead=True, actual=next(path))}
        ctx.comes_to_rest = InputActions.comes_to_rest.__get__(ctx)
        waits = []

        def wait_for(description, predicate, timeout):
            while not (value := predicate()):
                pass
            waits.append((description, value))
            return value
        ctx.wait_for.side_effect = wait_for
        clock = iter(x * 0.2 for x in range(100))
        with patch.object(input_actions.time, "monotonic", side_effect=lambda: next(clock)):
            PlayActions.kill.__get__(ctx)("arvel")
        self.assertEqual(waits[-1], ("[client] its copy 00039655's body comes to rest", [11958, -71090, 5785]))

    def test_the_kill_waits_for_the_copys_ragdoll_after_its_death_clip(self):
        # 20261221-185222, -203949: the copy stood still through DeathAnimA (1.17 s), the take started, and only then
        # did the ragdoll slide the body 235 units off the stage.
        ctx = Mock(cleanup_errors=[])
        ctx.resolve.return_value = party.ARVEL
        ctx.host_npc_state.return_value = dict(dead=True)
        stage, slid = [12156, -71543, 6156], [12022, -71453, 6024]
        tick = [0]
        falls = [[]] * 3 + [[dict(awake=True)] * 20] * 3 + [[dict(awake=False)] * 20]

        def ragdoll_of(game, actor):
            tick[0] += 1
            return falls[min(tick[0] - 1, len(falls) - 1)]
        ctx.ragdoll_of.side_effect = ragdoll_of
        ctx.actors_on.side_effect = lambda game: {str(party.ARVEL): dict(dead=True, actual=stage if tick[0] < 6 else slid)}
        ctx.comes_to_rest = InputActions.comes_to_rest.__get__(ctx)
        waits = []

        def wait_for(description, predicate, timeout):
            while not (value := predicate()):
                pass
            waits.append((description, value))
            return value
        ctx.wait_for.side_effect = wait_for
        clock = iter(x * 0.2 for x in range(100))
        with patch.object(input_actions.time, "monotonic", side_effect=lambda: next(clock)):
            PlayActions.kill.__get__(ctx)("arvel")
        self.assertEqual(waits[-1], ("[client] its copy 00039655's body comes to rest", slid))

    def test_a_late_journal_or_an_unmarked_item_fails(self):
        for faults, message in ((dict(guest_stage=30), "guest 30, expected 40"), (dict(plain="host"), "host stacks"),
                                (dict(plain="guest"), "guest stacks")):
            with self.subTest(faults=faults), self.assertRaisesRegex(Failure, message) as caught:
                golden_claw_party_tag.run(Party(**faults).ctx)
            self.assertEqual(caught.exception.verdict, "FAIL")

    def test_an_item_already_carried_or_an_unready_quest_stops_before_the_loot(self):
        carried, unready = Party(), Party()
        carried.bags["guest"][party.ARVELS_JOURNAL] = 1
        unready.ctx.quest_stage.side_effect = None
        unready.ctx.quest_stage.return_value = 0
        for games, message in ((carried, "neither player starts"), (unready, "MS13 stage 10")):
            with self.subTest(message=message), self.assertRaisesRegex(Inconclusive, message):
                golden_claw_party_tag.run(games.ctx)
            games.ctx.take.assert_not_called()
        carried.ctx.console_on.assert_not_called()


class DroppedDagger(unittest.TestCase):
    def play(self, scenario, owner, *, gift=0, gift_late=False, mark="", quest=bystander.HAND_BACK):
        """The dagger goes back to the host or to the guest. `gift` is what the other player gets as well."""
        ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        ctx.drop_item.return_value = dict(host=51, guest=61)
        ctx.quest_snapshot.side_effect = lambda who, form: dict(aliases={0: (51, "Item")} if form == quest else {})

        def bags(*args):
            other = gift if not gift_late or ctx.screen_marker.called else 0
            return bag(1, other) if owner == "host" else bag(other, 1)

        ctx.item_count.side_effect = lambda who, holder, item: bags()[who]
        stack = [dict(item=bystander.DAGGER, name=mark, count=1)]
        with (patch.object(bystander, "leave_behind"), patch.object(bystander, "bags", bags),
              patch.object(bystander, "stacks", return_value={"host": [], "guest": [], owner: stack})):
            scenario(ctx)
        self.assertFalse(ctx.cleanup_errors)
        return ctx

    def test_each_round_leaves_one_owner(self):
        back = self.play(dropped_item_handed_back.orgnar_returns_it, "host")
        back.freeze.assert_not_called()
        back.use.assert_not_called()
        taken = self.play(dropped_item_handed_back.guest_takes_it, "guest")
        taken.freeze.assert_called_once_with("host", "orgnar")
        taken.use.assert_called_once_with("client", "dagger")

    def test_a_gift_at_once_or_later_and_a_party_mark_fail(self):
        rounds = ((dropped_item_handed_back.orgnar_returns_it, "host"), (dropped_item_handed_back.guest_takes_it, "guest"))
        for scenario, owner in rounds:
            for fault in (dict(gift=1), dict(gift=1, gift_late=True), dict(mark="[Q] Iron Dagger")):
                with self.subTest(owner=owner, fault=fault), self.assertRaises(Failure) as caught:
                    self.play(scenario, owner, **fault)
                self.assertEqual(caught.exception.verdict, "FAIL")

    def test_only_the_hand_back_quest_can_judge_the_hand_back(self):
        with self.assertRaisesRegex(Inconclusive, "hands it back"):
            self.play(dropped_item_handed_back.orgnar_returns_it, "host", quest=bystander.OTHER)
        self.play(dropped_item_handed_back.guest_takes_it, "guest", quest=bystander.OTHER)


class StoryRewards(unittest.TestCase):
    def test_measured_reward_errors_survive_a_gap_elsewhere(self):
        row = dict(host=dict(runs=0), guest=dict(runs=1, stages=1, items_done=1))
        self.assertIn("host ran no fragment", rewards.completion(row))
        self.assertIn("guest fragment runs 1", " ".join(rewards.completion(row)))
        with self.assertRaises(Missing):
            rewards.completion(dict(host=dict(runs=1)))
        before = dict(host=dict(Sneak=25), guest=dict(Sneak=40))
        problems = rewards.lute_rewards(dict(guest=dict(Sneak=40)), before)
        self.assertIn("guest Sneak 40", " ".join(problems))
        self.assertIn("unequal", " ".join(rewards.same_gold_for_all(dict(host=3, guest=4), bag(0, 0))))
        with self.assertRaises(Missing):
            rewards.same_gold_for_all(dict(host=3, guest=3), bag(0, 0))
        with self.assertRaises(Missing):
            rewards.perk_everywhere(dict(host=[story.MARA_KEY]), story.MARA_KEY)
        for response in (">> .", ">> 1.0.1", ">> 2"):
            ctx = Mock()
            ctx.console_on.return_value = [response]
            self.assertIsNone(story.has_perk(ctx, "host", 9, story.MARA_PERK))

    def test_failed_mara_setup_restores_the_players_original_perks(self):
        ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        with (patch.object(story, "giver_on_stage", return_value=nullcontext(41)),
              patch.object(story, "perks", side_effect=[dict(host=[story.MARA_KEY], guest=[]), dict(host=[], guest=[])]),
              patch.object(story, "prepare", side_effect=Failure("quest")),
              self.assertRaisesRegex(Failure, "quest"), story.dinya_awaits_the_lovers(ctx)):
            self.fail("setup should fail")
        self.assertEqual(ctx.console_on.call_args_list[-2:],
                         [call("host", "player.addperk CC799"), call("guest", "player.removeperk CC799")])
        self.assertFalse(ctx.cleanup_errors)

    def hand_in(self, gains, left=(0, 0), late=0):
        games = Party()
        ctx = games.ctx
        gold = [bag(100, 250)]

        def turn_in(*args):
            gold[0] = bag(100 + gains[0], 250 + gains[1])
            games.bags["host"][party.GOLDEN_CLAW], games.bags["guest"][party.GOLDEN_CLAW] = left
            games.stages = dict.fromkeys(games.stages, 100)

        ctx.carried_gold.side_effect = lambda: {k: v + late * ctx.screen_marker.called for k, v in gold[0].items()}
        with (patch.object(story, "stage_giver", return_value=41), patch.object(story, "release_giver"),
              patch.object(story, "completed"), patch.object(story, "turn_in", side_effect=turn_in) as picked):
            quest_gold_turn_in_guest.gold_for_the_golden_claw(ctx)
        picked.assert_called_once_with(ctx, "client", story.LUCAN, 41, story.CLAW_TOPIC)
        self.assertFalse(ctx.cleanup_errors)

    def test_both_players_gain_the_same_gold_once_and_lose_the_claw(self):
        self.hand_in((75, 75))
        for options, message in ((dict(gains=(0, 75)), "host gained 0"), (dict(gains=(75, 0)), "guest gained 0"),
                                 (dict(gains=(75, 150)), "unequal"), (dict(gains=(75, 75), late=75), "a moment later"),
                                 (dict(gains=(75, 75), left=(1, 0)), "one claw.*host 1"),
                                 (dict(gains=(75, 75), left=(0, 1)), "one claw.*guest 1")):
            with self.subTest(options=options), self.assertRaisesRegex(Failure, message) as caught:
                self.hand_in(**options)
            self.assertEqual(caught.exception.verdict, "FAIL")

    def present(self, gains=(1, 1), mark="", line="The party received Skooma"):
        ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        given = []
        ctx.console_on.side_effect = lambda who, command: given.append(command) if command.startswith("setstage") else None
        ctx.quest_snapshot.return_value = dict(flags=1)
        ctx.system_chat.side_effect = lambda who: ["The party received Skooma"] + [line] * bool(given)
        ctx.item_count.return_value = 2
        with (patch.object(story, "bags", lambda *a: bag(2 + gains[0] * bool(given), 3 + gains[1] * bool(given))),
              patch.object(story, "stacks", return_value=dict(host=[], guest=[dict(name=mark, count=1)]))):
            quest_gold_turn_in_guest.item_from_a_quest_stage(ctx)

    def test_a_present_is_one_plain_item_each_and_a_new_chat_line(self):
        self.present()
        for options, message in ((dict(gains=(1, 0)), "guest 3, expected 4"), (dict(gains=(2, 1)), "host 4, expected 3"),
                                 (dict(mark="[Q] Skooma"), "as the party's"), (dict(line="Nothing"), "missing message")):
            with self.subTest(options=options), self.assertRaisesRegex(Failure, message) as caught:
                self.present(**options)
            self.assertEqual(caught.exception.verdict, "FAIL")

    def finish(self, scenario, outcome):
        """One perk or skill round with a scripted giver. `outcome` runs as the guest picks the line."""
        ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        ctx.quest_stage.side_effect = lambda who, quest: stage[0]
        ctx.item_count.side_effect = lambda who, holder, item: int(who == "guest" and lute[0])
        ctx.player_copy.return_value = 9
        stage, lute = [0], [False]

        def console(who, command):
            words = command.split()
            if words[0] == "setstage":
                stage[0] = int(words[2])
            elif words[0] == "player.additem":
                lute[0] = True
            elif words[0] == "player.removeitem":
                lute[0] = False
            return [">> 1.00"] if "hasperk" in command else []

        def command(who, request):
            return dict(count=int(lute[0]))

        def turn_in(*args):
            stage[0] = 200
            outcome()

        ctx.console_on.side_effect, ctx.player_command.side_effect = console, command
        ctx.player_record.side_effect = lambda who: dict(perks=self.perks[who])
        ctx.skill.side_effect = lambda who, av: (self.levels[who], 0.0)
        with (patch.object(story, "stage_giver", return_value=41), patch.object(story, "release_giver"),
              patch.object(story, "completed"), patch.object(story.inventory, "bind_alias"),
              patch.object(story, "turn_in", side_effect=turn_in)):
            scenario(ctx)
        self.assertFalse(ctx.cleanup_errors)
        return ctx

    def test_a_perk_reaches_both_players_and_their_copies(self):
        for learners in (("host", "guest"), ("guest",), ("host",)):
            self.perks = dict(host=[], guest=[])
            learn = lambda: [self.perks[who].append(story.MARA_KEY) for who in learners]
            if len(learners) == 2:
                ctx = self.finish(quest_gold_turn_in_guest.perk_for_the_book_of_love, learn)
                for who in ("host", "guest"):
                    ctx.console_on.assert_any_call(who, f"9.hasperk {story.MARA_PERK:X}")
                continue
            with self.subTest(learners=learners), self.assertRaisesRegex(Failure, "perks") as caught:
                self.finish(quest_gold_turn_in_guest.perk_for_the_book_of_love, learn)
            self.assertEqual(caught.exception.verdict, "FAIL")

    def test_skills_rise_one_level_on_each_players_own(self):
        for host, guest, message in ((26, 41, ""), (26, 40, "guest LightArmor"), (25, 41, "host LightArmor"),
                                     (26, 42, "guest Sneak"), (26, 26, "guest")):
            self.levels = dict(host=25, guest=40)
            learn = lambda: self.levels.update(host=host, guest=guest)
            if not message:
                self.finish(quest_gold_turn_in_guest.skills_for_finns_lute, learn)
                continue
            with self.subTest(host=host, guest=guest), self.assertRaisesRegex(Failure, message) as caught:
                self.finish(quest_gold_turn_in_guest.skills_for_finns_lute, learn)
            self.assertEqual(caught.exception.verdict, "FAIL")

    def test_the_perk_must_reach_both_records(self):
        rows = dict(host=[story.MARA_KEY], guest=[])
        self.assertEqual(len(rewards.perk_everywhere(rows, story.MARA_KEY)), 1)
        self.assertFalse(rewards.perk_everywhere(dict(rows, guest=rows["host"]), story.MARA_KEY))
        with self.assertRaises(Missing):
            rewards.perk_everywhere(dict(host=[story.MARA_KEY], guest=None), story.MARA_KEY)

    def dress(self, wearers=("host", "guest"), owned=1):
        ctx = Mock(failure=Failure, wait_for=polls(), cleanup_errors=[])
        ctx.loads_mods.side_effect = nullcontext
        ctx.item_stacks.side_effect = lambda who: [dict(item=piece, name="", count=1, worn=who in wearers)
                                                   for piece in story.FINE_CLOTHES]
        with patch.object(story, "start_without"), patch.object(story, "bags", return_value=bag(1, owned)):
            quest_dresses_every_player.run(ctx)

    def test_each_player_wears_and_owns_its_own_clothes(self):
        self.dress()
        for options, message in ((dict(wearers=("host",)), "guest does not wear"), (dict(wearers=("guest",)), "host does not wear"),
                                 (dict(owned=2), "guest 2, expected 1")):
            with self.subTest(options=options), self.assertRaisesRegex(Failure, message) as caught:
                self.dress(**options)
            self.assertEqual(caught.exception.verdict, "FAIL")
        worn = [dict(item=1, name="", count=1, worn=True)]
        self.assertFalse(items.dressed(dict(host=worn, guest=worn), (1,)))
        with self.assertRaises(Missing):
            items.dressed(dict(host=worn, guest=[dict(item=1, name="", count=1)]), (1,))
