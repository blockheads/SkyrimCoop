"""What the story gives for a finished errand: the guest hands in, and every player gets the reward once."""
from contextlib import contextmanager
import re

from ..common import INSTANCE
from . import dialogue, inventory
from .actors import wait_copy
from .inventory import bags
from .party_items import (CLAW_QUEST, GOLDEN_CLAW, expect_once, golden_claw, leave_behind,
                          own_gold_kept, stacks, start_without)
from .travel import arrival, starting_cell
from ..checks import PLAYERS, inventory as holders, items, quests, rewards
from ..checks.story import expected, integer
from ..errors import Inconclusive, cleanup
from ..evidence import check, until

LUTE_QUEST, INGE, LUTE_TOPIC, LUTE = 0xD93FA, 0x198CD, 0xD93D5, 0xDABAB
LUTE_SKILLS = {12: "LightArmor", 13: "Pickpocket", 14: "Lockpicking", 15: "Sneak", 16: "Alchemy", 17: "Speechcraft"}
MARA_QUEST, DINYA, MARA_TOPIC, MARA_PERK = 0x211D5, 0x19DD6, 0x26E79, 0xCC799
MARA_KEY = f"0:{MARA_PERK:X}"  # as a player's record lists it
LUCAN, CLAW_TOPIC = 0x13487, 0x3961A
FAVOR_QUEST, FAVOR_STAGE, SKOOMA = 0xDB851, 35, 0x57A7A  # FreeformCidhnaMineA. A leveled reward can roll nothing.
FINE_CLOTHES = (0x86991, 0x86993, 0xCEE84)  # clothes, boots and hat


def has_perk(ctx, game, actor, perk):
    output = ctx.console_on(game, f"{actor:X}.hasperk {perk:X}")
    found = re.search(r">>\s*([01])(?:\.0+)?(?=\s|$)", " ".join(output or []))
    return found[1] == "1" if found else None


def events(ctx, game, quest):
    return ctx.player_command(game, {"cmd": "quest_fragments", "quest": quest})


def completed(ctx, quest):
    for game in INSTANCE.values():
        who = game or "host"
        until(ctx, f"[{who}] quest {quest:X} completed", lambda: ctx.quest_snapshot(game, quest),
              lambda row: quests.flags(row, 2, True, who), 15)
    ctx.client_quest_matches(quest, "the completed turn-in")
    check(ctx, f"quest {quest:X} host fragment and guest native events",
          dict(host=events(ctx, "", quest), guest=events(ctx, "client", quest)), rewards.completion)


def prepare(ctx, quest, stage):
    ctx.console_on("", f"resetquest {quest:X}")
    ctx.console_on("", f"startquest {quest:X}")
    ready_at(ctx, quest, stage)


def ready_at(ctx, quest, stage):
    ctx.console_on("", f"setstage {quest:X} {stage}")
    for game in INSTANCE.values():
        until(ctx, f"[{game or 'host'}] quest {quest:X} ready to turn in at {stage}",
              lambda: ctx.quest_stage(game, quest), lambda current: expected(current, stage, "stage"), 10, setup=True)
    ctx.reset_quest_fragments()


def turn_in(ctx, game, npc, copy, topic):
    target = copy if game else npc
    ctx.place_before(game, target, 110)
    other = "" if game else "client"
    ctx.place_before(other, npc if game else copy, 800, 90)
    dialogue.activate(ctx, game, target)
    dialogue.option(ctx, game, topic, 30)
    ctx.pick_with_keys(game, topic)


def stage_giver(ctx, npc):
    ctx.freeze("", npc)
    try:
        copy = position_giver(ctx, npc, ctx.stage_spot())
        ctx.freeze("", npc, False)
        ctx.console_on("", f"{npc:X}.setrestrained 1")
        return copy
    except Exception:
        with cleanup(ctx):
            ctx.release_host_npc(npc)
        raise


def position_giver(ctx, npc, goal):
    ctx.player_command("", {"cmd": "move_actor", "actor": npc, "position": goal})
    until(ctx, "quest giver has arrived", lambda: ctx.host_npc_state(npc).get("session_id"),
          lambda sid: [] if integer(sid, "session id", -1) >= 0 else ["unassigned session id"], 10, setup=True)
    ctx.freeze("", npc)
    ctx.player_command("", {"cmd": "move_actor", "actor": npc, "position": goal})
    giver = until(ctx, "quest giver stands on the stage", lambda: ctx.host_npc_state(npc),
                  lambda row: rewards.on_stage(row.get("position"), goal, 40), 10, setup=True)
    if type(giver.get("session_id")) is not int or giver["session_id"] < 0:
        raise Inconclusive("lost the staged quest giver's session id")
    copy = ctx.copy_of("client", giver["session_id"])
    wait_copy(ctx, "quest giver's copy stands on the stage", copy, "actual",
          lambda position: rewards.on_stage(position, goal, 60), 10, setup=True)
    return copy


def release_giver(ctx, quest, npc):
    with cleanup(ctx):
        ctx.close_dialogues()
    with cleanup(ctx):
        ctx.console_on("", f"resetquest {quest:X}")
    with cleanup(ctx):
        ctx.console_on("", f"{npc:X}.setrestrained 0")
    with cleanup(ctx):
        ctx.release_host_npc(npc)


class Errand:
    """A quest giver on the stage, waiting for the line that ends its quest."""

    def __init__(self, ctx, quest, giver, copy, topic, *, last_stage=None):
        self.ctx, self.quest, self.giver, self.copy, self.topic = ctx, quest, giver, copy, topic
        self.last_stage = last_stage

    def guest_turns_in(self):
        turn_in(self.ctx, "client", self.giver, self.copy, self.topic)

    def expect_completed(self):
        """The host alone ran the ending, and both journals show the quest done."""
        if self.last_stage is not None:
            until(self.ctx, f"the last line ends and sets stage {self.last_stage}",
                  lambda: self.ctx.quest_stage("host", self.quest),
                  lambda stage: expected(stage, self.last_stage, "stage"), 60)
        completed(self.ctx, self.quest)
        self.ctx.close_dialogues()


@contextmanager
def giver_on_stage(ctx, quest, giver):
    """The giver stands between the players, with the guest's copy of it. It goes home at the end."""
    copy = stage_giver(ctx, giver)
    try:
        yield copy
    finally:
        release_giver(ctx, quest, giver)


@contextmanager
def lucan_awaits_the_claw(ctx):
    """The guest has found the Golden Claw, so both players carry it."""
    with own_gold_kept(ctx), giver_on_stage(ctx, CLAW_QUEST, LUCAN) as copy, golden_claw(ctx) as claw:
        claw.pick_up("guest")
        claw.expect_everyone_carries_one()
        ctx.console_on("host", "stopquest MS13LucanCamillaScene")
        ready_at(ctx, CLAW_QUEST, 60)
        try:
            yield ClawErrand(ctx, copy)
        finally:
            with cleanup(ctx):
                ctx.close_dialogues()  # before the claw's own cleanup resets the quest


class ClawErrand(Errand):
    def __init__(self, ctx, copy):
        super().__init__(ctx, CLAW_QUEST, LUCAN, copy, CLAW_TOPIC, last_stage=100)
        self.purses = until(ctx, "both purses before the reward", ctx.carried_gold, holders.balances, 10, setup=True)

    def expect_same_gold_for_everyone(self):
        expect_once(self.ctx, "every player gains Lucan's gold", self.ctx.carried_gold,
                    lambda row: rewards.same_gold_for_all(row, self.purses), 15)

    def expect_claw_gone_from_everyone(self):
        expect_once(self.ctx, "Lucan has the party's one claw", lambda: bags(self.ctx, GOLDEN_CLAW),
                    lambda row: items.held(row, host=0, guest=0), 10)


@contextmanager
def dinya_awaits_the_lovers(ctx):
    """The Book of Love is ready to end, and neither player is an Agent of Mara."""
    owned = perks(ctx)
    check(ctx, "both players' perks are readable", owned, rewards.readable_perks, setup=True)
    with giver_on_stage(ctx, MARA_QUEST, DINYA) as copy:
        try:
            for who in PLAYERS:
                ctx.console_on(who, f"player.removeperk {MARA_PERK:X}")
            until(ctx, "neither player is an Agent of Mara", lambda: perks(ctx),
                  lambda rows: rewards.perk_everywhere(rows, MARA_KEY, owned=False), 10, setup=True)
            prepare(ctx, MARA_QUEST, 100)
            inventory.bind_alias(ctx, MARA_QUEST, 0, DINYA)
            yield MaraErrand(ctx, MARA_QUEST, DINYA, copy, MARA_TOPIC, last_stage=200)
        finally:
            for who in PLAYERS:
                with cleanup(ctx):
                    action = "addperk" if MARA_KEY in owned[who] else "removeperk"
                    ctx.console_on(who, f"player.{action} {MARA_PERK:X}")


def perks(ctx):
    return {who: ctx.player_record(who).get("perks") for who in PLAYERS}


class MaraErrand(Errand):
    def expect_everyone_is_an_agent_of_mara(self):
        until(self.ctx, "both players have Agent of Mara", lambda: perks(self.ctx),
              lambda rows: rewards.perk_everywhere(rows, MARA_KEY), 15)

    def expect_each_sees_the_others_perk(self):
        """The perk also protects the player's copy when the other game works out a hit."""
        for who in PLAYERS:
            body = self.ctx.player_copy(who)
            if not body:
                raise Inconclusive(f"[{who}] no copy of the other player")
            until(self.ctx, f"[{who}] the other player's copy has Agent of Mara",
                  lambda: has_perk(self.ctx, who, body, MARA_PERK), lambda owned: expected(owned, True, "HasPerk"), 10)


@contextmanager
def inge_awaits_the_lute(ctx):
    """The guest has Finn's Lute. The players' skills differ, so a copied level would show."""
    own = skills(ctx)
    with giver_on_stage(ctx, LUTE_QUEST, INGE) as copy:
        try:
            for who, level in (("host", 25), ("guest", 40)):
                for name in LUTE_SKILLS.values():
                    ctx.console_on(who, f"player.setav {name} {level}")
            prepare(ctx, LUTE_QUEST, 40)
            inventory.bind_alias(ctx, LUTE_QUEST, 17, INGE)
            leave_behind(ctx, LUTE)
            ctx.console_on("guest", f"player.additem {LUTE:X} 1")
            until(ctx, "only the guest has Finn's Lute, and the host knows", lambda: bags(ctx, LUTE),
                  lambda row: items.held(row, host=0, guest=1), 10, setup=True)
            yield LuteErrand(ctx, copy)
        finally:
            with cleanup(ctx):
                leave_behind(ctx, LUTE)
            for who in PLAYERS:
                for name, level in own[who].items():
                    with cleanup(ctx):
                        ctx.console_on(who, f"player.setav {name} {level}")


def skills(ctx):
    return {who: {name: ctx.skill(who, av)[0] for av, name in LUTE_SKILLS.items()} for who in PLAYERS}


class LuteErrand(Errand):
    def __init__(self, ctx, copy):
        super().__init__(ctx, LUTE_QUEST, INGE, copy, LUTE_TOPIC)
        self.levels = skills(ctx)

    def expect_six_skills_up_one_for_everyone(self):
        expect_once(self.ctx, "each player's six thief skills rise by one level", lambda: skills(self.ctx),
                    lambda rows: rewards.lute_rewards(rows, self.levels), 15)


@contextmanager
def cidhna_mine_favor(ctx):
    """The favor runs in the host's game, one stage from its present of skooma."""
    before = check(ctx, "the skooma each player starts with", bags(ctx, SKOOMA), items.readable, setup=True)
    chat = {who: ctx.system_chat(who) for who in PLAYERS}
    try:
        ctx.console_on("host", f"resetquest {FAVOR_QUEST:X}")
        ctx.console_on("host", f"startquest {FAVOR_QUEST:X}")
        until(ctx, "[host] the favor runs", lambda: ctx.quest_snapshot("host", FAVOR_QUEST),
              lambda row: quests.flags(row, 1, True), 10, setup=True)
        yield Favor(ctx, before, chat)
    finally:
        for who in PLAYERS:
            with cleanup(ctx):
                inventory.remove_surplus(ctx, who, SKOOMA, before[who])
        with cleanup(ctx):
            ctx.console_on("host", f"resetquest {FAVOR_QUEST:X}")
            ctx.console_on("host", f"stopquest {FAVOR_QUEST:X}")


class Favor:
    def __init__(self, ctx, before, chat):
        self.ctx, self.before, self.chat = ctx, before, chat

    def quest_gives_skooma(self):
        """The stage's own script gives it to the player."""
        self.ctx.console_on("host", f"setstage {FAVOR_QUEST:X} {FAVOR_STAGE}")

    def expect_one_more_for_everyone(self):
        expect_once(self.ctx, "every player gets one skooma", lambda: bags(self.ctx, SKOOMA),
                    lambda row: items.one_more_each(row, self.before), 15)
        check(self.ctx, "each player's skooma is its own", stacks(self.ctx, SKOOMA), items.unmarked)

    def expect_announced_to_everyone(self):
        for who in PLAYERS:
            until(self.ctx, f"[{who}] chat says the party received it", lambda: self.ctx.system_chat(who),
                  lambda lines: rewards.announced(lines, self.chat[who], "The party received Skooma"), 10)


@contextmanager
def alternate_start(ctx):
    """Both games run Alternate Start, the ship to Solitude chosen and neither player owning fine clothes."""
    with ctx.loads_mods():
        start_without(ctx, *FINE_CLOTHES)
        ctx.console_on("host", "setpqv ARTHLALChargenQuest ImmigrationMenuChoice 0")  # the statue's Solitude ship
        ctx.console_on("host", "resetquest ARTHLALRumorsOfWarQuest")
        yield ShipStart(ctx)


class ShipStart:
    def __init__(self, ctx):
        self.ctx = ctx

    def host_boards_the_ship(self):
        """The stage dresses the player with Player.EquipItem, which adds the clothes it lacks, and sails to Solitude.
        A game answers nothing while it loads. The character menu opens on arrival, so the controls stay taken."""
        before = {who: starting_cell(self.ctx, who) for who in PLAYERS}
        self.ctx.console_on("host", "setstage ARTHLALRumorsOfWarQuest 1")
        for who, cell in before.items():
            arrival(self.ctx, who, cell, "the ship has docked at Solitude")

    def expect_everyone_dressed(self):
        until(self.ctx, "both players wear the fine clothes",
              lambda: {who: self.ctx.item_stacks(who) for who in PLAYERS}, lambda rows: items.dressed(rows, FINE_CLOTHES), 20)

    def expect_one_of_each_for_everyone(self):
        for piece in FINE_CLOTHES:
            until(self.ctx, f"each player owns one {piece:X}", lambda: bags(self.ctx, piece),
                  lambda row: items.held(row, host=1, guest=1), 10)
