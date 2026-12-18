"""A wolf goes for whichever player hurt it most and stays on that player. The other one hits it first, in both
directions. While it is after one player, the other, a bystander it may not have detected, is in the party's fight:
it can neither wait nor fast travel, on its own game and as a copy its native flag agrees, and every body regains stamina
at the rate its own flag gives. Once both have hit it, both players are in the fight on both games."""
from ...actions.party_aggro import (
    bystander_cannot_fast_travel, bystander_cannot_wait, expect_party_at_peace, expect_party_in_combat,
    wolf_between_players,
)


# recorded: 20261123-195232-copy-regen-rate-in-combat.jsonl, 5 calls (scripts/check_scenarios.py)
# hand-written: the expects name the measured combat rates
NAME = "party-aggro-host-first"
TAGS = ("aggro", "ai", "combat", "values")
FIXTURE = "baseline"
REQUIREMENTS = ("features/combat:R1", "party/which-player:R1", "general/own-game-first:R5", "party/who-the-player-is:R5", "party/which-player:R3", "features/combat:R2", "party/the-partys:R7", "general/same-on-every-game:R1")
TESTS = ("test_magic_evidence", "test_combat_evidence")


def run(ctx):
    wolf_turns_on_the_stronger_attacker(ctx, first="host", stronger="guest")
    wolf_turns_on_the_stronger_attacker(ctx, first="guest", stronger="host")


def wolf_turns_on_the_stronger_attacker(ctx, *, first, stronger):
    with wolf_between_players(ctx) as wolf:
        wolf.hit_by_firebolts(first, 1)
        wolf.expect_targets(first, seconds=5)
        wolf.expect_guest_sees_target(first)
        wolf.expect_fight_with(first)
        wolf.expect_combat_regen()
        bystander_cannot_wait(ctx, stronger)
        bystander_cannot_fast_travel(ctx, stronger)

        wolf.hit_by_firebolts(stronger, 4)
        wolf.expect_targets(stronger, seconds=8)
        wolf.expect_guest_sees_target(stronger)
        wolf.expect_stays_on(stronger)
        expect_party_in_combat(ctx)
        wolf.expect_combat_regen()

        wolf.leaves_the_fight()
        expect_party_at_peace(ctx)
        wolf.expect_same_on_both()
