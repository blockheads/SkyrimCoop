"""The host's script takes a party item from its player (RemoveItem with no stack, as a quest script or the console does): no player or copy carries it any more.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261204-203745-party-item-removed-by-script.jsonl, 5 calls (scripts/check_scenarios.py)
NAME = 'party-item-removed-by-script'
TAGS = ['inventory', 'party-items', 'quest']
DOC = "The host's script takes a party item from its player (RemoveItem with no stack, as a quest script or the console does): no player or copy carries it any more."


def run(ctx):
    try:
        ctx.alias_item(item=477179, taker='guest')
        ctx.expect('747FB', 'party_carry', within=5.0, value=[1], seconds=10.0)
        ctx.console_on('', 'player.removeitem 747FB 1')
        ctx.expect('747FB', 'party_carry', within=5.0, value=[0], seconds=5.0)
    finally:
        ctx.console_on('', 'resetquest 39645')  # the guest's carried one goes back with the baseline's reset
        ctx.unstage()
