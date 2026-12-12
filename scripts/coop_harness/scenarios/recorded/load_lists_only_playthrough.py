"""The host opens the current character's saves, then sees both playthroughs and Show all saves with T.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261127-183227-load-lists-only-playthrough.jsonl, 6 calls (scripts/check_scenarios.py)
# hand-written: session R3 now permits a host to load any save. Keep the recorded scenario name.
from ..join import check_host_catalogue

NAME = 'load-lists-only-playthrough'
TAGS = ['load', 'saves']
DOC = "The host's Journal opens the loaded character's saves and lets the player select other playthroughs."


def run(ctx):
    try:
        check_host_catalogue(ctx)
    finally:
        ctx.unstage()
