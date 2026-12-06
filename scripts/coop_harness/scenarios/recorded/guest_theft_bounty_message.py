"""A guest steals the host's created dagger owned by Orgnar, seen by a bystander, the far host beside the owner: the party's bounty shows in both games, and the guest's HUD shows the host's "N bounty added to <hold>" line (docs/re/systems/crime.md, "Every player hears the bounty"). Staged in the open hall: a witness stood blind behind the archway's wall fell out of the world (2026-12-05).

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261205-170443-guest-theft-bounty-message.jsonl, 20 calls; a doubled name_players taken out, the bounty and HUD marks read before the theft made variables after review, the host's drop made a placed object, the owner's gap 150 made 100 (scripts/check_scenarios.py)
NAME = 'guest-theft-bounty-message'
TAGS = ['crime']
DOC = 'A guest steals the host\'s created dagger owned by Orgnar, seen by a bystander, the far host beside the owner: the party\'s bounty shows in both games, and the guest\'s HUD shows the host\'s "N bounty added to <hold>" line (docs/re/systems/crime.md, "Every player hears the bounty"). Staged in the open hall: a witness stood blind behind the archway\'s wall fell out of the world (2026-12-05).'


def run(ctx):
    try:
        ctx.name_players()
        ctx.report_crimes()
        ctx.use_up_warnings()
        ctx.stage({'npcs': [{'name': 'owner', 'base': '13479', 'frozen': False}, {'name': 'bystander', 'base': '13475', 'frozen': False}]})
        ctx.stage({'players': {'host': {'near': 'bystander', 'gap': 150}}})
        # Placed, not dropped: a drop beside a bystander can start WIRemoveItem02, whose bystander picks it up.
        ctx.stage({'objects': [{'name': 'dagger', 'base': '1397E'}]})
        ctx.own(target='dagger', owner='13479')
        ctx.stage({'players': {'guest': {'near': 'dagger', 'gap': 100}}})
        ctx.stand_witness(npc='bystander', near='guest_player')
        ctx.stage({'players': {'host': {'near': 'guest_player', 'gap': 800}}})
        ctx.stand_witness(npc='owner', near='host_player', gap=100)  # 150 found no clear side by the hall's far wall
        ctx.witness_faces(npc='bystander', toward='guest_player')
        before = ctx.bounty_total()
        mark = ctx.hud_mark()
        ctx.use('client', 'dagger')
        ctx.expect_bounty(at_least=before + 1, seconds=10)
        ctx.expect_bounty_message(mark=mark, seconds=5)
    finally:
        ctx.unstage()
