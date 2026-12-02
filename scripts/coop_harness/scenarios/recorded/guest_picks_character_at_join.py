"""A friend joining as a Steam invite does picks its character in the join panel: first the one the host's world keeps (its row's number key), then a save of its own, which loads first and joins as the friend's second character in the host's save. After the first join the cell's animated objects end as the host's.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261128-235848-guest-picks-character-at-join.jsonl, 15 calls (scripts/check_scenarios.py)
# hand-written: the animated objects' poses after the kept character's join, from
# guest-joins-from-main-menu-as-kept-character (merged here)
from ..join import poses_end_as_hosts
NAME = 'guest-picks-character-at-join'
TAGS = ['join', 'session']
DOC = "A friend joining as a Steam invite does picks its character in the join panel: first the one the host's world keeps (its row's number key), then a save of its own, which loads first and joins as the friend's second character in the host's save. After the first join the cell's animated objects end as the host's."


def run(ctx):
    # The client's account key (its id or Steam id, a second character's /2 cut): edited from the recording's literal.
    key = ctx.player_record("client")["key"].split("/")[0]
    try:
        kept = ctx.kept_records(instance='')[key]
        ctx.guest_leaves_to_main_menu()
        ctx.joins_picking(what="the friend picks its character kept in the host's world", kind='kept')
        ctx.expect_plays(key=key, name=kept["name"])
        poses_end_as_hosts(ctx)
        ctx.console_on(instance='', command='save PickSource')
        ctx.plant_save_from(instance='client', source='host', save='PickSource')
        saved = ctx.player_record("")["name"]  # the host's player, the save's
        ctx.guest_leaves_to_main_menu()
        ctx.joins_picking(what='the friend picks a save of its own', kind='own_save', name=saved)
        ctx.expect_plays(key=f'{key}/2', name=saved)
        # Back as its first character for the flows after this one.
        ctx.guest_leaves_to_main_menu()
        ctx.joins_with_world("the friend joins again as its first character")
        ctx.expect_plays(key=key)
    finally:
        ctx.drop_planted_saves(instance='client')
        ctx.player_command(instance='', request={'cmd': 'forget_record', 'key': f'{key}/2'})
        ctx.drop_save(instance='', name='PickSource')
        ctx.unstage()
