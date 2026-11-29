"""In Belethor's shop at noon the guest's player is no trespasser, as the host's is, and can talk to him: the owner's door unlock opens the cell (12981) on the host's game only.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261129-104646-guest-trespasses-in-open-shop.jsonl, 4 calls (scripts/check_scenarios.py)
NAME = 'guest-trespasses-in-open-shop'
TAGS = ['crime', 'dialogue', 'scene', 'world']
DOC = "In Belethor's shop at noon the guest's player is no trespasser, as the host's is, and can talk to him: the owner's door unlock opens the cell (12981) on the host's game only."


def run(ctx):
    try:
        ctx.scene(save=None, at='coc WhiterunBelethorsGeneralGoods', pin=True)
        ctx.expect('player', 'trespass', within=5.0, seconds=5.0)
    finally:
        ctx.unstage()
