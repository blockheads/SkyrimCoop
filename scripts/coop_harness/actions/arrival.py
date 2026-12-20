"""Carry the guest's active character through an actual host save and Skyrim load."""
from . import population
from ..checks import Missing, visits
from ..checks.session import field
from ..errors import Inconclusive
from ..evidence import check, until
from ..game import player_loaded
from ..utilities import log


def initialized(record):
    try:
        return not visits.grants(record)
    except Missing:
        return False


def same_player(before, after):
    try:
        return not visits.character_problems(before, after)
    except Missing:
        return False


def run(ctx):
    for who in ("host", "guest"):
        status = ctx.player_command(who, {"cmd": "status"})
        if not player_loaded(status) or status["player_id"] != 0 or status["session"].get("state") != "idle":
            raise Inconclusive(f"[{who}] start two fresh games with duo --load-only --keep-running")

    original = until(ctx, "DLC1Init grants the starting perk and ability in both games",
                     lambda: characters(ctx), visits.starting_grants, 20, setup=True)
    selected = prepare_guest(ctx, original["host"], original["guest"])
    before = dict(host=original["host"], guest=selected)
    log(f"Before transfer: {before}")
    host = ctx.start_session("", _game=ctx.host)
    joined = ctx.start_session(f"join {host['port']}", _game=ctx.guest)
    check(ctx, "guest loaded the host's world", joined, lambda row: visits.joined_world(row, host))

    results = characters(ctx)
    check(ctx, "both characters after transfer", dict(before=before, after=results), visits.arrival_problems)
    log(f"After transfer: {results}")
    healthy(ctx)
    return results


def characters(ctx):
    return {who: ctx.player_command(who, {"cmd": "character"}) for who in ("host", "guest")}


def prepare_guest(ctx, host, guest):
    level = 9 if host["level"] != 9 else 10
    count = 37 if guest["gold"] + 37 != host["gold"] else 38
    for line in ("player.setrace BretonRace", "player.addperk BABE4", "player.addspell 12FD0",
                 "player.advskill alchemy 10", f"player.setlevel {level}", f"player.additem f {count}"):
        ctx.console_on("guest", line)
    return until(ctx, "the guest changes appearance, talents, level and gold",
                 lambda: ctx.player_command("guest", {"cmd": "character"}),
                 lambda row: visits.changed_character(row, host, level, guest["gold"] + count), 8, setup=True)


def healthy(ctx, seat=None, *, no_chicken=False):
    """`seat` is the guest's player id; by default its status says (a rejoin takes a new one)."""
    def guest_seat():
        number = field(ctx.game("guest").rpc({"cmd": "status"}) or {}, "player_id", int)
        if number < 2:
            raise Missing(f"guest player id {number}, not a guest's")
        return number

    def read():
        pair = {}
        for who, other in (("host", seat or guest_seat()), ("guest", 1)):
            actors = field(ctx.player_command(who, {"cmd": "population"}), "actors", list)
            copies = [a for a in actors if field(a, "subject", int) == (1 << 32) | other]
            pair[who] = dict(seat=other, copies=copies)
            if no_chicken:
                pair[who]["chickens"] = [field(a, "form", int) for a in actors
                                         if field(a, "base", int) == population.CHICKEN and field(a, "model", bool)]
        return pair

    label = "both player models appear and start animating"
    if no_chicken:
        label += " without the guest's chicken"
    until(ctx, label, read, visits.player_problems, 15)
