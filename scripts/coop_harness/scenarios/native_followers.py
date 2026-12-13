"""Recruit two kinds of companion in fresh QASmoke games, then change the leader and trade."""
import math
from time import monotonic

from . import pickup, population
from ..common import ACTIVATE_KEY, CREATED_ID, DOWN_KEY, HOME_CELL, LYDIA, TAB_KEY, UP_KEY

RECRUIT, FOLLOW, WAIT, DISMISS, TRADE = 0xB0EE6, 0x75083, 0x75084, 0x5C80C, 0x60020
DOG = 0x109487


def spawn(ctx, base):
    before = {a["form"] for a in ctx.player_command("host", {"cmd": "population"})["actors"]}
    ctx.console_on("host", f"player.placeatme {base:X} 1")

    def added(actors):
        return population.one([a for a in actors if a["form"] >= CREATED_ID and a["form"] not in before],
                              "base", base)

    def ready(host, guest):
        actor = added(host)
        return population.follows(actor, population.representative(host, guest, actor))

    rows = population.observe(ctx, f"{base:X} has one live guest copy", ready, timeout=20)
    npc = added(rows["host"]["actors"])
    copy = population.one(rows["guest"]["actors"], "subject", npc["subject"])
    return {"host": npc["form"], "guest": copy["form"]}


def read(ctx, forms):
    return {who: ctx.player_command(who, {"cmd": "follower_status", "actor": form})
            for who, form in forms.items()}


def agreed(rows, forms, slot, leader, target, *, waiting=False, dismissed=False):
    home, guest = (rows[who] for who in pickup.PLAYERS)
    if not all(row["ready"] for row in rows.values()):
        return False
    if not home["subject"] or (home["subject"], home["life"]) != (guest["subject"], guest["life"]):
        return False
    expected = rows[leader]["player"] if leader else 0
    if any((row["member"], row["leader"], row["waiting"]) != (not dismissed, expected, waiting)
           for row in rows.values()):
        return False
    if dismissed:
        return not home["teammate"] and not home[slot]
    return (home[slot] == forms["host"] and home["teammate"] and bool(home["wait_value"]) == waiting
            and (waiting or bool(target) and home["following"] == target))


def check(ctx, forms, slot, leader=None, **flags):
    last = {}

    def sample():
        last.update(read(ctx, forms))
        target = 0x14
        if leader == "guest" and last["guest"]["ready"]:
            actors = ctx.player_command("host", {"cmd": "population"})["actors"]
            player = population.one(actors, "subject", last["guest"]["player"])
            target = player["form"] if player and player["mode"] == "copy" else None
        return agreed(last, forms, slot, leader, target, **flags)

    ctx.wait_for(f"{slot} follows {leader} {flags}", sample, 20, explain=lambda: str(last))


def dialog(ctx, who):
    return ctx.player_command(who, {"cmd": "dialogue"})


def close(ctx):
    for who in pickup.PLAYERS:
        if dialog(ctx, who)["menu"]:
            ctx.tap_key(who, TAB_KEY)
    ctx.wait_for("both players leave the conversation",
                 lambda: all(not dialog(ctx, who)["shared"]["id"] for who in pickup.PLAYERS), 12)


def choose(ctx, who, forms, topic):
    close(ctx)
    ctx.activate_on(who, forms[who])
    pick_line(ctx, who, forms[who], topic)


def pick_line(ctx, who, speaker, topic, info=None):
    """Select an actual row by its keyboard highlight. A quest may reuse a topic for different speakers."""
    def choices():
        state = dialog(ctx, who)
        movie = state["swf"]
        if (state["menu"] and state["speaker"] == speaker and not state["speaker_talking"]
                and movie["state"] == 1 and movie["allow_progress"] == 1 and movie["cursor_index"] >= 0):
            # The previous list can still accept input while the NPC starts the next line.
            for index, option in enumerate(state["options"]):
                if option["topic"] == topic and (info is None or option["info"] == info):
                    return index, len(state["options"])

    index, count = ctx.wait_for(f"[{who}] dialogue offers topic {topic:X} (INFO {info})", choices, 15,
                                explain=lambda: str(dialog(ctx, who)))
    for _ in range(count + 1):
        swf = dialog(ctx, who)["swf"]
        if swf["cursor"] == topic and (info is None or swf["cursor_index"] == index):
            ctx.tap_key(who, ACTIVATE_KEY)
            return
        old = swf["cursor_index"]
        ctx.tap_key(who, DOWN_KEY if old < index else UP_KEY)
        ctx.wait_for("the highlight moves", lambda: dialog(ctx, who)["swf"]["cursor_index"] != old, 5)
    raise ctx.failure(f"[{who}] the highlight never reached {topic:X}")


def recruit(ctx):
    population.fresh(ctx, HOME_CELL)
    pickup.connect(ctx)
    human = spawn(ctx, int(LYDIA, 16))
    initial = read(ctx, human)["host"]
    if initial["human"] or initial["animal"]:
        raise ctx.failure(f"Both vanilla aliases must start empty in this fixture: {initial}")
    choose(ctx, "guest", human, RECRUIT)
    check(ctx, human, "human", "guest")
    close(ctx)
    return human


def run(ctx):
    human = recruit(ctx)
    dog = spawn(ctx, DOG)
    ctx.activate_on("guest", dog["guest"])
    check(ctx, dog, "animal", "guest")
    choose(ctx, "host", human, WAIT)
    check(ctx, human, "human", waiting=True)
    choose(ctx, "host", human, FOLLOW)
    ctx.wait_for("the host order clears Wait", lambda: not read(ctx, human)["host"]["wait_value"], 12)
    close(ctx)
    check(ctx, human, "human", "host")
    check(ctx, dog, "animal", "guest")
    choose(ctx, "guest", human, TRADE)
    try:
        ctx.wait_for("the guest opens this follower's pack",
                     lambda: read(ctx, human)["guest"]["trade"] == human["guest"], 12)
        if "ContainerMenu" in ctx.menus("host"):
            raise ctx.failure("The witness opened the picker's inventory")
        rows = read(ctx, human)
        if any(row["leader"] != rows["host"]["player"] for row in rows.values()):
            raise ctx.failure(f"Trading changed the leader: {rows}")
    finally:
        if "ContainerMenu" in ctx.menus("guest"):
            ctx.tap_key("guest", TAB_KEY)
    ctx.wait_for("the trade menu releases input", lambda: "ContainerMenu" not in ctx.menus("guest"), 8)
    choose(ctx, "guest", human, DISMISS)
    check(ctx, human, "human", dismissed=True)
    check(ctx, dog, "animal", "guest")
    close(ctx)


def beside(actors, member, leader):
    follower = population.one(actors, "subject", member)
    player = population.one(actors, "subject", leader)
    return (population.rendered(follower, "local") and population.rendered(player, "copy")
            and math.dist(follower["position"], player["position"]) < 350)


def idle(ctx):
    """A single teammate resting beside the guest can idle without repeated package resets."""
    human = recruit(ctx)

    def sample():
        status = ctx.player_command("host", {"cmd": "follower_status", "actor": human["host"]})
        if status["ready"] and status["member"] and status["teammate"] and not status["waiting"]:
            actors = ctx.player_command("host", {"cmd": "population"})["actors"]
            if beside(actors, status["subject"], status["leader"]):
                return status

    initial = ctx.wait_for("the follower reaches its guest", sample, 20)
    start = monotonic()
    next_read = start

    def quiet():
        nonlocal next_read
        if monotonic() < next_read:
            return False
        current = sample()
        if not current or any(initial[k] != current[k] for k in ("subject", "life", "leader", "restarts")):
            raise ctx.failure(f"Follower moved away, changed leaders or restarted Follow. Before {initial}, now {current}")
        next_read = monotonic() + 1
        return monotonic() - start >= 30

    ctx.wait_for("30 seconds beside the guest with zero Follow restarts", quiet, 40)
