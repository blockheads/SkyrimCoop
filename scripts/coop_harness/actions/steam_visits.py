"""Two Steam accounts: one player invites the other from an ordinary game, with no session between them."""
from contextlib import ExitStack, contextmanager

from . import solo_save
from .create_guest import CreatedCharacter
from .visits import save_name, solo_from_menu
from ..checks import join, visits
from ..checks.inventory import lines_since
from ..checks.session import differences, field
from ..common import HOME_CELL
from ..errors import cleanup
from ..evidence import check, until
from ..game import between_visits, player_loaded


@contextmanager
def steam_friends(ctx, *, guest_at_main_menu=False):
    """Local admission owns different accounts. Save that party, hand both games to Steam and restore it at the end."""
    guest_user = ctx.instance_user(_game=ctx.guest)
    if not guest_user or guest_user == ctx.instance_user(_game=ctx.host):
        raise ctx.failure("Steam scenarios require two signed-in accounts (COOP_CLIENT_USER)")
    original = ctx.player_record("client")["key"]
    host = ctx.player_record("")["key"]
    own = ctx.current_character("")
    with ExitStack() as files:
        saved = solo_save.console_save(ctx, files, "", save_name(903, own["character"], own["modded"]))
        end_local_visit(ctx, restart_guest=guest_at_main_menu)
        try:
            solo_from_menu(ctx, "", f"coc {HOME_CELL}")
            if not guest_at_main_menu:
                solo_from_menu(ctx, "client", f"coc {HOME_CELL}")
            ctx.steam_accounts()
            yield SteamFriends(ctx, files)
        finally:
            with cleanup(ctx):
                ctx.leave_steam("client")
            with cleanup(ctx):
                ctx.leave_steam("")
                solo_from_menu(ctx, "", f"load {saved}")
                party = dict(host=ctx.player_record("").get("key"), kept=sorted(ctx.kept_records("")))
                check(ctx, "original party returned with the host checkpoint", party,
                      lambda r: differences(r, {"host": host})
                      + ([] if original in r["kept"] else [f"missing {original}"]))
                ctx.start_session("", _game=ctx.host)
                ctx.joins_picking("returns to the local party", "kept", key=original)


def end_local_visit(ctx, *, restart_guest):
    if restart_guest:
        ctx.restart_client_at_main_menu()
    else:
        ctx.guest_leaves_to_main_menu()
    ctx.wait_on("", "the local guest's copy leaves", lambda actors: ctx.other_player(actors) is None)
    ctx.player_command("", {"cmd": "leave_session"})
    until(ctx, "the host ends local admission", lambda: visits.status_view(ctx.host.read_status(live=True)),
          lambda status: [] if between_visits(status) else ["local visit still active"], 120, setup=True)


class SteamFriends:
    def __init__(self, ctx, files):
        self.ctx, self.files = ctx, files

    def host_saves(self):
        solo_save.console_save(self.ctx, self.files, "")

    def guest_loads_own_save(self):
        saved = solo_save.console_save(self.ctx, self.files, "client")
        solo_from_menu(self.ctx, "client", f"load {saved}")

    def guest_restarts_at_main_menu(self):
        self.ctx.restart_client_at_main_menu(steam=True)

    def guest_hosts_alone(self):
        """Inviting a friend starts hosting. Returns the guest's own lobby."""
        solo = self.ctx.invite_steam_friend("client", "")
        check(self.ctx, "the loaded game hosts alone", solo, lambda r: differences(r, dict(players=[], player_id=1)))
        return solo["session"]["lobby"]

    def guest_accepts_invite(self, *, new_character=False, returning=None):
        """The host invites and the guest picks the character it is playing, a new one or the returning one."""
        chat = self.ctx.session_ui("")["system"]
        if returning:
            arrived = self.ctx.client_accepts_steam_invite("kept", key=returning.key)
        else:
            arrived = self.ctx.client_accepts_steam_invite("new" if new_character else "bring")
        return SteamVisit(self.ctx, arrived, chat)


class SteamVisit:
    def __init__(self, ctx, arrived, chat):
        self.ctx, self.arrived, self.chat = ctx, arrived, chat

    def new_character(self):
        return CreatedCharacter(self.ctx, self.arrived["key"], self.arrived["copy"], self.arrived["appearance"])

    def expect_panels_show_each_other(self):
        for instance, name in (("", self.arrived["guest_name"]), ("client", self.arrived["host_name"])):
            until(self.ctx, f"[{instance or 'host'}] party panel lists {name}",
                  lambda: self.ctx.session_ui(instance).get("party"),
                  lambda party: [] if party == [name] else [f"shown {party!r}, expected {[name]}"], 10)

    def expect_left_lobby(self, own):
        check(self.ctx, "the guest switched Steam lobbies", dict(old=own, new=self.arrived["lobby"]),
              lambda row: ["the joining game stayed in its own lobby"] if row["old"] == row["new"] else [])

    def expect_host_told(self):
        joined = f"{self.ctx.player_record('client')['name']} joined the party."
        until(self.ctx, f"[host] chat says {joined!r}",
              lambda: lines_since(self.chat, self.ctx.session_ui("")["system"]),
              lambda lines: [] if joined in lines else [f"new chat lines {lines}"], 10)

    def guest_leaves(self):
        self.ctx.leave_steam("client")

    def expect_host_plays_on(self):
        """The host keeps the same lobby with the guest's seat and copy gone."""
        def read():
            steam = self.ctx.steam_status("")
            status = self.ctx.host.read_status(live=True)
            if not status:
                return None
            actors = field(status, "world", dict)
            return dict(status=steam, loaded=player_loaded(status), player="20" in actors,
                        copy=str(self.arrived["copy"]) in actors)

        until(self.ctx, "the same Steam host releases the guest seat and native copy", read,
              lambda row: join.steam_departure(row, self.arrived), 45)
