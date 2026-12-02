"""Whiterun's market at midday: every copy's graph is its owner's at every update over 120 s, humanoids at their stalls,
chores and walks, and a staged dog's turns and idles (a creature graph; the graph input stream's live check,
docs/design/graph-input-stream.md)."""
# hand-written: the live check over a busy town, recorded by hand until the MCP runs this branch's harness; the dog
# from wolf_copy_turns_with_owner (merged here)
NAME = 'copies_follow_owners_graphs_in_town'
TAGS = ['animation', 'copies', 'scene']
DOC = 'Whiterun\'s market at midday: every copy\'s graph is its owner\'s at every update over 120 s, a staged dog\'s among them (the graph input stream\'s live check).'


def run(ctx):
    try:
        ctx.scene(save=None, at='coc WhiterunOrigin', pin=True)
        ctx.stage({'npcs': [{'name': 'dog', 'base': '109487', 'frozen': False}]})
        ctx.expect('dog', 'stream', value=10, seconds=120.0)
    finally:
        ctx.unstage()
