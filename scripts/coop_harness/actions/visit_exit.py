"""Return to a running solo inn after /leave and after the host goes to the main menu."""
from . import arrival, native_save, population
from ..common import CREATED_ID, ENTER_KEY, ESCAPE_KEY, INN
from ..checks import Missing, visits
from ..checks.session import differences, field
from ..errors import Inconclusive
from ..evidence import check, sample, until
from ..utilities import log


def wait_status(ctx, who, label, check, timeout=20, *, closed_since=None):
    """Keep the matching status and closure event together, without falling back to disk."""
    description = f"[{who}] {label}"
    game = ctx.game(who)
    last, problems, gap = None, [], None

    def observed():
        nonlocal last, problems, gap
        status = None
        try:
            status = game.rpc({"cmd": "status"})
            if not isinstance(status, dict) or status.get("ok") is not True:
                raise Missing("no live status")
            result = check(status)
            issues = result if isinstance(result, list) else ([] if result else [label])
            row = dict(status=visits.status_view(status))
            if closed_since is not None and not issues:
                # Offline precedes the private load. LocalPlay closes only once PlaySession is idle.
                trail = game.rpc({"cmd": "log_trail", "since": closed_since})
                lines = field(trail, "lines", list)
                row["closed_since"] = closed_since
                row["closed"] = next((line for line in lines if field(line, "seq", int) >= closed_since
                                      and field(line, "text", str).startswith("Local session closed:")), None)
                if not row["closed"]:
                    issues = [f"no session closure since {closed_since}"]
            last, problems, gap = row, issues, None
            return None if issues else status
        except (Missing, Inconclusive) as error:
            gap = dict(reason=str(error), row=visits.status_view(status))
            return None

    def explain():
        if gap or last is None:
            raise Inconclusive(f"{description}: {gap['reason'] if gap else 'no status'}")
        return " | ".join(problems)

    try:
        result = ctx.wait_for(description, observed, timeout, explain=explain)
    finally:
        sample(ctx, description, last, problems, gap=gap)
    if last.get("closed"):
        log(f"[{who}] {last['closed']['text']}")
    log(f"{description} player_id={result['player_id']} session={result['session']} "
        f"ENet={result['line']} menus={result['menus']}")
    return result


def leave(ctx, *, host_menu):
    if host_menu:
        ctx.player_command("host", {"cmd": "main_menu"})
    else:
        # The guest's return load can start on the same frame as the final Enter.
        ctx.tap_key("guest", ENTER_KEY)
        ctx.type_text("guest", "/leave")
        # The UI consumes key down synchronously. Release it before the return stalls frame polling.
        ctx.key("guest", ENTER_KEY, True)
        ctx.key("guest", ENTER_KEY, False)


def same_character(ctx, who, expected, *, installed):
    actual = ctx.player_command(who, {"cmd": "character"})
    check(ctx, f"[{who}] original character, installed={installed}", dict(before=expected, after=actual),
          lambda row: visits.character_problems(row["before"], row["after"], installed))
    log(f"[{who}] installed={installed} level={actual['level']} gold={actual['gold']} "
        f"race={actual['race']} base={actual['base']} skills={actual['skills']}")


def solo_records(ctx, who):
    records = ctx.player_command(who, {"cmd": "save_records"})
    check(ctx, f"[{who}] solo game without a party", records,
          lambda row: differences(row, dict(player=0, characters=[])))


def finishes_startup(ctx, who):
    until(ctx, f"[{who}] the startup fade and DLC1Init finish",
          lambda: dict(menus=sorted(ctx.menus(who)), input=ctx.takes_input(who),
                       record=ctx.player_command(who, {"cmd": "character"})),
          lambda r: differences(r, {"input": True}) + visits.grants(r["record"])
          + ([] if "HUD Menu" in r["menus"] else ["no HUD"]), 30, setup=True)


def inn_guest(ctx):
    """Two fresh solo games in the inn. The host hosts, and a chicken runs about in the guest's own inn."""
    population.fresh(ctx, INN)
    for who in native_save.PLAYERS:
        solo_records(ctx, who)
        finishes_startup(ctx, who)
    until(ctx, "both inns have Orgnar and no chicken",
          lambda: {who: _inn(ctx, who) for who in native_save.PLAYERS}, visits.inn_problems, 15, setup=True)
    return InnGuest(ctx)


class InnGuest:
    """The guest's own unsaved game, and its visits to the host's inn."""

    def __init__(self, ctx):
        self.ctx = ctx
        self.ended = None  # the host's log when it quit: until then the guest leaves by itself
        ctx.console_on("guest", f"player.placeatme {population.CHICKEN:08X} 1")
        self.chicken = None
        self.chicken = self._local_chicken()
        self.host_character = ctx.player_command("host", {"cmd": "character"})
        self.host = ctx.start_session("", _game=ctx.host)

    def plays_alone(self, *, level, gold):
        """Progress only the running game holds. An earlier backup cannot pass for it."""
        before = self.ctx.player_command("guest", {"cmd": "character"})["gold"]
        self.ctx.console_on("guest", f"player.setlevel {level}")
        self.solo = self._gains(dict(level=level, gold=before + gold), gold)

    def joins_with_solo_character(self):
        self._joins("bring", self.solo, name=self.solo["name"])
        self.identity = self._recorded()

    def joins_as_last_time(self):
        """The character as it was when it last left, not the one it plays alone."""
        self._joins("kept", self.visitor, key=f"{self.identity:016x}")
        self._recorded(self.identity)

    def _joins(self, kind, character, **row):
        ctx = self.ctx
        ctx.joins_picking(f"visits with its {kind} character", kind, **row)
        self.visitor = character
        wait_status(ctx, "host", "hosting", lambda s: visits.playing_problems(s, self.host, guest=False))
        session = ctx.player_command("guest", {"cmd": "status"})["session"]
        check(ctx, "guest entered the host's world", session, lambda row: visits.joined_world(row, self.host))
        status = wait_status(ctx, "guest", "visiting", lambda s: visits.playing_problems(s, session, guest=True))
        self.session, self.seat = session, status["player_id"]

    def expect_visiting_as_picked(self):
        same_character(self.ctx, "guest", self.visitor, installed=True)
        same_character(self.ctx, "host", self.host_character, installed=False)

    def expect_chicken_stayed_home(self):
        arrival.healthy(self.ctx, self.seat, no_chicken=True)

    def earns(self, gold):
        counts = dict(level=self.visitor["level"], gold=self.visitor["gold"] + gold)
        self.visitor = self._gains(counts, gold)
        self._recorded(self.identity)

    def _gains(self, counts, gold):
        self.ctx.console_on("guest", f"player.additem f {gold}")
        return native_save.expect_counts(self.ctx, {"guest": counts})["guest"]

    def _recorded(self, identity=None):
        """The host's record has the visitor's level and gold, under the same id on every visit."""
        counts = {key: self.visitor[key] for key in ("level", "gold")}
        row = until(self.ctx, f"the host records the guest with {counts}",
                    lambda: dict(records=self.ctx.player_command("host", {"cmd": "save_records"}), counts=counts,
                                 identity=identity), visits.record_problems, 15)
        (identity,), _ = visits.guest_matches(row["records"], counts)
        return identity

    def types_leave(self):
        self._ready(hud=True)
        self.left = self.ctx.log_mark("guest")
        leave(self.ctx, host_menu=False)

    def host_quits_to_main_menu(self):
        self._ready(hud=False)
        self.left, self.ended = self.ctx.log_mark("guest"), self.ctx.log_mark("host")
        leave(self.ctx, host_menu=True)

    def _ready(self, *, hud):
        wait_status(self.ctx, "guest", "ready to part",
                    lambda s: visits.playing_problems(s, self.session, guest=True, seat=self.seat, hud=hud))

    def expect_host_plays_on(self):
        ctx = self.ctx
        subject = (1 << 32) | self.seat
        until(ctx, "the departing guest leaves the host's inn",
              lambda: [field(a, "subject", int) for a in _actors(ctx, "host")],
              lambda ids: [f"still shows guest {subject}"] if subject in ids else [], 20)
        wait_status(ctx, "host", "still hosting", lambda s: visits.playing_problems(s, self.host, guest=False))
        same_character(ctx, "host", self.host_character, installed=False)

    def expect_host_at_main_menu(self):
        wait_status(self.ctx, "host", "ended the session at the main menu",
                    lambda s: visits.departed_problems(s, self.host, menu=True), 90, closed_since=self.ended)

    def expect_home_again(self):
        """The same unsaved game: its character, its chicken and no copy of anyone."""
        ctx = self.ctx
        # After the host's quit the notice stays up, and the visit closes once the player has closed it.
        self.home = wait_status(ctx, "guest", "back in solo play", lambda s: visits.departed_problems(s, self.session),
                                195, closed_since=None if self.ended else self.left)
        same_character(ctx, "guest", self.solo, installed=False)
        solo_records(ctx, "guest")
        self._local_chicken()

    def expect_told_host_ended(self):
        ctx = self.ctx
        check(ctx, "[guest] notice after the host quit", self.home["game"].get("join"), visits.ended_notice)
        mark = ctx.log_mark("guest")
        ctx.tap_key("guest", ESCAPE_KEY)
        wait_status(ctx, "guest", "closed the notice and finished leaving",
                    lambda s: visits.survivor_problems(s, self.session, True, dismissed=True), 15, closed_since=mark)

    def _local_chicken(self):
        def read():
            actors = _actors(self.ctx, "guest")
            return dict(birds=[a for a in actors if field(a, "base", int) == population.CHICKEN],
                        others=[field(a, "form", int) for a in actors if field(a, "mode", str) != "local"])

        fresh = self.chicken is None
        label = "the guest has a local chicken" if fresh else f"chicken {self.chicken:08X} returns without copies"
        row = until(self.ctx, label, read, lambda r: visits.bird_problems(r, CREATED_ID, self.chicken), 15, setup=fresh)
        return row["birds"][0]["form"]


def _actors(ctx, who):
    return field(ctx.player_command(who, {"cmd": "population"}), "actors", list)


def _inn(ctx, who):
    actors = _actors(ctx, who)
    return dict(innkeeper=[a for a in actors if field(a, "form", int) == population.ORGNAR],
                birds=[a for a in actors if field(a, "base", int) == population.CHICKEN])
