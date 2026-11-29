"""A guest picks "Follow me. I need your help." (B0EE6, a goodbye with an end script) on a placed Lydia: the host's background conversation runs the line and its script, Lydia follows the guest's character and every menu agrees.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261129-094839-guest-recruits-lydia.jsonl, 5 calls (scripts/check_scenarios.py)
NAME = 'guest-recruits-lydia'
TAGS = ['dialogue', 'followers', 'npc']
DOC = 'A guest picks "Follow me. I need your help." (B0EE6, a goodbye with an end script) on a placed Lydia: the host\'s background conversation runs the line and its script, Lydia follows the guest\'s character and every menu agrees.'


def run(ctx):
    try:
        ctx.name_players()
        ctx.stage({'players': {'guest': {'near': 'host_player', 'gap': 150}}, 'npcs': [{'name': 'lydia', 'base': 'A2C8E', 'frozen': False}]})
        ctx.talk('client', 'lydia', ['Follow me'])
        ctx.expect('lydia', 'actor', within=5.0, game='host', value='guest_player', field='ai.follow_target', seconds=10.0)
        ctx.expect('lydia', 'dialogue', within=5.0, seconds=0.0)
        ctx.expect_conversation_over(10)  # added after review: the dialogue check compares open menus only
    finally:
        ctx.unstage()
