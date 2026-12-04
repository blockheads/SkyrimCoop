"""A guest's console teachword and unlockword teach its own player, not the host's (the fus-ro-dah guest shouts teach their words this way).

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261204-164817-guest-console-teaches-own-word.jsonl, 4 calls (scripts/check_scenarios.py)
NAME = 'guest-console-teaches-own-word'
TAGS = ['console', 'shouts']
DOC = "A guest's console teachword and unlockword teach its own player, not the host's (the fus-ro-dah guest shouts teach their words this way)."


def run(ctx):
    try:
        ctx.console_on('client', 'player.teachword 13E22')
        ctx.console_on('client', 'player.unlockword 13E22')
        ctx.expect_own_word(instance='client', word=81442)
    finally:
        ctx.unstage()
