"""A quest moves the host's placed NPC to an exterior nobody has loaded: her reference has no parent cell there, so the removal must still say where she went, and the guest's copy must not stay on stage with no owner (ReadWhereabouts; bugs.md End comparisons, Olava).

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261106-105031-held-copy-goes-with-owner.jsonl, 18 calls (scripts/check_scenarios.py); earlier tries and the inn cut by hand: its containers differ at the end (bugs.md, End comparisons); the guest's enable by hand (HookEnable, copy-lifecycle.md)
from ...actions.actors import left_stage
from ...checks import actors
from ...checks.session import differences
from ...errors import cleanup
from ...evidence import check, until

NAME = 'held-copy-goes-with-owner'
TAGS = ['copies', 'npc']
DOC = "A quest moves the host's placed NPC to an exterior nobody has loaded: her reference has no parent cell there, so the removal must still say where she went, and the guest's copy must not stay on stage with no owner (ReadWhereabouts; bugs.md End comparisons, Olava)."


def run(ctx):
    def guest():
        return ctx.actor_place('client', 0x1A699)

    try:
        ctx.stage({'npcs': [{'name': 'olava', 'ref': '1A699', 'frozen': True}]})
        check(ctx, "[guest] Olava's placed copy is on stage", guest(),
              lambda row: differences(row, dict(copy=True, has_3d=True)), setup=True)
        ctx.console_on('', '1A699.moveto 1A69C')
        left_stage(ctx, 0x1A699, "[host] Olava has left", setup=True)
        until(ctx, "[guest] Olava retires without a model", guest, actors.retired, 10)
        ctx.console_on('client', '1A699.enable')
        check(ctx, "[guest] Olava stays retired after enable", guest(), actors.retired)
        ctx.expect('all', 'agree', within=5.0, seconds=5.0)
    finally:
        with cleanup(ctx):
            ctx.unstage()
