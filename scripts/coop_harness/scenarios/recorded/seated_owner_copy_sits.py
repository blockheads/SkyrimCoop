"""The party arrives in Riverwood, where Embry is already seated eating at his table on the host: his copy on the guest must read seated too (sit_sleep 3). It read 0 while its graph played the seated idle: a copy takes its owner's flags from the spawn's snapshot, and a sync point carried none, so an owner seated before its copy's stream began (ChairEnterHandler 42831 sets 3 on the enter event) never passed it on.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261206-012036-seated-owner-copy-sits.jsonl, 7 calls (scripts/check_scenarios.py)
NAME = 'seated-owner-copy-sits'
TAGS = ['copies', 'furniture', 'scene']
DOC = "The party arrives in Riverwood, where Embry is already seated eating at his table on the host: his copy on the guest must read seated too (sit_sleep 3). It read 0 while its graph played the seated idle: a copy takes its owner's flags from the spawn's snapshot, and a sync point carried none, so an owner seated before its copy's stream began (ChairEnterHandler 42831 sets 3 on the enter event) never passed it on."


def run(ctx):
    try:
        ctx.scene(save=None, at='coc Riverwood', pin=True)
        ctx.name_handle('embry', {'host': 218380, 'guest': 218380})
        ctx.expect('embry', 'actor', within=5.0, value=3, field='state.sit_sleep', seconds=5.0)
    finally:
        ctx.unstage()
