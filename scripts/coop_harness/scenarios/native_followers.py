"""Recruit two kinds of companion in fresh QASmoke games, then change the leader and trade."""
from time import monotonic

from . import pickup, population
from ..actions.inventory import open_menus
from ..checks import Missing, followers, population as actors
from ..checks.dialogue import cursor
from ..checks.followers import agreed as agreed, beside as beside
from ..checks.inventory import menu_state
from ..checks.session import differences, field
from ..common import ACTIVATE_KEY, CREATED_ID, DOWN_KEY, HOME_CELL, LYDIA, TAB_KEY, UP_KEY
from ..errors import Inconclusive, cleanup
from ..evidence import check as judge, observing, until

RECRUIT, FOLLOW, WAIT, DISMISS, TRADE = 0xB0EE6, 0x75083, 0x75084, 0x5C80C, 0x60020
DOG = 0x109487


def run(ctx):
    human = recruit(ctx)
    dog = spawn(ctx, DOG)
    ctx.activate_on("guest", dog["guest"])
    check(ctx, dog, "animal", "guest")

    choose(ctx, "host", human, WAIT)
    check(ctx, human, "human", waiting=True)
    choose(ctx, "host", human, FOLLOW)
    until(ctx, "the host order clears Wait", lambda: read(ctx, human)["host"],
          lambda row: differences(row, dict(ready=True, wait_value=0.0)), 12)
    close(ctx)
    check(ctx, human, "human", "host")
    check(ctx, dog, "animal", "guest")

    trade(ctx, human)
    choose(ctx, "guest", human, DISMISS)
    check(ctx, human, "human", dismissed=True)
    check(ctx, dog, "animal", "guest")
    close(ctx)


def recruit(ctx):
    population.fresh(ctx, HOME_CELL)
    pickup.connect(ctx)
    human = spawn(ctx, int(LYDIA, 16))
    judge(ctx, "both vanilla aliases start empty", read(ctx, human)["host"],
          lambda row: differences(row, dict(human=0, animal=0)), setup=True)
    choose(ctx, "guest", human, RECRUIT)
    check(ctx, human, "human", "guest")
    close(ctx)
    return human


def spawn(ctx, base):
    with observing("host actors before recruitment"):
        before = {a["form"] for a in ctx.player_command("host", {"cmd": "population"})["actors"]}
    ctx.console_on("host", f"player.placeatme {base:X} 1")

    def added(actors):
        return population.one([a for a in actors if a["form"] >= CREATED_ID and a["form"] not in before],
                              "base", base)

    def problems(host, guest):
        actor = added(host)
        return actors.tracking(actor, population.representative(host, guest, actor), f"{base:X}")

    rows = population.census(ctx, f"{base:X} has one live guest copy", problems, timeout=20, setup=True)
    npc = added(rows["host"]["actors"])
    copy = population.one(rows["guest"]["actors"], "subject", npc["subject"])
    return {"host": npc["form"], "guest": copy["form"]}


def read(ctx, forms):
    with observing("follower status"):
        return {who: ctx.player_command(who, {"cmd": "follower_status", "actor": form})
                for who, form in forms.items()}


def check(ctx, forms, slot, leader=None, **flags):
    def pair():
        rows = read(ctx, forms)
        target = 0x14
        if leader == "guest" and field(rows["guest"], "ready", bool):
            player = field(rows["guest"], "player", int)
            with observing("host population"):
                population = ctx.player_command("host", {"cmd": "population"})
            target = followers.leader_form(field(population, "actors", list), player)
        return dict(rows, target=target)

    until(ctx, f"{slot} follows {leader} {flags}", pair,
          lambda row: followers.agreement(row, forms, slot, leader, row["target"], **flags), 20)


def trade(ctx, human):
    choose(ctx, "guest", human, TRADE)
    try:
        rows = until(ctx, "the guest opens this follower's pack", lambda: read(ctx, human),
                     lambda r: differences(r["guest"], dict(ready=True, trade=human["guest"])), 12)
        judge(ctx, "trading keeps the host as leader and witness", dict(rows, menus=open_menus(ctx, "host")),
              followers.trade)
    finally:
        with cleanup(ctx):
            if "ContainerMenu" in ctx.menus("guest", required=True):
                ctx.tap_key("guest", TAB_KEY)
    until(ctx, "the trade menu releases input", lambda: open_menus(ctx, "guest"),
          lambda menus: menu_state(menus, "ContainerMenu", False), 8)


def dialog(ctx, who):
    return ctx.dialogue(who)


def close(ctx):
    for who in pickup.PLAYERS:
        if dialog(ctx, who).get("menu") is True:
            ctx.tap_key(who, TAB_KEY)
    until(ctx, "both players leave the conversation",
          lambda: {who: dialog(ctx, who) for who in pickup.PLAYERS}, followers.closed, 12)


def choose(ctx, who, forms, topic):
    close(ctx)
    ctx.activate_on(who, forms[who])
    pick_line(ctx, who, forms[who], topic)


def pick_line(ctx, who, speaker, topic, info=None):
    """Select an actual row by its keyboard highlight. A quest may reuse a topic for different speakers."""
    choices = until(ctx, f"[{who}] dialogue offers topic {topic:X} (INFO {info})", lambda: dialog(ctx, who),
                    lambda state: followers.offers(state, speaker, topic, info), 15)
    index = followers.option_index(choices, topic, info)
    state = dialog(ctx, who)
    for _ in range(len(choices["options"]) + 1):
        try:
            old = cursor(state)
            selected = field(state["swf"], "cursor", int)
        except Missing as error:
            raise Inconclusive(f"[{who}] highlight unreadable: {error}") from error
        if selected == topic and (info is None or old == index):
            judge(ctx, f"[{who}] confirms topic {topic:X}", state,
                  lambda row: followers.highlighted(row, speaker, topic, info))
            ctx.tap_key(who, ACTIVATE_KEY)
            return
        ctx.tap_key(who, DOWN_KEY if old < index else UP_KEY)
        state = until(ctx, "the highlight moves", lambda: dialog(ctx, who),
                      lambda row: [] if cursor(row) != old else [f"highlight stayed on row {old}"], 5)
    raise ctx.failure(f"[{who}] the highlight never reached {topic:X}")


def idle(ctx):
    """A single teammate resting beside the guest can idle without repeated package resets."""
    human = recruit(ctx)

    def nearby():
        status = read(ctx, {"host": human["host"]})["host"]
        nearby = []
        if status.get("ready"):
            subjects = (status.get("subject"), status.get("leader"))
            with observing("host population"):
                population = ctx.player_command("host", {"cmd": "population"})
            nearby = [a for a in field(population, "actors", list) if a.get("subject") in subjects]
        return dict(status=status, actors=nearby)

    first = until(ctx, "the follower reaches its guest", nearby, followers.idle, 20)
    start = next_read = monotonic()

    def quiet():
        nonlocal next_read
        if monotonic() < next_read:
            return False
        try:
            row = nearby()
        except Missing as error:
            raise Inconclusive(f"missing idle sample: {error}") from error
        now = monotonic()
        judge(ctx, "idle beside the guest", dict(row, seconds=now - start),
              lambda current: followers.idle(current, first))
        next_read = now + 1
        return now - start >= 30

    ctx.wait_for("30 seconds beside the guest with zero Follow restarts", quiet, 40)
