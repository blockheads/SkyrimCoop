"""Turn in three quests through the real dialogue and calibrate a script reward."""
import re

from ..actions import dialogue, inventory
from ..checks import quests, rewards
from ..checks.story import expected, integer, present
from ..common import GOLD
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from ..utilities import log

GAMES = ("", "client")
LUTE_QUEST, INGE, LUTE_TOPIC, LUTE = 0xD93FA, 0x198CD, 0xD93D5, 0xDABAB
LUTE_SKILLS = {12: "LightArmor", 13: "Pickpocket", 14: "Lockpicking", 15: "Sneak", 16: "Alchemy", 17: "Speechcraft"}
MARA_QUEST, DINYA, MARA_TOPIC, MARA_PERK = 0x211D5, 0x19DD6, 0x26E79, 0xCC799
CLAW_QUEST, LUCAN, CLAW_TOPIC, CLAW = 0x39645, 0x13487, 0x3961A, 0x39647


def record(ctx, game):
    return ctx.player_command(game, {"cmd": "player_record"})["record"]


def has_perk(ctx, game, actor, perk):
    output = ctx.console_on(game, f"{actor:X}.hasperk {perk:X}")
    found = re.search(r">>\s*([0-9.]+)", " ".join(output or []))
    return bool(float(found[1])) if found else None


def events(ctx, game, quest):
    return ctx.player_command(game, {"cmd": "quest_fragments", "quest": quest})


def completed(ctx, quest):
    for game in GAMES:
        who = game or "host"
        until(ctx, f"[{who}] quest {quest:X} completed", lambda: ctx.quest_snapshot(game, quest),
              lambda row: quests.flags(row, 2, True, who), 15)
    ctx.client_quest_matches(quest, "the completed turn-in")
    check(ctx, f"quest {quest:X} host fragment and guest native events",
          dict(host=events(ctx, "", quest), guest=events(ctx, "client", quest)), rewards.completion)


def prepare(ctx, quest, stage):
    ctx.console_on("", f"resetquest {quest:X}")
    ctx.console_on("", f"startquest {quest:X}")
    ctx.console_on("", f"setstage {quest:X} {stage}")
    for game in GAMES:
        until(ctx, f"[{game or 'host'}] quest {quest:X} ready to turn in at {stage}",
              lambda: ctx.quest_stage(game, quest), lambda current: expected(current, stage, "stage"), 10, setup=True)
    ctx.reset_quest_fragments()


def fill(ctx, quest, alias, ref):
    inventory.bind_alias(ctx, quest, alias, ref)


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
    until(ctx, "quest giver's copy stands on the stage",
          lambda: ctx.actors_on("client").get(str(copy), {}).get("actual"),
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


def levels(ctx, game):
    return {name: ctx.skill(game, av)[0] for av, name in LUTE_SKILLS.items()}


def lute_turn_in(ctx, game):
    """Inge rewards all six skills on each game exactly once."""
    before = {g: levels(ctx, g) for g in GAMES}
    copy = stage_giver(ctx, INGE)
    try:
        for g, level in (("", 25), ("client", 40)):
            for name in LUTE_SKILLS.values():
                ctx.console_on(g, f"player.setav {name} {level}")
        prepare(ctx, LUTE_QUEST, 40)
        fill(ctx, LUTE_QUEST, 17, INGE)
        ctx.console_on(game, f"player.additem {LUTE:X} 1")
        baseline = {g: levels(ctx, g) for g in GAMES}
        sample(ctx, "skills before Inge's reward", baseline)
        turn_in(ctx, game, INGE, copy, LUTE_TOPIC)
        for g in GAMES:
            until(ctx, f"[{g or 'host'}] six quest skill rewards reach its own engine", lambda: levels(ctx, g),
                  lambda row: rewards.lute_levels(row, baseline[g]), 15)
        completed(ctx, LUTE_QUEST)
        ctx.close_dialogues()
        ctx.screen_marker("", "client")
        check(ctx, "six rewards arrive once per player", {g: levels(ctx, g) for g in GAMES},
              lambda row: rewards.lute_rewards(row, baseline))
    finally:
        release_giver(ctx, LUTE_QUEST, INGE)
        for g in GAMES:
            for name, level in before[g].items():
                with cleanup(ctx):
                    ctx.console_on(g, f"player.setav {name} {level}")


def mara_turn_in(ctx, game):
    """Dinya completes T02 and grants Agent of Mara to both players and their copies."""
    perk = f"0:{MARA_PERK:X}"
    owned = {}
    for g in GAMES:
        perks = record(ctx, g).get("perks")
        if not isinstance(perks, list):
            raise Inconclusive(f"[{g or 'host'}] cannot read initial perks")
        owned[g] = perk in perks
    copy = stage_giver(ctx, DINYA)
    try:
        for g in GAMES:
            ctx.console_on(g, f"player.removeperk {MARA_PERK:X}")
        prepare(ctx, MARA_QUEST, 100)
        fill(ctx, MARA_QUEST, 0, DINYA)
        turn_in(ctx, game, DINYA, copy, MARA_TOPIC)
        until(ctx, "Dinya finishes her response and the end fragment sets stage 200",
              lambda: ctx.quest_stage("", MARA_QUEST), lambda stage: expected(stage, 200, "stage"), 60)
        for g in GAMES:
            until(ctx, f"[{g or 'host'}] its own player has Agent of Mara", lambda: record(ctx, g).get("perks"),
                  lambda perks: present(perks, perk, "perks"), 15)
        for g in GAMES:
            body = ctx.player_copy(g)
            if not body:
                raise Inconclusive(f"[{g or 'host'}] no player copy for Agent of Mara")
            until(ctx, f"[{g or 'host'}] the other player's copy carries Agent of Mara",
                  lambda: has_perk(ctx, g, body, MARA_PERK), lambda result: expected(result, True, "HasPerk"), 10)
        completed(ctx, MARA_QUEST)
    finally:
        release_giver(ctx, MARA_QUEST, DINYA)
        for g in GAMES:
            if not owned[g]:
                with cleanup(ctx):
                    ctx.console_on(g, f"player.removeperk {MARA_PERK:X}")


def gold_turn_in(ctx, game):
    """Lucan takes the picker's claw and pays the party once."""
    start_golds = ctx.player_golds()
    gold = start_golds[""]
    claws = {g: inventory.count_now(ctx, g, 0x14, CLAW) for g in GAMES}
    sample(ctx, "before Lucan's turn-in", dict(claws=claws, picker=game, gold=start_golds))
    copy = stage_giver(ctx, LUCAN)
    try:
        ctx.set_party_gold(gold)
        prepare(ctx, CLAW_QUEST, 10)
        ctx.console_on("", "stopquest MS13LucanCamillaScene")
        ctx.console_on("", f"setstage {CLAW_QUEST:X} 60")
        # The host builds the shared dialogue list against its inventory.
        for g in GAMES:
            ctx.console_on(g, f"player.additem {CLAW:X} 1")
        inventory.wait_count(ctx, "the guest's copy carries its claw", "", ctx.client_on_host(), CLAW,
                             claws["client"] + 1, 10, setup=True)
        ctx.reset_quest_fragments()
        turn_in(ctx, game, LUCAN, copy, CLAW_TOPIC)
        until(ctx, "Lucan finishes his response and the end fragment sets stage 100",
              lambda: ctx.quest_stage("", CLAW_QUEST), lambda stage: expected(stage, 100, "stage"), 60)
        until(ctx, "the picker receives Lucan's gold", lambda: ctx.item_count(game, 0x14, GOLD),
              lambda count: rewards.paid(count, gold), 15)
        completed(ctx, CLAW_QUEST)
        ctx.close_dialogues()
        paid = check(ctx, "Lucan's payment after dialogue", ctx.item_count(game, 0x14, GOLD),
                     lambda count: rewards.paid(count, gold)) - gold
        ctx.wait_party_gold(f"every player gains Lucan's {paid} gold", gold + paid)
        ctx.screen_marker("", "client")
        check(ctx, "only the picker gave up a claw", {g: ctx.item_count(g, 0x14, CLAW) for g in GAMES},
              lambda row: rewards.claws(row, claws, game))
        log(f"Lucan paid the party {paid} gold through {game or 'host'}")
    finally:
        release_giver(ctx, CLAW_QUEST, LUCAN)
        for g in GAMES:
            with cleanup(ctx):
                delta = claws[g] - inventory.count_now(ctx, g, 0x14, CLAW)
                if delta:
                    ctx.console_on(g, f"player.{'additem' if delta > 0 else 'removeitem'} {CLAW:X} {abs(delta)}")
        with cleanup(ctx):
            ctx.set_golds(start_golds, wait=False)


def skill_input(ctx):
    """Compare a shared AdvanceSkill with one calibrated native gain on each game."""
    av, name, amount = 18, "Alteration", 0.25
    before = {g: ctx.skill(g, av) for g in GAMES}
    try:
        for g, level in (("", 25), ("client", 40)):
            ctx.console_on(g, f"player.setav {name} {level}")
        calibrated = {}
        for g in GAMES:
            start = ctx.skill(g, av)
            ctx.player_script_call(g, "Game", "AdvanceSkill", [name, amount])
            after = until(ctx, f"[{g or 'host'}] its personal native calibrates a gain",
                          lambda: ctx.skill(g, av), lambda row: rewards.skill_increased(row, start), 10, setup=True)
            check(ctx, "calibration stays below the skill threshold", after,
                  lambda row: expected(row[0], start[0], "skill level"), setup=True)
            calibrated[g] = after[1] - start[1]
        baseline = {g: ctx.skill(g, av) for g in GAMES}
        sample(ctx, "before shared AdvanceSkill", dict(skills=baseline, calibrated=calibrated))
        ctx.script_call("", "Game", "AdvanceSkill", [name, amount])
        for g in GAMES:
            until(ctx, f"[{g or 'host'}] the reward reaches its own skill engine", lambda: ctx.skill(g, av),
                  lambda row: rewards.skill_increased(row, baseline[g]), 10)
        ctx.screen_marker("", "client")
        check(ctx, "each player gained one calibrated reward", {g: ctx.skill(g, av) for g in GAMES},
              lambda row: rewards.calibrated_gains(row, baseline, calibrated))
    finally:
        for g in GAMES:
            with cleanup(ctx):
                ctx.console_on(g, f"player.setav {name} {before[g][0]}")
