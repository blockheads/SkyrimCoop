"""A wolf fights the guest's player near the host's player: the wolf's group targets both players, so both are in combat (PlayerCharacter::UpdateInCombat 41238). The host's player has no group of its own (41261 makes it only for an enemy whose target is that player), so its copy on the guest read out of combat: in_combat false, stamina regen 5.0 against 1.75.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261129-101121-bystander-player-copy-in-combat.jsonl, 8 calls (scripts/check_scenarios.py)
NAME = 'bystander-player-copy-in-combat'
TAGS = ['combat', 'values']
DOC = "A wolf fights the guest's player near the host's player: the wolf's group targets both players, so both are in combat (PlayerCharacter::UpdateInCombat 41238). The host's player has no group of its own (41261 makes it only for an enemy whose target is that player), so its copy on the guest read out of combat: in_combat false, stamina regen 5.0 against 1.75."


def run(ctx):
    try:
        ctx.name_players()
        ctx.stage({'npcs': [{'name': 'wolf', 'base': '23ABE', 'frozen': False}], 'players': {'guest': {'near': 'wolf', 'gap': 150}, 'host': {'near': 'wolf', 'gap': 300}}})
        ctx.fight('client', 'wolf', 1, False)
        ctx.expect('host_player', 'actor', within=5.0, value=True, field='ai_state.in_combat', seconds=3.0)
        ctx.expect('host_player', 'actor', within=5.0, value=1.75, field='values.stamina_regen.rate', seconds=3.0)
    finally:
        ctx.unstage()
