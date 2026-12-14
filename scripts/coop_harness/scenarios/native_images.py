"""A late guest inherits a running effect and a held fade exactly once."""
from . import pickup, population
from ..checks import Missing, images as rules
from ..checks.images import HOLD, SEQUENCE, age as age
from ..checks.session import differences, field
from ..common import FADE_TO_BLACK_IMOD, HOME_CELL
from ..errors import Inconclusive
from ..evidence import check, sample, until
from ..utilities import log

STAGED = {FADE_TO_BLACK_IMOD, SEQUENCE, HOLD}


def run(ctx):
    """Join mid-sequence, replace the held fade during transfer and remove each survivor once."""
    population.fresh(ctx, HOME_CELL)
    session = ctx.start_session("", _game=ctx.host)
    initial = start_effects(ctx)
    before, start = replace_during_transfer(ctx, session["port"])
    enter_party(ctx, before, start)
    watch_clocks(ctx, initial)
    for form in (HOLD, SEQUENCE):
        ctx.script_call("host", "ImageSpaceModifier", "Remove", on=form)
    cleared = until(ctx, "one Remove per form clears both games", lambda: both_screens(ctx), rules.cleared, 5)
    log(f"Images after removal {cleared}")


def staged(screen):
    rows = field(screen, "images", list)
    return [row for row in rows if field(row, "form", int) in STAGED]


def images(ctx, who):
    try:
        return staged(ctx.screen(who))
    except Missing as error:
        raise Inconclusive(f"[{who}] unreadable image effects: {error}") from error


def both_screens(ctx, *, after_entry=False):
    pair = {}
    for who in pickup.PLAYERS:
        try:
            pair[who] = images(ctx, who)
        except Inconclusive as error:
            pair[who] = None
            pair[f"{who}_gap"] = str(error)
        else:
            if after_entry:
                reject_replay(ctx, who, pair[who])
    return pair


def start_effects(ctx):
    check(ctx, "host starts without the staged effects", images(ctx, "host"),
          lambda rows: [f"already active {form:X}" for form in rules.forms(rows)], setup=True)
    for form in (HOLD, SEQUENCE, FADE_TO_BLACK_IMOD):
        ctx.script_call("host", "ImageSpaceModifier", "Apply", [0.1], on=form)
    until(ctx, "three distinct effects before the fade ends", lambda: images(ctx, "host"),
          lambda rows: rules.staged(rows, STAGED), 5, setup=True)
    rows = until(ctx, "short fade ended while the other two stayed active", lambda: images(ctx, "host"),
                 lambda rows: rules.playback(rows, 0.1, minimum=4), 10, setup=True)
    log(f"Images before arrival {rows}")
    return rules.elapsed(rows)


def sent(ctx):
    reply = ctx.player_command("host", {"cmd": "counters", "reset": False})
    try:
        return rules.sent(reply)
    except Missing as error:
        raise Inconclusive(f"host image transfer counters: {error}") from error


def transfer_counts(ctx, start):
    entries, chunks = sent(ctx)
    return dict(entries=entries - start[0], chunks=chunks - start[1])


def transferring(ctx, start):
    row = transfer_counts(ctx, start)
    if row["chunks"] <= 0:
        return False
    check(ctx, "save transfer before guest admission", row, rules.transfer)
    return True


def replace_during_transfer(ctx, port):
    start = sent(ctx)
    try:
        previous = field(field(ctx.screen("guest"), "last_load", dict), "number", int)
    except Missing as error:
        raise Inconclusive(f"guest load number before transfer: {error}") from error
    ctx.start_session(f"join {port}", _game=ctx.guest, until="joining")

    # The first chunk fixes the save. Never allow Ready to turn this into ordinary live playback.
    def read():
        row = transfer_counts(ctx, start)
        if row["chunks"] > 0 and row["entries"] != 2:
            check(ctx, "save transfer before guest admission", row, rules.transfer)
        return row

    until(ctx, "host sending the save with the original fade", read, rules.transfer, 60)
    ctx.script_call("host", "ImageSpaceModifier", "Remove", on=HOLD)
    ctx.script_call("host", "ImageSpaceModifier", "Apply", [0.25], on=HOLD)
    until(ctx, "host playback at the new strength", lambda: images(ctx, "host"),
          lambda rows: rules.playback(rows, 0.25), 5)
    if not transferring(ctx, start):
        raise Inconclusive("host transfer counters reset before the new fade appeared")
    log("Host replaced the fade after transfer began and before guest admission")
    return previous, start


def reject_replay(ctx, who, rows):
    if FADE_TO_BLACK_IMOD in rules.forms(rows):
        check(ctx, f"[{who}] expired fade stays absent", rows, lambda r: rules.replay(r, FADE_TO_BLACK_IMOD))


def restored(ctx, before):
    screen = ctx.screen("guest")
    try:
        reject_replay(ctx, "guest", staged(screen))
        snapshot = field(screen, "last_load", dict)
        row = dict(before=before, number=snapshot.get("number"), images=staged(snapshot))
    except Missing as error:
        raise Inconclusive(f"guest effects at admission: {error}") from error
    check(ctx, "guest restored both original effects from the save", row, rules.restored)
    return row["images"]


def enter_party(ctx, before, start):
    def admission():
        state = (ctx.guest.read_status(live=True) or {}).get("session") or {}
        if state.get("state") == "failed":
            check(ctx, "Image transfer failed", state, lambda row: differences(row, dict(state="ready")))
        return dict(state=state.get("state"))

    until(ctx, "guest entered the party", admission, lambda row: differences(row, dict(state="ready")), 195)
    log(f"Guest image list on load {restored(ctx, before)}")
    pickup.connect(ctx)
    check(ctx, "one Ready after the replacement fade", transfer_counts(ctx, start),
          lambda row: differences(row, dict(entries=3)))


def watch_clocks(ctx, initial):
    first = None

    def read():
        nonlocal first
        pair = dict(both_screens(ctx, after_entry=True), initial=initial, first=first)
        try:
            problems = rules.alignment(pair)
        except Missing:
            return pair  # Keep this incomplete pair in the deadline evidence.
        if first is None and not problems:
            first = pair["first"] = min(rules.elapsed(pair[who]) for who in pickup.PLAYERS)
            sample(ctx, "first aligned image clocks", pair)
        elif first is not None and problems:
            sample(ctx, "Images fell out of sync after alignment", pair, problems)
            raise ctx.failure("Images fell out of sync after alignment: " + " | ".join(problems))
        return pair

    pair = until(ctx, "the replacement strength and clocks stay aligned for two game seconds",
                 read, rules.progress, 10)
    log(f"Images after arrival {pair}")
