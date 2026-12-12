"""A friend joining as a Steam invite does picks its character in the join panel: first the one the host's world keeps (its row's number key), then the character of a save of its own it loaded, which joins as the friend's second character in the host's save. After the first join the cell's animated objects end as the host's.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261128-235848-guest-picks-character-at-join.jsonl, 15 calls (scripts/check_scenarios.py)
# hand-written: the own-save row is gone (one id per character, save-game.md "As built"); the save is loaded by the player;
# the animated objects' poses after the kept character's join, from guest-joins-from-main-menu-as-kept-character (merged here)
from contextlib import ExitStack
from uuid import uuid4

from ...game import between_visits, player_loaded
from .. import native_save
from ..join import poses_end_as_hosts

NAME = 'guest-picks-character-at-join'
TAGS = ['join', 'session']
DOC = "A friend joining as a Steam invite does picks its character in the join panel: first the one the host's world keeps (its row's number key), then the character of a save of its own it loaded, which joins as the friend's second character in the host's save. After the first join the cell's animated objects end as the host's."


def run(ctx):
    key = ctx.player_record("client")["key"]  # the character's id
    with ExitStack() as files:
        files.callback(ctx.unstage)
        kept = ctx.kept_records(instance='')[key]
        ctx.guest_leaves_to_main_menu()
        ctx.joins_picking(what="the friend picks its character kept in the host's world", kind='kept', name=kept["name"], key=key)
        ctx.expect_plays(key=key, name=kept["name"])
        poses_end_as_hosts(ctx)
        source = native_save.save_path(ctx, "host", "Pick" + uuid4().hex[:16])
        planted = native_save.save_path(ctx, "guest", "Save900_0BEEF001_0_4F776E_Tamriel_000001_20260101120000_1_1")
        native_save.checkpoint(ctx, files, source, planted)
        prior = set(ctx.kept_records(""))
        saved = ctx.player_record("")["name"]  # the host's player, the save's
        # A guest that leaves is at the main menu; the player loads its own save from there.
        ctx.guest_leaves_to_main_menu()
        ctx.console_on(instance='client', command=f'load {planted.stem}')
        ctx.wait_for("[client] its player loads the save of its own",
                     lambda: player_loaded(status := ctx.guest.read_status() or {}) and between_visits(status)
                     and ctx.player_record("client")["name"] == saved, 120)
        ctx.joins_picking(what="the friend picks the character its game plays", kind='bring', name=saved)
        second = ctx.player_record("client")["key"]
        if second in prior:
            raise ctx.failure(f"[client] the save's character reused a kept id {second}")
        ctx.expect_plays(key=second, name=saved)
        # Back as its first character for the flows after this one.
        ctx.guest_leaves_to_main_menu()
        ctx.joins_picking(what="the friend joins again as its first character", kind='kept', key=key)
        ctx.expect_plays(key=key)
