"""Both games show Lydia turning to the speaker and looking back when the guest leaves.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261113-090948-npc-looks-at-guest-talker.jsonl, 7 calls (scripts/check_scenarios.py)
# recorded: 20261113-101954-npc-turns-body-to-guest-talker.jsonl, 12 calls (scripts/check_scenarios.py)
# hand-written: the host joins and the guest leaves, from npc-turns-when-talker-leaves (merged here, same staging)
NAME = 'npc-looks-at-guest-talker'
TAGS = ['ai', 'dialogue']
DOC = 'Both games show Lydia turn from the host to a guest behind her. When the host joins and the guest leaves, her gaze returns to the host.'


def run(ctx):
    try:
        ctx.name_players()
        # frozen off by hand: a frozen owner's slot never reached its copy (dialogue.md, Who the speaker looks at)
        ctx.stage({'players': {'host': {'near': 'lydia', 'gap': 150, 'bearing': 90},
                               'guest': {'near': 'lydia', 'gap': 110, 'bearing': 270}},
                   'npcs': [{'name': 'lydia', 'base': 'A2C8E', 'frozen': False}]})
        # Begin facing away from the guest. Body yaw (38011) and the head-track slot (39465) can disagree.
        ctx.talk('', 'lydia', [])
        ctx.expect('lydia', 'faces', within=20.0, of='host_player', seconds=4.0)
        ctx.close_dialogues()
        ctx.talk('client', 'lydia', [])
        ctx.expect('lydia', 'faces', within=20.0, of='guest_player', seconds=4.0)
        ctx.expect('lydia', 'actor', within=5.0, value='guest_player', field='ai_state.head_track', seconds=5.0)
        ctx.talk('', 'lydia', [])
        ctx.hold_key('client', 'Tab', 0.2)
        ctx.expect('lydia', 'actor', within=5.0, value='host_player', field='ai_state.head_track', seconds=5.0)
    finally:
        ctx.unstage()
