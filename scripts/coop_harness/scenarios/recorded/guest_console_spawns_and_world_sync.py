"""Guest console placeatme and world ref mutations route through the host and sync to both games

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261203-002726-guest_console_spawns_and_world_sync.jsonl, 8 calls (scripts/check_scenarios.py)
NAME = 'guest_console_spawns_and_world_sync'
TAGS = ['recorded']
DOC = 'Guest console placeatme and world ref mutations route through the host and sync to both games'


def run(ctx):
    try:
        ctx.console_on('client', 'player.placeatme 00064B33 1')
        ctx.console_on('client', 'player.placeatme 000A2C8E 1')
        ctx.console_on('client', 'C2CE8.disable')
        ctx.expect('all', 'agree', within=5.0, seconds=0.0)
    finally:
        ctx.unstage()
