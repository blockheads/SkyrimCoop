"""A copy's instant-set clip loads keep their callbacks while queued. The guest crashed in the animation file job (63997+0xC1) calling a load's freed callback: a copy's next instant idle replaced the process's callback slot (39731), or the interaction's end (39798) released it beside a kept set, while the load naming it was queued.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261128-145904-instant-clip-load-replaced.jsonl, 5 calls (scripts/check_scenarios.py)
NAME = 'instant_clip_load_replaced'
TAGS = ['animation', 'copies', 'own-checks']  # a live town held 45 s: its ambient differences are bugs.md's
DOC = "A copy's instant-set clip loads keep their callbacks while queued. The guest crashed in the animation file job (63997+0xC1) calling a load's freed callback: a copy's next instant idle replaced the process's callback slot (39731), or the interaction's end (39798) released it beside a kept set, while the load naming it was queued."


def run(ctx):
    try:
        ctx.scene(save=None, at='coc Riverwood', pin=True)  # hand-written: recorded on a duo booted in Riverwood
        ctx.hold_clip_loads(instance='client', held=True)
        ctx.expect_instant_callbacks_held(instance='client', seconds=45)
    finally:
        ctx.unstage()
