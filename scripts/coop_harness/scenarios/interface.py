"""Chat and a shared native map marker."""
from ..actions.dialogue import input_state
from ..actions.interface import wait_chat, wait_pin
from ..checks import dialogue, interface
from ..common import ESCAPE_KEY, HOME_CELL, LEAVE_IT_BUTTON, OUTDOOR_CELL
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until


def scenario_chat_reaches_everyone(ctx):
    """Cancel a draft, type a greeting without walking, then hear the host's reply."""
    guest, host = ctx.player_record("client").get("name"), ctx.player_record("").get("name")
    run = ctx.game_frame("client")
    if not all(isinstance(name, str) and name for name in (guest, host)) or not run:
        raise Inconclusive("need both chat names and a game frame to distinguish earlier messages")
    abandoned, hello, answer = f"never mind {run}", f"Hello there, wow! {run}", f"Welcome! {run}"
    before = _position(ctx)
    _cancel_draft(ctx, abandoned)
    _exchange(ctx, "client", guest, hello, abandoned)
    check(ctx, "the guest stood still while typing", dict(before=before, after=_position(ctx)), interface.typed_in_place)
    _exchange(ctx, "", host, answer, abandoned)
    ctx.hold()


def _position(ctx):
    return (ctx.player_snapshot("client").get("placement") or {}).get("position")


def _cancel_draft(ctx, text):
    ctx.open_chat("client")
    ctx.type_text("client", text)
    wait_chat(ctx, "client", draft=text)
    ctx.tap_key("client", ESCAPE_KEY)
    closed = wait_chat(ctx, "client", open=False)
    check(ctx, "guest abandoned the draft", closed["lines"], lambda lines: interface.abandoned(lines, text))
    check(ctx, "Escape in chat left guest input available", input_state(ctx, "client"), dialogue.input_problems)


def _exchange(ctx, sender, name, text, abandoned):
    def lines():
        shown = ctx.chat(game)["lines"]
        if shown is not None and (problems := interface.abandoned(shown, abandoned)):
            sample(ctx, f"[{game or 'host'}] no abandoned line", shown, problems)
            raise ctx.failure(f"[{game or 'host'}] " + " | ".join(problems))
        return shown

    ctx.say(sender, text)
    for game in ("", "client"):
        until(ctx, f"[{game or 'host'}] shows {name}'s line", lines,
              lambda rows: interface.delivery(rows, name, text), 5)


def scenario_map_marker_reaches_everyone(ctx):
    """Each player places a pin from a clear map. The guest then removes the host's pin."""
    try:
        ctx.map_trip(OUTDOOR_CELL)
        for leader, other in (("client", ""), ("", "client")):
            for game in ("", "client"):
                _clear_marker(ctx, game)
            placed = ctx.place_map_marker(leader)
            wait_pin(ctx, other, True, placed)
        ctx.remove_map_marker("client")
        wait_pin(ctx, "", False)
    finally:
        for game in ("", "client"):
            with cleanup(ctx):
                _clear_marker(ctx, game)
        with cleanup(ctx):
            ctx.map_trip(HOME_CELL)


def _clear_marker(ctx, game):
    if "MessageBoxMenu" in ctx.menus(game):
        ctx.answer_marker_box(game, LEAVE_IT_BUTTON)
    ctx.player_command(game, {"cmd": "clear_map_marker"})
    wait_pin(ctx, game, False, setup=True)
