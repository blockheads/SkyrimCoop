"""Shared steps around a visit: a solo game from the main menu, chat pages, kept characters and the arrival cell."""
import time
from contextlib import contextmanager

from ..checks import Missing, session, visits
from ..checks.inventory import lines_since
from ..checks.session import differences, field
from ..common import CREATED_ID, ENTER_KEY, ESCAPE_KEY, OUTDOOR_CELL
from ..comparisons import world_differences
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..game import between_visits, main_menu_ready, player_loaded


def solo_from_menu(ctx, instance, command):
    game = ctx.game(instance)
    if not main_menu_ready(game.read_status(live=True) or {}):
        ctx.quit_to_main_menu(instance)
    until(ctx, "the main menu is ready", lambda: visits.status_view(game.read_status(live=True)),
          lambda status: [] if main_menu_ready(status) else ["waiting for the main menu"], 60, setup=True)
    ctx.console_on(instance, command)

    def solo():
        status = visits.status_view(game.read_status(live=True))
        if status:
            return dict(status=status, input=ctx.takes_input(instance))

    until(ctx, f"solo game ready after {command}", solo,
          lambda r: differences(r, {"input": True}) + ([] if between_visits(r["status"])
          and player_loaded(r["status"]) else ["not back in loaded solo play"]), 120, setup=True)


def guest_chat(ctx, step, before=None, refusal=None, *, expected=1):
    """Compare open pages. Closed chat can expire during door loads."""
    until(ctx, "[guest] ready to read chat", lambda: ctx.takes_input("client"),
          lambda ready: [] if ready else ["cannot open chat"], 10, setup=True)
    check(ctx, f"[guest] chat closed after {step}", ctx.session_ui("client"),
          lambda r: differences(r, {"open": False}))

    def history():
        view = ctx.session_ui("client")
        lines = field(view, "system", list)
        row = dict(open=view.get("open"), system=lines,
                   added=lines_since(before, lines) if before is not None else [])
        if before is not None and row["open"] and (row["added"].count(refusal) > expected
                or expected == 0 and len(row["added"]) == len(lines)):
            check(ctx, f"[guest] {step}", row, problems)
        return row

    def problems(row):
        if before is None:
            return differences(row, {"open": True})
        return session.chat_problems(row, refusal, expected)

    ctx.tap_key("client", ENTER_KEY)
    try:
        return until(ctx, f"[guest] chat for {step}", history, problems, 10)["system"]
    finally:
        with cleanup(ctx):
            if ctx.session_ui("client")["open"]:
                ctx.tap_key("client", ESCAPE_KEY)
                until(ctx, "[guest] chat closes", lambda: ctx.session_ui("client"),
                      lambda view: differences(view, {"open": False}), 5)


def kept_character(ctx, key):
    """The host's own record of a guest's character."""
    records = ctx.kept_records("")
    return dict(key=key, keys=sorted(records), record=records.get(key))


def save_name(number, character, modded):
    stamp = time.strftime("%Y%m%d%H%M%S")
    return f"Save{number}_{character}_{int(modded)}_507269736F6E6572_QASmoke_000001_{stamp}_1_1"


def poses_end_as_hosts(ctx):
    """Compare the last animations of the loaded cell's animated objects."""
    def read():
        host, guest = ctx.world_state(""), ctx.world_state("client")
        if not host or not guest or not any(i < CREATED_ID and i in guest for i in host):
            raise Missing("no common placed reference in the loaded cells")
        return {form: fields["pose"] for form, fields in world_differences(host, guest).items() if "pose" in fields}

    until(ctx, "[guest] the loaded cell's animated objects end as the host's", read,
          lambda poses: [f"{form} {diff}" for form, diff in poses.items()], 10)


@contextmanager
def guest_elsewhere(ctx):
    """The guest plays alone, a cell away from the host. It is back beside the host at the end."""
    ctx.disconnect_client()
    before = ctx.player_cell("client")
    if before is None:
        raise Inconclusive("missing cell before travel to Riverwood")
    try:
        ctx.console_on("client", f"coc {OUTDOOR_CELL}")
        until(ctx, f"[guest] in {OUTDOOR_CELL}, out of the session",
              lambda: dict(cell=ctx.player_cell("client"), input=ctx.takes_input("client")),
              lambda r: differences(r, {"input": True})
              + (["cell unchanged"] if field(r, "cell", int) == before else []),
              60, setup=True)
        yield AwayGuest(ctx)
    finally:
        with cleanup(ctx):
            if ctx.game_state("client").get("online") is False:
                ctx.rejoin_client()
            ctx.players_together("the guest is back with the host")


class AwayGuest:
    def __init__(self, ctx):
        self.ctx = ctx

    def rejoins(self):
        self.ctx.rejoin_client()

    def expect_brought_to_host(self):
        self.ctx.players_together("the guest joined from another cell")

    def expect_games_agree(self):
        until(self.ctx, "the games agree on every actor", self.ctx.check_desync, list, 5)
