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
        # By hand: the test-room chest enabled again and the cheese wheels deleted, for the flows after
        # (guest-container-theft-is-stolen aims at the chest; a load after it compared the created wheel).
        ctx.console_on('', 'C2CE8.enable')
        wheels = lambda i: [ref for ref, row in ctx.world_state(i).items()
                            if row.get('base') == 0x64B33 and ref >= 0xFF000000 and not row.get('flags', 0) & 0x800]
        for ref in wheels(''):
            ctx.console_on('', f'{ref:X}.disable')
            ctx.console_on('', f'{ref:X}.markfordelete')
        ctx.wait_for('[guest] the spawned cheese wheels are gone', lambda: not wheels('client'), 5)
        for instance in ('', 'client'):
            ctx.wait_for(f"[{instance or 'host'}] C2CE8 enabled again",
                         lambda i=instance: not (ctx.world_state(i, [0xC2CE8]).get(0xC2CE8) or {}).get('flags', 0) & 0x800, 5)
        ctx.unstage()
