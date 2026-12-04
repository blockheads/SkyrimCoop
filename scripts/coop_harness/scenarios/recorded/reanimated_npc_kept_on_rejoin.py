"""A guest joining while a host NPC is reanimated gets a reanimated copy (life state 4, as its owner): the spawn carries
only IsDead, the life state comes with the copy's actor state part (ActorStateRules::FromPart1). docs/re/systems/reanimate.md"""
# hand-written: reanimated-npc-stands-on-copies' raise, then rejoin_client; the MCP was down (2026-12-04). It passed
# before any change: a check that the join keeps it so
NAME = 'reanimated-npc-kept-on-rejoin'
TAGS = ['death', 'magic', 'join']
DOC = "A guest joining while a host NPC is reanimated gets a reanimated copy (life state 4, as its owner): the spawn carries only IsDead, the life state comes with the copy's actor state part (ActorStateRules::FromPart1). docs/re/systems/reanimate.md"


def run(ctx):
    try:
        ctx.stage({'players': {'guest': {'near': 'host_player', 'bearing': 180, 'gap': 200}},
                   'npcs': [{'name': 'zombie', 'base': 'E9895', 'frozen': False}]})
        ctx.kill(target='zombie')
        ctx.reanimate(target='zombie')
        ctx.rejoin_client()  # its copy now comes from the join's spawn
        ctx.expect('zombie', 'actor', value=4, field='mod.runtime.life_state', seconds=10.0)
        ctx.expect('zombie', 'same_place', within=60.0, seconds=3.0)
        # Its end: a normal death on every game (ReanimateAshPile leaves its ash where it lies)
        ctx.kill(target='zombie')
    finally:
        ctx.unstage()
