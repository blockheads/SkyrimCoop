"""A guest turns, leaves, returns with its hunger timer and takes Falion's cure."""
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


def run(ctx):
    """Exercise the native disease and quest on two fresh inns over ENet."""
    solo = fresh_mortals(ctx)
    host = ctx.start_session("", _game=ctx.host)
    joined, seat = join(ctx, host, f"join {host['port']}")
    copy_race(ctx, seat, solo["guest"])
    ctx.console_on("guest", f"player.addspell {SANGUINARE_VAMPIRIS:X}")
    until(ctx, "the guest contracts the disease",
          lambda: ctx.player_command("guest", {"cmd": "death_status"}).get("active"),
          lambda spells: present(spells, SANGUINARE_VAMPIRIS, "active spells"), 10)
    turned = advance(ctx, "the guest becomes a vampire", 1)
    check(ctx, "the vampire changed race", turned,
          lambda row: expected(row["race"] == solo["guest"], False, "still mortal"))
    copy_race(ctx, seat, turned["race"])
    identity = saved_stage(ctx, 1)
    check(ctx, "the disease leaves the host mortal", character(ctx, "host"),
          lambda row: story.vampire(row, 0, ABILITIES, solo["host"]))

    leave(ctx, joined, solo["guest"])
    _, seat = join(ctx, host, f"join {host['port']} pick host {identity}")
    returned = until(ctx, "the same vampire returns", lambda: character(ctx, "guest"),
                     lambda row: story.vampire(row, 1, ABILITIES), 20)
    check(ctx, "guest kept the vampire race on rejoin", returned,
          lambda row: expected(row["race"], turned["race"], "race"))
    copy_race(ctx, seat, turned["race"])
    hungry = advance(ctx, "the restored timer fires and advances hunger", 2)
    check(ctx, "hunger waited at least one day", hungry, story.hunger)
    log(f"guest {identity} race {turned['race']:X}, hunger stage 2 at {hungry['days_since_feed']} days")
    saved_stage(ctx, 2, identity)
    ctx.console_on("host", "setstage VC01 200")
    until(ctx, "Falion cures the guest", lambda: character(ctx, "guest"),
          lambda row: story.vampire(row, 0, ABILITIES, solo["guest"]), 35)
    saved_stage(ctx, 0, identity)
    copy_race(ctx, seat, solo["guest"])
    check(ctx, "Falion's cure leaves the host mortal", character(ctx, "host"),
          lambda row: story.vampire(row, 0, ABILITIES, solo["host"]))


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
        visit_exit.profiles(ctx, who)
        visit_exit.solo_records(ctx, who)
        row = until(ctx, f"[{who}] DLC startup", lambda: character(ctx, who), visits.grants, 30, setup=True)
        check(ctx, f"[{who}] fresh mortal", row, lambda row: story.vampire(row, 0, ABILITIES), setup=True)
        races[who] = row["race"]
    return races


def join(ctx, host, command):
    admission = ctx.start_session(command, _game=ctx.guest)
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
