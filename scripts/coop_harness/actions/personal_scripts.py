"""A guest turns, leaves, returns from a new process with its hunger timer and takes Falion's cure."""
from time import monotonic

from . import native_save, population, visit_exit
from ..checks import story, visits
from ..checks.story import expected, present
from ..common import AB_VAMPIRE_01, INN, SANGUINARE_VAMPIRIS, SKYRIM_VERSION
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..utilities import log

AB_VAMPIRE_02 = 0xED099
ABILITIES = (AB_VAMPIRE_01, AB_VAMPIRE_02)


class VampireGuest:
    """A guest with a vampire's private quest. The host's game keeps its copy and its saved record."""

    def __init__(self, ctx, host, mortal):
        self.ctx, self.host, self.mortal = ctx, host, mortal
        self.race = self.identity = self.joined = self.seat = None

    def first_visit(self):
        admission = self.ctx.start_session(f"join {self.host['port']}", _game=self.ctx.guest)
        self.joined, self.seat = visiting(self.ctx, self.host, admission)

    def catches_disease(self):
        self.ctx.console_on("guest", f"player.addspell {SANGUINARE_VAMPIRIS:X}")
        until(self.ctx, "the guest contracts the disease",
              lambda: self.ctx.player_command("guest", {"cmd": "death_status"}).get("active"),
              lambda spells: present(spells, SANGUINARE_VAMPIRIS, "active spells"), 10)

    def turns_vampire(self):
        turned = advance(self.ctx, "the guest becomes a vampire", 1)
        check(self.ctx, "the vampire changed race", turned,
              lambda row: story.changed(row["race"], self.mortal["guest"]))
        self.race = turned["race"]

    def goes_hungry(self):
        """Only the timer restored with the character can move its quest on."""
        hungry = advance(self.ctx, "the restored timer fires and advances hunger", 2)
        check(self.ctx, "hunger waited at least one day", hungry, story.hunger)
        log(f"guest {self.identity} race {self.race:X}, hunger stage 2 at {hungry['days_since_feed']} days")

    def leaves(self):
        leave(self.ctx, self.joined, self.mortal["guest"])

    def starts_game_again(self):
        """A new process at the main menu. Only the host still has the vampire."""
        self.ctx.restart_client_at_main_menu()

    def returns_as_kept_character(self):
        self.ctx.joins_picking("returns as the character the host kept", "kept", key=f"{self.identity:016x}")
        admission = self.ctx.player_command("guest", {"cmd": "status"})["session"]
        self.joined, self.seat = visiting(self.ctx, self.host, admission)

    def expect_same_vampire(self):
        until(self.ctx, "the same vampire returns", lambda: character(self.ctx, "guest"),
              lambda row: story.vampire(row, 1, ABILITIES, self.race), 20)

    def expect_cured(self):
        until(self.ctx, "Falion cures the guest", lambda: character(self.ctx, "guest"),
              lambda row: story.vampire(row, 0, ABILITIES, self.mortal["guest"]), 35)

    def expect_host_sees_mortal(self):
        copy_race(self.ctx, self.seat, self.mortal["guest"])

    def expect_host_sees_vampire(self):
        copy_race(self.ctx, self.seat, self.race)

    def expect_saved_at_stage(self, stage):
        self.identity = saved_stage(self.ctx, stage, self.identity)

    def expect_host_still_mortal(self):
        check(self.ctx, "the host stays mortal", character(self.ctx, "host"),
              lambda row: story.vampire(row, 0, ABILITIES, self.mortal["host"]))


def mortal_guest(ctx):
    """Two mortals in separate solo games. The host opens its game to the other."""
    mortal = fresh_mortals(ctx)
    return VampireGuest(ctx, ctx.start_session("", _game=ctx.host), mortal)


def falion_cures(ctx):
    """The last stage of Rising at Dawn, as after Falion's ritual."""
    ctx.console_on("host", "setstage VC01 200")


def character(ctx, who):
    # A race swap can briefly prevent the native capture.
    row = ctx.game(who).rpc({"cmd": "character"}) or {}
    if row.get("ok") is not True:
        return None
    return {field: row.get(field) for field in
            ("race", "perks", "spells", "vampire_stage", "player_is_vampire", "days_since_feed")}


def fresh_mortals(ctx):
    if SKYRIM_VERSION != "1.7.104.0":
        raise Inconclusive("personal-scripts requires Steam 1.7.104")
    population.fresh(ctx, INN)
    if ctx.game_process("host") == ctx.game_process("guest"):
        raise Inconclusive("personal-scripts requires two separate test processes")
    races = {}
    for who in ("host", "guest"):
        visit_exit.solo_records(ctx, who)
        row = until(ctx, f"[{who}] DLC startup", lambda: character(ctx, who), visits.grants, 30, setup=True)
        check(ctx, f"[{who}] fresh mortal", row, lambda row: story.vampire(row, 0, ABILITIES), setup=True)
        races[who] = row["race"]
    return races


def visiting(ctx, host, admission):
    check(ctx, "guest admission to the host", admission,
          lambda row: expected(row.get("world"), host["world"], "world")
          + expected(row.get("port"), host["port"], "port"))
    visit_exit.wait_status(ctx, "host", "hosting", lambda s: visits.playing_problems(s, host, guest=False))
    status = visit_exit.wait_status(ctx, "guest", "visiting",
                                    lambda s: visits.playing_problems(s, admission, guest=True))
    return admission, status["player_id"]


def leave(ctx, joined, race):
    visit_exit.wait_status(ctx, "guest", "ready to leave",
                           lambda s: visits.playing_problems(s, joined, guest=True, hud=True))
    mark = ctx.log_mark("guest")
    visit_exit.leave(ctx, host_menu=False)
    visit_exit.wait_status(ctx, "guest", "solo again", lambda s: visits.departed_problems(s, joined, menu=False),
                           195, closed_since=mark)
    check(ctx, "the preceding solo game stays mortal", character(ctx, "guest"),
          lambda row: story.vampire(row, 0, ABILITIES, race))


def copy_race(ctx, seat, race):
    def copies():
        actors = ctx.player_command("host", {"cmd": "population"}).get("actors")
        if not isinstance(actors, list):
            raise Inconclusive("missing host population")
        return [actor for actor in actors if actor["subject"] == (1 << 32) | seat]
    until(ctx, f"host shows guest {seat} with race {race:X}", copies, lambda rows: story.vampire_copy(rows, race), 20)


def saved_stage(ctx, stage, identity=None):
    def records():
        reply = ctx.player_command("host", {"cmd": "save_records"})
        if not isinstance(reply.get("characters"), list) or "player" not in reply:
            raise Inconclusive("missing party save records")
        if any(type(row.get("id")) is not int for row in reply["characters"]):
            raise Inconclusive("missing character id in host save")
        return native_save.party(reply)
    rows = until(ctx, f"host keeps stage {stage} for guest {identity or 'only'}", records,
                 lambda rows: story.vampire_records(rows, stage, identity), 30)
    return rows["guest"]["id"]


def advance(ctx, label, stage):
    next_read, latest = 0, None

    def reached():
        nonlocal next_read, latest
        now = monotonic()
        if now >= next_read:
            next_read = now + 0.5
            latest = character(ctx, "guest")
        return latest

    status = ctx.player_command("host", {"cmd": "status"})
    previous = ((status.get("game") or {}).get("time") or {}).get("scale")
    if type(previous) not in (int, float):
        raise Inconclusive("missing starting timescale")
    try:
        ctx.console_on("host", "set timescale to 10000")
        return until(ctx, label, reached, lambda row: story.vampire(row, stage, ABILITIES), 90)
    finally:
        with cleanup(ctx):
            ctx.console_on("host", f"set timescale to {previous:g}")
