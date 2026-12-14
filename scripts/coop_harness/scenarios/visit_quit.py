"""Finish a fresh local visit with one player's Journal > Quit > Desktop."""
import time
from contextlib import ExitStack

from . import native_save, population, quit, visit_exit
from ..checks.inventory import lines_since
from ..checks import session, visits
from ..checks.session import differences
from ..evidence import check, until
from ..common import CREATED_ID, ESCAPE_KEY, WINDOWS
from ..utilities import log


def current_visit(ctx, previous=None):
    """Check both live admissions again at the confirmation, before sending the final click."""
    pair = {who: ctx.player_command(who, {"cmd": "status"}) for who in native_save.PLAYERS}
    views = {who: visits.status_view(status) for who, status in pair.items()}
    check(ctx, "Quit requires both players in the same local visit", views,
          lambda rows: visits.quit_problems(rows, previous), setup=previous is None)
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
        check(ctx, f"[{who}] Quit confirmation acknowledged as input", reply,
              lambda row: differences(row, {"ok": True})
              + differences(row.get("harness"), dict(route="input", staging=False)))
        until(ctx, f"[{who}] Skyrim exits after confirming Desktop", exited,
              lambda done: [] if done else [f"PID {pid} still running"], 30)
        if WINDOWS:
            code = _winapi.GetExitCodeProcess(handle)
            if code:
                raise ctx.failure(f"[{who}] Skyrim PID {pid} exited with 0x{code:08X}")
        log(f"[{who}] confirmed Desktop, PID {pid} exited after {time.monotonic() - confirmed:.2f}s"
            + (" with code 0" if WINDOWS else " (no Proton exit code)"))
        return confirmed


def host_continues(ctx, before, chat):
    message = before["game"]["players"][0]["name"] + " left the party."

    visit_exit.wait_status(ctx, "host", "still hosting without the guest",
                           lambda status: visits.survivor_problems(status, before["session"], False), 60)
    until(ctx, f"[host] chat shows {message!r}", lambda: lines_since(chat, ctx.system_chat("host")),
          lambda lines: [] if message in lines else [f"missing departure, new lines {lines}"], 5)


def guest_returns(ctx, before, original):
    def solo(status, dismissed=False):
        return visits.survivor_problems(status, before["session"], True, dismissed=dismissed)

    status = visit_exit.wait_status(ctx, "guest", "back in solo play after losing the host", solo, 195)
    message = "Lost connection to the host."
    check(ctx, "[guest] lost host notice", status["game"].get("join"),
          lambda panel: differences(panel, dict(state="ended", reason="lost_connection", message=message, visible=True)))
    until(ctx, f"[guest] sees {message!r} and Back",
          lambda: {key: ctx.ui_element("guest", key) for key in ("join-message", "back")},
          lambda ui: session.notice_problems(ui["join-message"], message)
          + differences(ui["back"], {"shown": True}, "Back "), 10)
    mark = ctx.log_mark("guest")
    ctx.tap_key("guest", ESCAPE_KEY)
    visit_exit.wait_status(ctx, "guest", "dismissed the notice and finished leaving",
                           lambda s: solo(s, dismissed=True), 15, closed_since=mark)
    visit_exit.same_character(ctx, "guest", original, installed=False)
    visit_exit.solo_records(ctx, "guest")


def run(ctx, who, entered):
    survivor = "host" if who == "guest" else "guest"
    pid, other = ctx.game_process(who), ctx.game_process(survivor)
    if pid == other:
        raise ctx.failure("Quit requires two separate Skyrim processes")
    pair = current_visit(ctx)
    subject = (1 << 32) | pair[who]["player_id"]
    population_view = ctx.player_command(survivor, {"cmd": "population"})
    actors = population_view.get("actors")
    copies = None if not isinstance(actors, list) else [a for a in actors if a.get("subject") == subject]
    check(ctx, f"[{survivor}] {who} copy before Quit", dict(copies=copies),
          lambda row: visits.quit_copy(row, CREATED_ID), setup=True)
    copy, = copies
    chat = ctx.system_chat("host") if who == "guest" else None
    before = set().union(*(quit.crash_files(ctx, game) for game in ctx.games))
    confirmed = exit_game(ctx, who, pid, pair)
    if who == "guest":
        host_continues(ctx, pair["host"], chat)
    else:
        guest_returns(ctx, pair["guest"], entered["guest"])
    population.verify_retirement(ctx, {survivor: {copy["form"]: copy["handle"]}})
    until(ctx, f"[{survivor}] takes input again", lambda: ctx.takes_input(survivor),
          lambda ready: [] if ready else ["no player input"], 10)
    log(f"[{survivor}] departure, copy retirement and input verified {time.monotonic() - confirmed:.2f}s after Quit")
    check(ctx, f"[{survivor}] original Skyrim process survived", {"pid": ctx.game_process(survivor)},
          lambda row: differences(row, {"pid": other}))
    for game in ctx.games:
        if crashes := quit.crash_files(ctx, game) - before:
            raise ctx.failure(f"Quit crashed: {sorted(crashes)[-1]}")
