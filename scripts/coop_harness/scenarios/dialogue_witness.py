"""The guest talks while the host turns away by mouse and walks off. Fresh Riverwood games."""
import math

from . import native_followers, pickup, population
from ..actions.dialogue import guest_answer, pair
from ..checks import Missing, dialogue as rules
from ..checks.dialogue import bearing, gap
from ..common import CREATED_ID, LYDIA, TAB_KEY
from ..errors import Inconclusive
from ..evidence import check, sample, until
from ..utilities import log


def run(ctx):
    """The host can move freely, join and leave without advancing the guest's turn."""
    population.fresh(ctx, "Riverwood")
    pickup.connect(ctx)
    visitor = guest_id(ctx)
    npc, copy = place_lydia(ctx)
    before = face_lydia(ctx, npc)

    def agree(joined, previous=None):
        label = "the host joins" if joined else "only the guest is in dialogue"
        rows = until(ctx, label, lambda: pair(ctx),
                     lambda r: rules.together(r, npc["form"], copy, npc["subject"], visitor, joined), 15)
        if previous is not None:
            check(ctx, "same dialogue step", rows["host"]["shared"], lambda t: rules.same_step(t, previous))
        return rows["host"]

    ctx.activate_on("guest", copy)
    host = agree(False)
    turn, start = host["shared"], host["viewer"]
    check(ctx, "starting dialogue leaves the host in place", start, lambda view: rules.stationary(before, view))

    away = turn_away(ctx, turn, start)
    ctx.hold_key("host", "w", 1.5)
    host = agree(False, turn)
    end = check(ctx, "host walks clear of Lydia", host["viewer"], lambda view: rules.walked_clear(view, start))
    log(f"Host yaw {start['yaw']:.2f} -> {away['yaw']:.2f}, distance {gap(start):.0f} -> {gap(end):.0f}")
    wait_out_of_range(ctx, turn, host.get("frame"))
    agree(False, turn)

    # Direct activation tests joining the same step even when out of crosshair reach.
    ctx.activate_on("host", npc["form"])
    agree(True, turn)
    ctx.tap_key("host", TAB_KEY)
    agree(False, turn)
    ctx.tap_key("guest", TAB_KEY)
    until(ctx, "the last participant releases both games", lambda: pair(ctx),
          lambda rows: rules.ended(rows, released=True), 12)
    ctx.activate_on("guest", copy)
    guest_recruits(ctx, npc["form"], copy)


def guest_id(ctx):
    visitor = ctx.player_command("guest", {"cmd": "status"}).get("player_id")
    return check(ctx, "identify the guest", visitor,
                 lambda v: [] if type(v) is int and v > 1 else [f"guest player id {v}"], setup=True)


def place_lydia(ctx):
    base = int(LYDIA, 16)
    ctx.console_on("host", f"player.placeatme {base:X} 1")

    def speaker(actors):
        return population.one([a for a in actors if a["form"] >= CREATED_ID], "base", base)

    def ready(host, guest):
        npc = speaker(host)
        copy = population.representative(host, guest, npc)
        return population.follows(npc, copy) and copy["graph_tick"] > 0

    actors = population.observe(ctx, "Lydia has a live copy", ready, timeout=20)
    npc = speaker(actors["host"]["actors"])
    copy = population.one(actors["guest"]["actors"], "subject", npc["subject"])
    ctx.console_on("host", f"{npc['form']:08X}.setrestrained 1")
    return npc, copy["form"]


def face_lydia(ctx, npc):
    def view():
        return ctx.dialogue("host").get("viewer")

    first = view()
    if not first or type(first.get("first_person")) is not bool:
        raise Inconclusive("missing host camera before dialogue")
    if not first["first_person"]:
        ctx.key_on("host", "f")
        first = until(ctx, "the host is in first person", view,
                      lambda r: rules.expect("first person", r.get("first_person"), True), 5, setup=True)
    try:
        heading = bearing(rules.position(first.get("position")), rules.position(npc.get("position")))
    except Missing as error:
        raise Inconclusive(f"facing Lydia: {error}") from error
    ctx.console_on("host", f"player.setangle z {math.degrees(heading) % 360:.2f}")
    return until(ctx, "the host faces Lydia before the guest talks", view,
                 lambda r: rules.faced(r, heading), 5, setup=True)


def turn_away(ctx, turn, start):
    """Drive a continuous turn in 90-unit mouse increments. Never move through a blind reading."""
    label = "the mouse turns the host over 150 degrees away from Lydia"

    def move():
        state = ctx.dialogue("host")
        host = {key: state.get(key) for key in ("menu", "frame", "shared", "viewer")}
        check(ctx, "host keeps free look while turning", host, lambda row: rules.free_look(row, turn))
        try:
            differences = rules.turned(host["viewer"], start)
        except Missing as error:
            raise Inconclusive(f"{label}: {error}") from error
        sample(ctx, label, host["viewer"], differences)
        if not differences:
            return host["viewer"]
        ctx.player_command("host", {"cmd": "mouse", "dx": 90, "dy": 0})

    return ctx.wait_for(label, move, 12)


def wait_out_of_range(ctx, turn, frame):
    if type(frame) is not int:
        raise Inconclusive("missing host frame after walking away")

    def read():
        host = ctx.dialogue("host")
        problems = rules.free_look(host, turn) or rules.same_step(host["shared"], turn)
        if problems:
            sample(ctx, "host lost free look or the original turn", host, problems)
            raise ctx.failure(" | ".join(problems))
        return host

    until(ctx, "600 host frames beyond talk range", read, lambda row: rules.elapsed_frames(
        row.get("frame"), frame, 600), 30)


def recruit_choice(host, guest, npc, copy, visitor):
    problems, choices = rules.recruitment(dict(host=host, guest=guest), npc, copy, visitor, native_followers.RECRUIT)
    return None if problems else choices[0]


def says_guest_line(host, turn, npc, visitor, info):
    return not rules.guest_line(host, turn, npc, visitor, info)


def guest_recruits(ctx, npc, copy):
    visitor = guest_id(ctx)
    rows = until(ctx, "only the guest can pick Lydia's recruitment line", lambda: pair(ctx),
                 lambda r: rules.recruitment(r, npc, copy, visitor, native_followers.RECRUIT)[0], 20)
    index, info = recruit_choice(rows["host"], rows["guest"], npc, copy, visitor)
    turn = rows["host"]["shared"]
    reply = ctx.player_command("guest", {"cmd": "dialogue_pick", "index": index})
    check(ctx, "the guest requests the recruitment line", reply,
          lambda r: rules.expect("requested", r.get("requested"), True))
    guest_answer(ctx, turn, npc, visitor, info)
    ctx.expect_conversation_over(20)
    forms = {"host": npc, "guest": copy}
    until(ctx, "Lydia fills the host's follower slot and follows the guest on both games",
          lambda: native_followers.read(ctx, forms), lambda r: rules.recruited(r, npc), 10)
