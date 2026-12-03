"""A friend joining as a Steam invite does picks its character in the join panel: first the one the host's world keeps (its row's number key), then the character of a save of its own it loaded, which joins as the friend's second character in the host's save. After the first join the cell's animated objects end as the host's.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261128-235848-guest-picks-character-at-join.jsonl, 15 calls (scripts/check_scenarios.py)
# hand-written: the own-save row is gone (one id per character, save-game.md "As built"); the save is loaded by the player;
# the animated objects' poses after the kept character's join, from guest-joins-from-main-menu-as-kept-character (merged here)
from ..join import poses_end_as_hosts
NAME = 'guest-picks-character-at-join'
TAGS = ['join', 'session']
DOC = "A friend joining as a Steam invite does picks its character in the join panel: first the one the host's world keeps (its row's number key), then the character of a save of its own it loaded, which joins as the friend's second character in the host's save. After the first join the cell's animated objects end as the host's."


def run(ctx):
    key = ctx.player_record("client")["key"]  # the character's id
    second = None
    try:
        kept = ctx.kept_records(instance='')[key]
        ctx.guest_leaves_to_main_menu()
        ctx.joins_picking(what="the friend picks its character kept in the host's world", kind='kept', name=kept["name"])
        ctx.expect_plays(key=key, name=kept["name"])
        poses_end_as_hosts(ctx)
        ctx.console_on(instance='', command='save PickSource')
        planted = ctx.plant_save_from(instance='client', source='', save='PickSource')["planted"]
        saved = ctx.player_record("")["name"]  # the host's player, the save's
        # A guest that leaves is at the main menu; the player loads its own save from there.
        ctx.guest_leaves_to_main_menu()
        ctx.console_on(instance='client', command=f'load {planted}')
        ctx.wait_for("[client] its player loads the save of its own",
                     lambda: not ctx.game_state("client").get("main_menu") and "Loading Menu" not in ctx.menus("client")
                     and ctx.player_record("client")["name"] == saved, 120)
        ctx.joins_picking(what="the friend picks the character its game plays", kind='bring', name=saved)
        second = ctx.player_record("client")["key"]
        if second == key:
            raise ctx.failure(f"[client] the save's character joined under its first character's id {key}")
        ctx.expect_plays(key=second, name=saved)
        # Back as its first character for the flows after this one.
        ctx.guest_leaves_to_main_menu()
        ctx.joins_picking(what="the friend joins again as its first character", kind='kept', key=key)
        ctx.expect_plays(key=key)
    finally:
        ctx.drop_planted_saves(instance='client')
        if second:
            ctx.player_command(instance='', request={'cmd': 'forget_record', 'key': second})
            ctx.player_command(instance='client', request={'cmd': 'forget_record', 'key': second, 'here': True})
        ctx.drop_save(instance='', name='PickSource')
        ctx.unstage()
