"""A guest's console teachword and unlockword teach its own player, not the host's (the fus-ro-dah guest shouts teach their words this way).

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# hand-written: recorded through the MCP (20261204-164817), then its checks folded into console_teaches_own_word
# after review: both games start without the word and the other game is read once its routed work could land
NAME = 'guest-console-teaches-own-word'
TAGS = ['console', 'shouts']
DOC = "A guest's console teachword and unlockword teach its own player, not the host's (the fus-ro-dah guest shouts teach their words this way)."


def run(ctx):
    try:
        ctx.console_teaches_own_word(instance='client', word=0x13E22)
    finally:
        ctx.unstage()
