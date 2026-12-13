"""Scenarios interface for the co-op harness."""
from ..actions.interface import spoken
from ..common import (
    ESCAPE_KEY,
    HOME_CELL,
    LEAVE_IT_BUTTON,
    OUTDOOR_CELL,
)
from ..comparisons import distance


def scenario_chat_reaches_everyone(ctx):
    """The client types a line (Enter, the text, Enter): both games show it under the client's name, and
    the client's character did not walk while it typed ("w" is forward). The host answers. A line
    abandoned with Escape reaches nobody."""
    client_name = ctx.player_record("client")["name"]
    host_name = ctx.player_record("")["name"]
    # Previous runs can still be in chat history. Observe cancellation before the next delivered guest line.
    run = ctx.game_frame("client")
    abandoned, hello, answer = f"never mind {run}", f"Hello there, wow! {run}", f"Welcome! {run}"
    before = ctx.player_snapshot("client")["placement"]["position"]

    ctx.open_chat("client")
    ctx.type_text("client", abandoned)
    ctx.wait_for("[client] the draft is visible before Escape", lambda: ctx.chat("client")["draft"] == abandoned, 5)
    ctx.tap_key("client", ESCAPE_KEY)
    ctx.wait_for("[client] the chat line is closed", lambda: not ctx.chat("client")["open"], 5)
    if not ctx.takes_input("client"):
        raise ctx.failure("[client] Escape in the chat opened a menu (the game got the key)")

    def received(instance):
        lines = ctx.chat(instance)["lines"]
        if any(line["text"] == abandoned for line in lines):
            raise ctx.failure(f"[{instance or 'host'}] a line abandoned with Escape appeared in chat")
        return spoken(lines, client_name, hello)

    ctx.say("client", hello)
    for name in ("", "client"):
        ctx.wait_for(f"[{name or 'host'}] shows the client's line", lambda name=name: received(name), 5)
    moved = distance(ctx.player_snapshot("client")["placement"]["position"], before)
    if moved > 5:
        raise ctx.failure(f"the client's character moved {moved:.0f} units while it typed")

    ctx.say("", answer)
    for name in ("", "client"):
        ctx.wait_for(f"[{name or 'host'}] shows the host's line",
                     lambda name=name: ctx.chat_has(name, host_name, answer), 5)
    ctx.hold()


def scenario_map_marker_reaches_everyone(ctx):
    """Outdoors, the client places a marker on its map: the host's map shows it at the same spot. Then the
    host places one: the client's moves there. The client removes it (P on it, "Remove It"): the host's
    goes too. (Each placement starts without a marker: one already there turns P into that box.)"""
    def clear_markers():
        for name in ("", "client"):
            if "MessageBoxMenu" in ctx.menus(name):   # a failure left the box up: it blocks the game until answered
                ctx.answer_marker_box(name, LEAVE_IT_BUTTON)
            ctx.player_command(name, {"cmd": "clear_map_marker"})
            ctx.wait_for(f"[{name or 'host'}] has no map marker", lambda name=name: not ctx.map_marker(name), 5)
    try:
        ctx.map_trip(OUTDOOR_CELL)
        clear_markers()
        placed = ctx.place_map_marker("client")
        ctx.wait_for("[host] shows the client's marker", lambda: ctx.same_marker(ctx.map_marker(""), placed), 5)

        clear_markers()
        placed = ctx.place_map_marker("")
        ctx.wait_for("[client] shows the host's marker", lambda: ctx.same_marker(ctx.map_marker("client"), placed), 5)

        ctx.remove_map_marker("client")
        ctx.wait_for("[host] the marker is gone", lambda: not ctx.map_marker(""), 5)
    finally:
        clear_markers()
        ctx.map_trip(HOME_CELL)
