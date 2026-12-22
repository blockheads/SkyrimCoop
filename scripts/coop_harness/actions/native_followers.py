"""Companions recruited in fresh QASmoke games, through the same dialogue lines a player picks."""
from contextlib import contextmanager

from . import pickup, population
from .inventory import chest_list, open_menus, wait_menu
from .physics import place_before
from ..checks import Missing, actors as bodies, followers, population as actors
from ..checks.combat import moved, together
from ..checks.dialogue import cursor, pick_ready, talking
from ..checks.session import differences, field
from ..common import ACTIVATE_KEY, CREATED_ID, DOWN_KEY, HOME_CELL, LYDIA, TAB_KEY, UP_KEY
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check as judge, observing, until

RECRUIT, FOLLOW, WAIT, DISMISS, TRADE = 0xB0EE6, 0x75083, 0x75084, 0x5C80C, 0x60020
DOG = 0x109487


def meet_lydia(ctx):
    """Two fresh games in one session, with Lydia beside them and no follower yet."""
    population.fresh(ctx, HOME_CELL)
    pickup.connect(ctx)
    lydia = Companion(ctx, int(LYDIA, 16), "human")
    judge(ctx, "both vanilla aliases start empty", lydia.read()["host"],
          lambda row: differences(row, dict(human=0, animal=0)), setup=True)
    return lydia


def meet_dog(ctx):
    return Companion(ctx, DOG, "animal")


class Companion:
    """One NPC on both games. `slot` is its place in Skyrim's follower quest, human or animal."""

    def __init__(self, ctx, base, slot):
        self.ctx, self.slot, self.forms = ctx, slot, spawn(ctx, base)
        self.start = None

    def read(self):
        return read(self.ctx, self.forms)

    def activate(self, who):
        self.ctx.activate_on(who, self.forms[who])

    def tell(self, who, topic):
        """The player starts a conversation and picks the line with the keys."""
        choose(self.ctx, who, self.forms, topic)

    def end_conversation(self):
        close(self.ctx)

    def expect_conversation_over(self):
        """Her goodbye ends it. Nobody presses Tab."""
        self.ctx.expect_conversation_over(10)

    def expect_follows(self, who):
        check(self.ctx, self.forms, self.slot, who)

    def expect_waiting(self):
        check(self.ctx, self.forms, self.slot, waiting=True)

    def expect_stops_waiting(self):
        until(self.ctx, "the order clears Wait", lambda: self.read()["host"],
              lambda row: differences(row, dict(ready=True, wait_value=0.0)), 12)

    def expect_dismissed(self):
        check(self.ctx, self.forms, self.slot, dismissed=True)

    def guest_walks_away(self):
        """From in front of the companion: QASmoke's hall has no navmesh, so it finds no way to a player across it."""
        place_before(self.ctx, "guest", self.forms["guest"], 110)
        self.start = judge(self.ctx, "the companion's place before the walk", self.position("host"),
                           bodies.positioned, setup=True)
        walk_away(self.ctx)

    def expect_walks_after_guest(self):
        until(self.ctx, "the companion walks after the guest",
              lambda: dict(start=self.start, now=self.position("host"), guest=self.ctx.my_position("guest")),
              followers.catches_up, 15)
        until(self.ctx, "the guest sees it where it walked",
              lambda: dict(copy=self.position("guest"), owner=self.position("host")),
              lambda row: together(row, 100, strict=True), 10)

    def guest_returns_to_host(self):
        """Everyone is in talking distance again."""
        place_before(self.ctx, "guest", self.ctx.player_copy("guest"), 110)

    def position(self, who):
        return (self.ctx.actor_state(who, self.forms[who]).get("placement") or {}).get("position")

    @contextmanager
    def guest_trades(self):
        """The guest asks to see the pack. Tab closes it."""
        ctx = self.ctx
        self.tell("guest", TRADE)
        try:
            until(ctx, "the guest opens this follower's pack", lambda: self.read()["guest"],
                  lambda row: differences(row, dict(ready=True, trade=self.forms["guest"])), 12)
            chest_list(ctx, "guest")  # before its lists show, the menu ignores Tab
            yield
        finally:
            with cleanup(ctx):
                if "ContainerMenu" in ctx.menus("guest", required=True):
                    ctx.tap_key("guest", TAB_KEY)
        wait_menu(ctx, "guest", "ContainerMenu", False, 8, description="the trade menu releases input")
        until(ctx, "the guest is back in the conversation", lambda: ctx.dialogue("guest"),
              lambda state: talking(state, self.forms["guest"]) + pick_ready(state), 8)

    def expect_pack_private_to_guest(self):
        """The host sees no menu and stays the leader."""
        judge(self.ctx, "trading keeps the host as leader and witness",
              dict(self.read(), menus=open_menus(self.ctx, "host")), followers.trade)


def walk_away(ctx):
    """The guest holds Forward for 450 units along the first clear bearing: the hall has no longer one from there."""
    start = judge(ctx, "guest starting position", ctx.my_position("guest"), bodies.positioned, setup=True)
    try:
        way = ctx.clear_way("guest", list(range(0, 360, 15)), 500)
    except GameCrash:
        raise
    except TestFailure as error:
        raise Inconclusive(f"blocked guest walk: {error}") from error
    ctx.console_on("guest", f"player.setangle z {way}")
    ctx.press("guest", "forward")
    try:
        until(ctx, "the followed guest walks away", lambda: ctx.my_position("guest"),
              lambda at: moved(at, start, 450), 15, setup=True)
    finally:
        with cleanup(ctx):
            ctx.release("guest", "forward")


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


def close(ctx):
    for who in pickup.PLAYERS:
        if ctx.dialogue(who).get("menu") is True:
            ctx.tap_key(who, TAB_KEY)
    until(ctx, "both players leave the conversation",
          lambda: {who: ctx.dialogue(who) for who in pickup.PLAYERS}, followers.closed, 12)


def choose(ctx, who, forms, topic):
    close(ctx)
    ctx.activate_on(who, forms[who])
    pick_line(ctx, who, forms[who], topic)


def pick_line(ctx, who, speaker, topic, info=None):
    """Select an actual row by its keyboard highlight. A quest may reuse a topic for different speakers."""
    choices = until(ctx, f"[{who}] dialogue offers topic {topic:X} (INFO {info})", lambda: ctx.dialogue(who),
                    lambda state: followers.offers(state, speaker, topic, info), 15)
    index = followers.option_index(choices, topic, info)
    state = ctx.dialogue(who)
    for _ in range(len(choices["options"]) + 1):
        try:
            old = cursor(state)
            selected = field(state["swf"], "cursor", int)
        except Missing as error:
            raise Inconclusive(f"[{who}] highlight unreadable: {error}") from error
        if selected == topic and (info is None or old == index):
            # A menu rebuilding its list takes no pick for a moment (allow_progress 0): a player waits for it.
            until(ctx, f"[{who}] confirms topic {topic:X}", lambda: ctx.dialogue(who),
                  lambda row: followers.highlighted(row, speaker, topic, info), 3)
            ctx.tap_key(who, ACTIVATE_KEY)
            return
        ctx.tap_key(who, DOWN_KEY if old < index else UP_KEY)
        state = until(ctx, "the highlight moves", lambda: ctx.dialogue(who),
                      lambda row: [] if cursor(row) != old else [f"highlight stayed on row {old}"], 5)
    raise ctx.failure(f"[{who}] the highlight never reached {topic:X}")
