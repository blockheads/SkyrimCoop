"""A host's wolf fights the host's player: on the guest, the wolf's copy and the host's player's copy show their owner's stamina regen rate, the combat one (fCombatStaminaRegenRateMult 0.35). They showed the out-of-combat rate (wolf 10.25 vs 3.59, player 5.0 vs 1.75): Actor::GetActorValueRegenRate (38460) asks IsInCombat, which a copy answered with its own (no combat controller). Then a wolf fights the guest's player near the host's: its group targets both players, so the host's player (no group of its own, 41261) is in combat, and its copy on the guest reads it with the combat rate (41238).

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# hand-written: the expects name the measured combat rates (review), else as recorded; the bystander phase from
# bystander-player-copy-in-combat (merged here, its recorded staging)
# recorded: 20261123-195232-copy-regen-rate-in-combat.jsonl, 5 calls (scripts/check_scenarios.py)
NAME = 'copy-regen-rate-in-combat'
TAGS = ['combat', 'values']
DOC = "A host's wolf fights the host's player: on the guest, the wolf's copy and the host's player's copy show their owner's stamina regen rate, the combat one (fCombatStaminaRegenRateMult 0.35). They showed the out-of-combat rate (wolf 10.25 vs 3.59, player 5.0 vs 1.75): Actor::GetActorValueRegenRate (38460) asks IsInCombat, which a copy answered with its own (no combat controller). Then a wolf fights the guest's player near the host's: its group targets both players, so the host's player (no group of its own, 41261) is in combat, and its copy on the guest reads it with the combat rate (41238)."


def run(ctx):
    try:
        ctx.name_players()
        ctx.stage({'npcs': [{'name': 'wolf', 'base': '23ABE', 'frozen': False}], 'players': {'host': {'near': 'wolf', 'gap': 150}}})
        ctx.fight('', 'wolf', 1, False)
        # The combat rates, measured on the host (out of combat: 10.25 and 5.0), in both games.
        ctx.expect('wolf', 'actor', field='values.stamina_regen.rate', value=3.5875, seconds=3.0)
        ctx.expect('host_player', 'actor', field='values.stamina_regen.rate', value=1.75, seconds=3.0)
        ctx.unstage()
        ctx.stage({'npcs': [{'name': 'wolf2', 'base': '23ABE', 'frozen': False}], 'players': {'guest': {'near': 'wolf2', 'gap': 150}, 'host': {'near': 'wolf2', 'gap': 300}}})
        ctx.fight('client', 'wolf2', 1, False)
        ctx.expect('host_player', 'actor', within=5.0, value=True, field='ai_state.in_combat', seconds=3.0)
        ctx.expect('host_player', 'actor', within=5.0, value=1.75, field='values.stamina_regen.rate', seconds=3.0)
    finally:
        ctx.unstage()
