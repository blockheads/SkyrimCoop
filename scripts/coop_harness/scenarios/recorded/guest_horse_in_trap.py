"""A guest rides its horse onto a bear trap the host placed ahead of it: the horse, the guest's own actor, takes the trap's hit once on the guest's game and the host's copy shows it (bugs.md "A guest's horse in a trap": its contact was dropped on the guest, the script's hit on the host).

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# hand-written: from the recording below, its engine_events probe dropped
# recorded: 20261129-144642-guest-horse-in-trap.jsonl, 7 calls (scripts/check_scenarios.py)
NAME = 'guest-horse-in-trap'
TAGS = ['mounts', 'scene', 'traps']
DOC = 'A guest rides its horse onto a bear trap the host placed ahead of it: the horse, the guest\'s own actor, takes the trap\'s hit once on the guest\'s game and the host\'s copy shows it (bugs.md "A guest\'s horse in a trap": its contact was dropped on the guest, the script\'s hit on the host).'


def run(ctx):
    try:
        ctx.scene(save=None, at='coc Riverwood', pin=False)
        ctx.spawn_horse(instance='client')
        ctx.use('client', 'horse')
        ctx.wait_seated(instance='client')
        ctx.rider_meets_trap(instance='client', horse='horse')
    finally:
        ctx.unstage()
