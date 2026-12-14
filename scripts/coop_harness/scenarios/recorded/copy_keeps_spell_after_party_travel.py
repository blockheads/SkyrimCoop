"""The host's player holds a spell (Healing, late save); after the party travels, the guest's copy of that player holds it too. The copy's move to the new cell drops its selected spells; the equipment snapshot must put them back.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# hand-written: verify the loaded spell before travelling so two empty hands cannot agree.
from ...common import HEALING
from ...errors import Inconclusive

NAME = 'copy-keeps-spell-after-party-travel'
TAGS = ['equipment', 'hands', 'late-save', 'magic', 'scene']
SAVE = 'LateAfterDragonslayerBackinSkyrim'
DOC = "The host's player holds a spell (Healing, late save); after the party travels, the guest's copy of that player holds it too. The copy's move to the new cell drops its selected spells; the equipment snapshot must put them back."


def run(ctx):
    try:
        ctx.needs_save(SAVE)
        ctx.scene(save=None, at='coc Riverwood', pin=True)
        hands = ctx.expect('host_player', 'actor', field='state.hands', seconds=8.0)['state.hands']['host']
        if not isinstance(hands, list) or len(hands) != 2 or HEALING not in hands:
            raise Inconclusive(f"The late save needs Healing equipped, got {hands!r}")
        ctx.go_far('', 'coc RiverwoodSleepingGiantInn')
        ctx.arrives_with_party('client', 3000.0)
        ctx.expect('host_player', 'actor', value=hands, field='state.hands', seconds=8.0)
    finally:
        ctx.unstage()
