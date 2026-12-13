"""Finish a fresh local visit with one player's Journal > Quit > Desktop."""
import time
from contextlib import ExitStack

from . import native_save, population, quit, visit_exit
from .inventory import lines_since
from ..common import CREATED_ID, ESCAPE_KEY, WINDOWS
from ..utilities import log


def current_visit(ctx, previous=None):
    """Check both live admissions again at the confirmation, before sending the final click."""
    pair = {who: ctx.player_command(who, {"cmd": "status"}) for who in native_save.PLAYERS}
    if not native_save.shared_world(pair) or pair["host"]["session"]["port"] != pair["guest"]["session"]["port"]:
        raise ctx.failure("Quit requires both players in the same local visit")
    for who, status in pair.items():
        guest = who == "guest"
        admission = (previous or pair)[who]["session"]
        others = status["game"]["players"]
        if (not admission["request"] or status["session"]["active"] is not True
                or not visit_exit.playing(status, admission, guest=guest)
                or len(others) != 1 or others[0]["host"] is not guest
                or status["game"]["join"]["state"] != ("joined" if guest else "hosting")):
            raise ctx.failure(f"[{who}] no longer playing in the same local visit: {status['session']}")
    return pair


def exit_game(ctx, who, pid, pair):
    with ExitStack() as cleanup:
        if WINDOWS:
            import _winapi
            # Pin this process before the click. Its PID alone cannot recover the exit code afterwards.
            query_limited_information = 0x1000
            handle = _winapi.OpenProcess(query_limited_information | _winapi.SYNCHRONIZE, False, pid)
            cleanup.callback(_winapi.CloseHandle, handle)

        def exited():
            if WINDOWS:
                return _winapi.WaitForSingleObject(handle, 0) == _winapi.WAIT_OBJECT_0
            return ctx.game_exited(who, pid)

        reply = quit.quit_to_desktop(ctx, who, main_menu=False, before_confirm=lambda: current_visit(ctx, pair))
        confirmed = time.monotonic()
        use = (reply or {}).get("harness", {})
        if not reply or reply.get("ok") is not True or use.get("route") != "input" or use.get("staging") is not False:
            raise ctx.failure(f"[{who}] Quit confirmation lacked an input acknowledgement: {reply}")
        ctx.wait_for(f"[{who}] Skyrim exits after confirming Desktop", exited, 30)
        if WINDOWS:
            code = _winapi.GetExitCodeProcess(handle)
            if code:
                raise ctx.failure(f"[{who}] Skyrim PID {pid} exited with 0x{code:08X}")
        log(f"[{who}] confirmed Desktop, PID {pid} exited after {time.monotonic() - confirmed:.2f}s"
            + (" with code 0" if WINDOWS else " (no Proton exit code)"))
        return confirmed


def host_continues(ctx, before, chat):
    message = before["game"]["players"][0]["name"] + " left the party."

    def alone(status):
        return (visit_exit.playing(status, before["session"], guest=False) and status["session"]["active"] is True
                and status["game"]["join"]["state"] == "hosting" and status["game"]["players"] == []
                and status["line"]["connections"] == [])

    visit_exit.wait_status(ctx, "host", "still hosting without the guest", alone, 60)
    ctx.wait_for(f"[host] chat shows {message!r}", lambda: message in lines_since(chat, ctx.system_chat("host")), 5)


def guest_returns(ctx, before, original):
    def solo(status):
        return (visit_exit.departed(status, before["session"], menu=False) and status["session"]["active"] is False
                and status["line"]["connections"] == [] and status["game"]["players"] == [])

    status = visit_exit.wait_status(ctx, "guest", "back in solo play after losing the host", solo, 195)
    panel = status["game"]["join"]
    message = "Lost connection to the host."
    if (panel["state"] != "ended" or panel["reason"] != "lost_connection"
            or panel["message"] != message or panel["visible"] is not True):
        raise ctx.failure(f"[guest] expected a lost host notice, got {panel}")

    def shown():
        text = ctx.ui_element("guest", "join-message")
        return (text.get("shown") and text.get("text") == message and ctx.ui_element("guest", "back").get("shown"))

    ctx.wait_for(f"[guest] sees {message!r} and Back", shown, 10)
    mark = ctx.log_mark("guest")
    ctx.tap_key("guest", ESCAPE_KEY)
    visit_exit.wait_status(ctx, "guest", "dismissed the notice and finished leaving",
                           lambda s: solo(s) and s["game"]["join"]["visible"] is False, 15, closed_since=mark)
    visit_exit.same_character(ctx, "guest", original, installed=False)
    visit_exit.solo_records(ctx, "guest")


def run(ctx, who, entered):
    survivor = "host" if who == "guest" else "guest"
    pid, other = ctx.game_process(who), ctx.game_process(survivor)
    if pid == other:
        raise ctx.failure("Quit requires two separate Skyrim processes")
    pair = current_visit(ctx)
    actors = ctx.player_command(survivor, {"cmd": "population"})["actors"]
    copy = population.one(actors, "subject", (1 << 32) | pair[who]["player_id"])
    if not copy or copy["mode"] != "copy" or not copy["ready"] or copy["form"] < CREATED_ID or not copy["handle"]:
        raise ctx.failure(f"[{survivor}] missing {who} copy before Quit")
    chat = ctx.system_chat("host") if who == "guest" else None
    before = set().union(*(quit.crash_files(ctx, game) for game in ctx.games))
    confirmed = exit_game(ctx, who, pid, pair)
    if who == "guest":
        host_continues(ctx, pair["host"], chat)
    else:
        guest_returns(ctx, pair["guest"], entered["guest"])
    population.verify_retirement(ctx, {survivor: {copy["form"]: copy["handle"]}})
    ctx.wait_for(f"[{survivor}] takes input again", lambda: ctx.takes_input(survivor), 10)
    log(f"[{survivor}] departure, copy retirement and input verified {time.monotonic() - confirmed:.2f}s after Quit")
    if ctx.game_process(survivor) != other:
        raise ctx.failure(f"[{survivor}] original Skyrim process did not survive")
    for game in ctx.games:
        if crashes := quit.crash_files(ctx, game) - before:
            raise ctx.failure(f"Quit crashed: {sorted(crashes)[-1]}")
