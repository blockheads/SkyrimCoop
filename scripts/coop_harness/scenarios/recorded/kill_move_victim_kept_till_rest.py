"""A guest's kill move on a host bandit: the guest keeps its victim until it is dead and its ragdoll has come to rest, then gives it back; the host's bandit is dead and both bodies lie alike.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261208-215248-kill-move-victim-kept-till-rest.jsonl, 7 calls (scripts/check_scenarios.py)
# hand-written: strict=True and one call, the second was the same check once kill_move_on read the give-back
NAME = 'kill-move-victim-kept-till-rest'
TAGS = ['copies', 'kill-move']
DOC = "A guest's kill move on a host bandit: the guest keeps its victim until it is dead and its ragdoll has come to rest, then gives it back; the host's bandit is dead and both bodies lie alike."


def run(ctx):
    try:
        ctx.kill_move_on(attacker='client', base='0003DE53', weapon=77495, strict=True)
    finally:
        ctx.unstage()
