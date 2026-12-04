"""A host NPC raised by a Reanimate spell (Dread Zombie, 16C3F) stays dead on the guest's copy and runs in place: the owner reaches life state 4 at GetUpEnd (Character::FinishReanimate 38820) with no death event and follows its caster; the copy plays the get-up and the walk but stays life state 2 where it stood up. Playtest 2026-12-02 (Bleak Falls Barrow). docs/re/systems/reanimate.md

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261203-113043-reanimated-copy-follows.jsonl, 14 calls (scripts/check_scenarios.py)
# Trimmed by hand: the export also took the session's Bleak Falls Barrow ambush steps (that wake synced fine); the
# guest stands south and the host walks north: the draugr's ash pile (ReanimateAshPile) must lie off both players'
# home spots, where cleanup puts them back.
NAME = 'reanimated-npc-stands-on-copies'
TAGS = ['death', 'magic']
DOC = "A host NPC raised by a Reanimate spell (Dread Zombie, 16C3F) stays dead on the guest's copy and runs in place: the owner reaches life state 4 at GetUpEnd (Character::FinishReanimate 38820) with no death event and follows its caster; the copy plays the get-up and the walk but stays life state 2 where it stood up. Playtest 2026-12-02 (Bleak Falls Barrow). docs/re/systems/reanimate.md"


def run(ctx):
    try:
        ctx.stage({'players': {'guest': {'near': 'host_player', 'bearing': 180, 'gap': 200}},
                   'npcs': [{'name': 'zombie', 'base': 'E9895', 'frozen': False}]})
        ctx.kill(target='zombie')
        ctx.turn_to('', face='zombie')  # both players watch the body get up
        ctx.turn_to('client', face='zombie')
        ctx.reanimate(target='zombie')
        ctx.turn_to('', yaw=0)  # north: off the line between the players' home spots, where cleanup puts them back
        ctx.hold_key('', 'W', 4.0)  # the raised draugr follows its caster
        ctx.comes_near(target='zombie', within=400.0)  # caught up: it stops 250-320 behind
        ctx.expect('zombie', 'same_place', within=60.0, seconds=3.0)
        ctx.expect('zombie', 'actor', within=5.0, value=False, field='state.dead', seconds=2.0)
        # Its end: a normal death on every game; ReanimateAshPile (10EAD9) leaves an ash pile where it lies.
        ctx.kill(target='zombie')
    finally:
        ctx.unstage()
