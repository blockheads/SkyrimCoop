"""The guest talks while the host turns away by mouse and walks off. Fresh Riverwood games."""
import math

from . import pickup, population
from ..common import CREATED_ID, LYDIA, TAB_KEY
from ..utilities import log


def bearing(player, speaker):
    return math.atan2(speaker[0] - player[0], speaker[1] - player[1])


def gap(viewer):
    return math.dist(viewer["position"][:2], viewer["speaker"][:2])


def run(ctx):
    """Use the host's manager and the guest's movie as independent evidence of the same live conversation."""
    population.fresh(ctx, "Riverwood")
    pickup.connect(ctx)
    visitor = ctx.player_command("guest", {"cmd": "status"})["player_id"]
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

    def read(who):
        return ctx.player_command(who, {"cmd": "dialogue"})

    if not read("host")["viewer"]["first_person"]:
        ctx.key_on("host", "f")
        ctx.wait_for("the host is in first person", lambda: read("host")["viewer"]["first_person"], 5)
    # Start facing Lydia. Only the mouse turns the host away.
    heading = bearing(read("host")["viewer"]["position"], npc["position"])
    ctx.console_on("host", f"player.setangle z {math.degrees(heading) % 360:.2f}")
    ctx.wait_for("the host faces Lydia before the guest talks",
                 lambda: abs(math.remainder(read("host")["viewer"]["yaw"] - heading, math.tau)) < 0.1, 5)
    before = read("host")["viewer"]
    ctx.activate_on("guest", copy["form"])
    last = {}

    def together(joined):
        host, guest = (read(who) for who in pickup.PLAYERS)
        last.update(host=host, guest=guest)
        shared = host["shared"]
        return (host["speaker"] == npc["form"] and guest["speaker"] == copy["form"]
                and host["open"] and host["menu"] is joined and guest["menu"]
                and guest["swf"]["state"] == 1 and guest["options"]
                and (not joined or host["swf"]["state"] == 1)
                and shared["id"] and shared == guest["shared"] and shared["speaker"] == npc["subject"]
                and set(shared["participants"]) == ({1, visitor} if joined else {visitor})
                and host["viewer"].get("look_limited") is joined
                and guest["viewer"].get("look_limited") is True)

    def agree(joined):
        ctx.wait_for("the host joins" if joined else "only the guest is in dialogue",
                     lambda: together(joined), 15, explain=lambda: str(last))

    def same_step():
        current = last["host"]["shared"]
        if any(current[key] != turn[key] for key in ("id", "speaker", "life", "step", "list")):
            raise ctx.failure(f"The conversation changed: {turn} -> {current}")

    agree(False)
    turn = last["host"]["shared"]
    start = last["host"]["viewer"]
    if (math.dist(start["position"], before["position"]) > 5 or
            abs(math.remainder(start["yaw"] - before["yaw"], math.tau)) > 0.1):
        raise ctx.failure(f"Starting dialogue moved or turned the host: {before} -> {start}")

    def turned():
        state = read("host")
        view = state["viewer"]
        if state["menu"] or state["shared"]["id"] != turn["id"] or view.get("look_limited") is not False:
            raise ctx.failure(f"The host lost free look or the conversation while turning: {state}")
        facing = bearing(view["position"], view["speaker"])
        if (abs(math.remainder(view["yaw"] - facing, math.tau)) > 2.65 and
                abs(math.remainder(view["yaw"] - start["yaw"], math.tau)) > 2.62):
            return view
        ctx.player_command("host", {"cmd": "mouse", "dx": 90, "dy": 0})
        return None

    away = ctx.wait_for("the mouse turns the host over 150 degrees away from Lydia", turned, 12)
    ctx.hold_key("host", "w", 1.5)
    agree(False)
    host = last["host"]
    end = host["viewer"]
    log(f"Host yaw {start['yaw']:.2f} -> {away['yaw']:.2f}, distance {gap(start):.0f} -> {gap(end):.0f}")
    if gap(end) < max(250, gap(start) + 150):
        raise ctx.failure(f"The host did not walk clear of Lydia: {start} -> {end}")
    ctx.wait_for("600 host frames beyond talk range", lambda: ctx.game_frame("host") >= host["frame"] + 600, 30)
    agree(False)
    same_step()

    # Direct activation tests joining the same step. It does not exercise crosshair reach.
    ctx.activate_on("host", npc["form"])
    agree(True)
    same_step()
    ctx.tap_key("host", TAB_KEY)
    agree(False)
    same_step()
    ctx.tap_key("guest", TAB_KEY)
    ctx.wait_for("the last participant releases both games",
                 lambda: all(not (row := read(who))["speaker"] and not row["menu"] and not row["shared"]["id"]
                             for who in pickup.PLAYERS), 12)
