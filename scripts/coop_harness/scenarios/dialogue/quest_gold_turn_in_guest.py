"""What the story rewards, every player gets once, whoever hands in: gold, a perk, skills and an item.

The quest's item the guest hands over is the party's, so it leaves both players.
"""
from ...actions.rewards import cidhna_mine_favor, dinya_awaits_the_lovers, inge_awaits_the_lute, lucan_awaits_the_claw


# hand-written: each round needs its own quest giver, one line from the end, and both players' state before it
NAME = "quest-gold-turn-in-guest"
TAGS = ("dialogue", "inventory", "party-items", "quest", "rewards", "scripts", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R1", "party/the-partys:R5", "party/who-the-player-is:R2", "general/once:R1", "party/the-partys:R2", "general/same-on-every-game:R4", "party/the-partys:R4")
TESTS = ("test_party_items", "test_item_evidence")


def run(ctx):
    gold_for_the_golden_claw(ctx)
    perk_for_the_book_of_love(ctx)
    skills_for_finns_lute(ctx)
    item_from_a_quest_stage(ctx)


def gold_for_the_golden_claw(ctx):
    with lucan_awaits_the_claw(ctx) as errand:
        errand.guest_turns_in()
        errand.expect_completed()
        errand.expect_same_gold_for_everyone()
        errand.expect_claw_gone_from_everyone()


def perk_for_the_book_of_love(ctx):
    with dinya_awaits_the_lovers(ctx) as errand:
        errand.guest_turns_in()
        errand.expect_completed()
        errand.expect_everyone_is_an_agent_of_mara()
        errand.expect_each_sees_the_others_perk()


def skills_for_finns_lute(ctx):
    with inge_awaits_the_lute(ctx) as errand:
        errand.guest_turns_in()
        errand.expect_completed()
        errand.expect_six_skills_up_one_for_everyone()


def item_from_a_quest_stage(ctx):
    with cidhna_mine_favor(ctx) as favor:
        favor.quest_gives_skooma()
        favor.expect_one_more_for_everyone()
        favor.expect_announced_to_everyone()
