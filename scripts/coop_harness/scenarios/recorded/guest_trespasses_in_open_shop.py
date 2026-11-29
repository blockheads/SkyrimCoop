"""In Belethor's shop at noon neither player trespasses and the guest's pick of his sale line opens barter: the owner's door unlock opens the cell (12981) on the host's game, and its flags reach the guest.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261129-111354-guest-trespasses-in-open-shop.jsonl, 4 calls (scripts/check_scenarios.py)
NAME = 'guest-trespasses-in-open-shop'
TAGS = ['crime', 'dialogue', 'scene', 'world']
DOC = "In Belethor's shop at noon neither player trespasses and the guest's pick of his sale line opens barter: the owner's door unlock opens the cell (12981) on the host's game, and its flags reach the guest."


def run(ctx):
    try:
        ctx.scene(save=None, at='coc WhiterunBelethorsGeneralGoods', pin=True)
        ctx.expect('player', 'trespass', within=5.0, value=False, seconds=5.0)
        ctx.talk('client', 'belethor', ['sale'])
    finally:
        ctx.unstage()
