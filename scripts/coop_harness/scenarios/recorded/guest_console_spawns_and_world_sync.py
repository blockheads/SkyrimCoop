"""Guest console placeatme and world ref mutations route through the host and sync to both games

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261203-002726-guest_console_spawns_and_world_sync.jsonl, 8 calls (scripts/check_scenarios.py)
NAME = 'guest_console_spawns_and_world_sync'
TAGS = ['recorded']
DOC = 'Guest console placeatme and world ref mutations route through the host and sync to both games'


CHEST, WHEEL = 0xC2CE8, 0x64B33


def wheels(ctx, instance):
    """That game's enabled cheese wheels a console placed (created references)."""
    return {ref for ref, row in ctx.world_state(instance).items()
            if row.get('base') == WHEEL and ref >= 0xFF000000 and not row.get('flags', 0) & 0x800}


def run(ctx):
    # By hand: the wheels and the chest's state from before, so the cleanup undoes only this run's.
    before = {instance: wheels(ctx, instance) for instance in ('', 'client')}
    chest_off = bool((ctx.world_state('', [CHEST]).get(CHEST) or {}).get('flags', 0) & 0x800)
    try:
        ctx.console_on('client', 'player.placeatme 00064B33 1')
        ctx.console_on('client', 'player.placeatme 000A2C8E 1')
        ctx.console_on('client', 'C2CE8.disable')
        ctx.find('Lydia', 'lydia')
        for label, instance in (('host', ''), ('guest', 'client')):
            ctx.wait_for(
                f'[{label}] spawned cheese wheel exists',
                lambda i=instance: wheels(ctx, i) - before[i],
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
        # By hand: this run's wheels deleted and the test-room chest as it was, for the flows after
        # (guest-container-theft-is-stolen aims at the chest; a load after it compared the created wheel). A cleanup
        # error is the runner's to report, after the flow's own failure; unstage runs regardless.
        def chest_back(instance):
            row = ctx.world_state(instance, [CHEST]).get(CHEST)
            return row is not None and bool(row.get('flags', 0) & 0x800) == chest_off and (chest_off or row.get('has_3d'))

        def clean():
            ctx.console_on('', f"C2CE8.{'disable' if chest_off else 'enable'}")
            for ref in wheels(ctx, '') - before['']:
                ctx.console_on('', f'{ref:X}.disable')
                ctx.console_on('', f'{ref:X}.markfordelete')
            for label, instance in (('host', ''), ('guest', 'client')):
                ctx.wait_for(f'[{label}] C2CE8 as before the flow', lambda i=instance: chest_back(i), 5)
                ctx.wait_for(f"[{label}] this run's cheese wheels are gone", lambda i=instance: not wheels(ctx, i) - before[i], 5)

        for step in (clean, ctx.unstage):
            try:
                step()
            except Exception as error:
                ctx.cleanup_errors.append(error)
