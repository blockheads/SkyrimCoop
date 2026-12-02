"""The host's game marks a placed NPC deleted (a quest's Delete, no Disable first) while a guest talks to it: the engine frees the actor's process and its handle stays valid, so UpdateInDialogue (37541) faulted on the null process (GetLipData). The conversation ends on both games and neither crashes, and the guest can talk to the next NPC.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261106-105213-placed-speaker-deleted-mid-conversation.jsonl, 6 calls (scripts/check_scenarios.py); the end's wait by hand: expect dialogue needs both menus; edited: Vilkas staged unfrozen (talk refuses a frozen speaker: its lines never end)
# hand-written: the next conversation after the delete, from dialogue-npc-removed-mid-conversation (merged here)
from ...common import LYDIA

NAME = 'placed-speaker-deleted-mid-conversation'
TAGS = ['copies', 'dialogue']
DOC = "The host's game marks a placed NPC deleted (a quest's Delete, no Disable first) while a guest talks to it: the engine frees the actor's process and its handle stays valid, so UpdateInDialogue (37541) faulted on the null process (GetLipData). The conversation ends on both games and neither crashes, and the guest can talk to the next NPC."


def run(ctx):
    following = None
    try:
        ctx.stage({'players': {'guest': {'near': 'vilkas', 'gap': 110}}, 'npcs': [{'name': 'vilkas', 'ref': '1A695', 'frozen': False}]})
        ctx.talk('client', 'vilkas', [])
        ctx.console_on('', '1A695.markfordelete')
        ctx.wait_for('[client] its menu closes', lambda: ctx.menu_closed('client'), 10)
        ctx.wait_for('[both] the conversation ends', lambda: not ctx.dialogue('').get('speaker') and not ctx.dialogue('client').get('speaker'), 10)
        following, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
        ctx.place_before('client', copy, 110)
        ctx.activate_on('client', copy)
        ctx.wait_for(f'[client] talking to the next copy {copy:08X} opens the menu', lambda: ctx.talking_to('client', copy), 10)
    finally:
        ctx.close_dialogues()
        if following is not None:
            ctx.remove_host_npc(following)
        ctx.unstage()
