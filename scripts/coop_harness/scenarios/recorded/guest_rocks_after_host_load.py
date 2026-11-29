"""The test cell WarehouseTraps: the guest trips a falling-rock trap (7998B), then the host loads a save from before it. Both games' rocks hang again as the save has them (keyframed, the host's place) and stay hanging: the host's game kept the trap's dynamic type past its party load and sent it, and the guest's rocks fell anew (2026-11-29).

Played with the repro MCP (docs/design/repro-mcp.md)."""
# hand-written: from the MCP session of 2026-11-29 (checkpoint, expect_trap_hurts, retry, then world_state read by
# hand); the reads became the verbs body_readings and expect_bodies_as_host (scripts/check_scenarios.py)
NAME = 'guest_rocks_after_host_load'
TAGS = ['physics', 'scene', 'traps', 'load']
DOC = "The test cell WarehouseTraps: the guest trips a falling-rock trap (7998B), then the host loads a save from before it. Both games' rocks hang again as the save has them (keyframed, the host's place) and stay hanging."


def run(ctx):
    try:
        ctx.scene(save=None, at='coc WarehouseTraps', pin=True)
        rocks = ['79974', '79973']
        hanging = ctx.body_readings(rocks, motion=4)
        ctx.checkpoint('rocks-hang')
        ctx.expect_trap_hurts(who='guest', at=[5120, -2491, -121], away=[5110, -2280, -121], rounds=1, seconds=6, health=100)
        ctx.retry('rocks-hang')
        ctx.expect_bodies_as_host(rocks, seconds=5, like=hanging)
    finally:
        ctx.unstage()
