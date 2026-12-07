"""Guest console placeatme and world ref mutations route through the host and sync to both games

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261203-002726-guest_console_spawns_and_world_sync.jsonl, 8 calls (scripts/check_scenarios.py)
NAME = 'guest_console_spawns_and_world_sync'
TAGS = ['recorded', 'console', 'world']
DOC = 'Guest console placeatme and world ref mutations route through the host and sync to both games'


def run(ctx):
    try:
        ctx.console_on('client', 'player.placeatme 00064B33 1')
        ctx.console_on('client', 'player.placeatme 000A2C8E 1')
        ctx.console_on('client', 'C2CE8.disable')
        ctx.find('Lydia', 'lydia')
        for label, instance in (('host', ''), ('guest', 'client')):
            ctx.wait_for(
                f'[{label}] spawned cheese wheel exists',
                lambda i=instance: any(row.get('base') == 0x64B33 for row in ctx.world_state(i).values()),
                5,
            )
            ctx.wait_for(
                f'[{label}] C2CE8 disabled',
                lambda i=instance: bool((ctx.world_state(i, [0xC2CE8]).get(0xC2CE8) or {}).get('flags', 0) & 0x800),
                5,
            )
        ctx.expect('lydia', 'guest_npcs', seconds=2.0)
        ctx.expect('all', 'agree', within=5.0, seconds=0.0)
    finally:
        ctx.unstage()
