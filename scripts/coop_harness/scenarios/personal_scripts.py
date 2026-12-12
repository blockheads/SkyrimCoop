"""A guest turns, leaves, returns with its hunger timer and takes Falion's cure."""
from time import monotonic

from . import arrival, native_save, population, visit_exit
from ..common import AB_VAMPIRE_01, INN, SANGUINARE_VAMPIRIS, SKYRIM_VERSION
from ..utilities import log

AB_VAMPIRE_02 = 0xED099


def run(ctx):
    """Exercise the native disease and quest on two fresh inns over ENet."""
    if SKYRIM_VERSION != "1.7.104.0":
        raise ctx.failure("personal-scripts requires Steam 1.7.104")
    population.fresh(ctx, INN)

    def character(who):
        return ctx.player_command(who, {"cmd": "character"})

    def check_stage(who, stage):
        # The race swap can temporarily make the character unavailable for capture.
        row = ctx.game(who).rpc({"cmd": "character"}) or {}
        return (row.get("ok") and row["vampire_stage"] == stage and row["player_is_vampire"] == int(stage != 0)
                and (AB_VAMPIRE_01 in row["spells"]) == (stage == 1)
                and (AB_VAMPIRE_02 in row["spells"]) == (stage == 2) and row)

    def join(command):
        admission = ctx.start_session(command, _game=ctx.guest)
        if admission["world"] != host["world"] or admission["port"] != host["port"]:
            raise ctx.failure(f"unexpected admission {admission} for {host}")
        visit_exit.wait_status(ctx, "host", "hosting", lambda s: visit_exit.playing(s, host, guest=False))
        status = visit_exit.wait_status(ctx, "guest", "visiting",
                                        lambda s: visit_exit.playing(s, admission, guest=True))
        return admission, status["player_id"]

    def copy_has_race(seat, race):
        actors = ctx.player_command("host", {"cmd": "population"})["actors"]
        copy = population.one(actors, "subject", (1 << 32) | seat)
        return population.player_ready(actors, seat) and copy.get("race") == race

    def recorded(stage):
        rows = native_save.party(ctx.player_command("host", {"cmd": "save_records"}))
        if rows and rows["host"]["vampire_stage"] == 0 and rows["guest"]["vampire_stage"] == stage:
            return rows["guest"]["id"]

    def advance(label, stage):
        next_read = 0

        def reached():
            nonlocal next_read
            if monotonic() >= next_read:
                next_read = monotonic() + 0.5
                return check_stage("guest", stage)

        previous = ctx.player_command("host", {"cmd": "status"})["game"]["time"]["scale"]
        try:
            ctx.console_on("host", "set timescale to 10000")
            return ctx.wait_for(label, reached, 90)
        finally:
            ctx.console_on("host", f"set timescale to {previous:g}")

    if ctx.game_process("host") == ctx.game_process("guest"):
        raise ctx.failure("personal-scripts requires two separate test processes")
    solo = {}
    for who in ("host", "guest"):
        visit_exit.profiles(ctx, who)
        visit_exit.solo_records(ctx, who)
        ctx.wait_for(f"[{who}] DLC startup", lambda: arrival.initialized(character(who)), 30)
        solo[who] = check_stage(who, 0)
        if not solo[who]:
            raise ctx.failure(f"[{who}] expected a fresh mortal player")

    host = ctx.start_session("", _game=ctx.host)
    joined, seat = join(f"join {host['port']}")
    ctx.wait_for("host shows the guest's starting race", lambda: copy_has_race(seat, solo["guest"]["race"]), 20)
    ctx.console_on("guest", f"player.addspell {SANGUINARE_VAMPIRIS:X}")
    ctx.wait_for("the guest contracts the disease", lambda: SANGUINARE_VAMPIRIS in
                 ctx.player_command("guest", {"cmd": "death_status"}).get("active", []), 10)
    turned = advance("the guest becomes a vampire", 1)
    if turned["race"] == solo["guest"]["race"]:
        raise ctx.failure(f"the vampire did not change race: {turned}")
    ctx.wait_for("the copy also changes race", lambda: copy_has_race(seat, turned["race"]), 20)
    identity = ctx.wait_for("the host keeps stage one for the guest only", lambda: recorded(1), 30)
    if not check_stage("host", 0) or character("host")["race"] != solo["host"]["race"]:
        raise ctx.failure("the guest's disease changed the host")
    visit_exit.wait_status(ctx, "guest", "ready to leave", lambda s: visit_exit.playing(s, joined, guest=True)
                           and set(s["menus"]) == {"HUD Menu"})
    mark = ctx.log_mark("guest")
    visit_exit.leave(ctx, host_menu=False)
    visit_exit.wait_status(ctx, "guest", "solo again", lambda s: visit_exit.departed(s, joined, menu=False),
                           195, closed_since=mark)
    if not check_stage("guest", 0) or character("guest")["race"] != solo["guest"]["race"]:
        raise ctx.failure("the visit contaminated the preceding solo game")

    _, seat = join(f"join {host['port']} pick host {identity}")
    returned = ctx.wait_for("the same vampire returns", lambda: check_stage("guest", 1), 20)
    if returned["race"] != turned["race"]:
        raise ctx.failure(f"lost the guest's vampire race on rejoin: {returned}")
    ctx.wait_for("the new copy is a vampire", lambda: copy_has_race(seat, turned["race"]), 20)
    hungry = advance("the restored timer fires and advances hunger", 2)
    if hungry["days_since_feed"] < 1:
        raise ctx.failure(f"hunger advanced before one day passed: {hungry}")
    log(f"guest {identity} race {turned['race']:X}, hunger stage 2 at {hungry['days_since_feed']} days")
    ctx.wait_for("the same guest record advances", lambda: recorded(2) == identity, 30)
    ctx.console_on("host", "setstage VC01 200")
    ctx.wait_for("Falion cures the guest", lambda: (row := check_stage("guest", 0))
                 and row["race"] == solo["guest"]["race"], 35)
    ctx.wait_for("the same guest record is cured", lambda: recorded(0) == identity, 30)
    ctx.wait_for("the copy is mortal", lambda: copy_has_race(seat, solo["guest"]["race"]), 20)
    if not check_stage("host", 0) or character("host")["race"] != solo["host"]["race"]:
        raise ctx.failure("Falion's cure changed the mortal host")
