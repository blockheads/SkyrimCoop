"""Shared quests and gifts to NPCs, from the journals of two freshly loaded games."""
from contextlib import contextmanager

from .inventory import chest_list, guest_record, open_menus
from ..checks import Missing, inventory, quests
from ..checks.story import expected
from ..common import (
    ACTIVATE_KEY, CR03_QUEST, GOLDEN_CLAW_QUEST, HOME_CELL, ITEM_LISTS, LUTE_QUEST, SWEETROLL,
    TAB_KEY,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from . import native_followers, pickup, population

MOSS_MOTHER, VALDR, HEALING = 0x376EE, 0x411B9, 0x3EADD
MOSS_MOTHER_LOCATION = 0x1927E
RIVERWOOD, ALVOR = 0x2BF9C, 0x13482


@contextmanager
def fresh_quests(ctx):
    """Finn's Lute, The Golden Claw and a Companions job with random targets, before the guest joins."""
    population.fresh(ctx, HOME_CELL)
    try:
        read(ctx, arm=True)
        yield (SharedQuest(ctx, "BardsCollegeLute", LUTE_QUEST), SharedQuest(ctx, "MS13", GOLDEN_CLAW_QUEST),
               SharedQuest(ctx, "CR03", CR03_QUEST))
    finally:
        read(ctx, stop=True)


class SharedQuest:
    """One quest in both journals. Stage events and fragments count from the last `count_afresh`."""

    def __init__(self, ctx, name, form):
        self.ctx, self.name, self.form = ctx, name, form
        self.fragments_before_join = None

    def count_afresh(self):
        read(self.ctx, self.form, arm=True)

    def host_starts(self):
        self.count_afresh()
        self.ctx.console_on("host", f"startquest {self.name}")

    def host_stops(self):
        self.ctx.console_on("host", f"stopquest {self.name}")

    def host_sets_stage(self, stage):
        self.ctx.console_on("host", f"setstage {self.name} {stage}")

    def host_completes(self):
        self.ctx.console_on("host", f"completequest {self.name}")

    def host_resets(self):
        self.ctx.console_on("host", f"resetquest {self.name}")

    def guest_tries_stage(self, stage):
        self.count_afresh()
        self.ctx.console_on("guest", f"setstage {self.name} {stage}")

    def guest_world_script_sets_stage(self, stage):
        self.count_afresh()
        world_script_sets_stage(self.ctx, "guest", self.form, stage)

    def host_world_script_sets_stage(self, stage):
        self.count_afresh()
        world_script_sets_stage(self.ctx, "host", self.form, stage)

    def expect(self, label, problems, *, setup=False):
        return until(self.ctx, f"{self.name}: {label}", lambda: journals(self.ctx, self.form), problems, 15,
                     setup=setup)

    def expect_only_host_at_stage_15(self):
        rows = self.expect("only the host is at stage 15 before the join", quests.before_admission, setup=True)
        self.fragments_before_join = rows["host"].get("fragments")

    def expect_only_host_completed(self):
        self.expect("only the host has it completed before the join",
                    lambda rows: quests.host_ahead(rows, quests.COMPLETED), setup=True)

    def expect_only_host_started(self):
        self.expect("only the host has it running before the join",
                    lambda rows: quests.host_ahead(rows, quests.RUNNING), setup=True)

    def expect_joined_at_stage_15(self):
        self.expect("the guest joins at stage 15 and replays nothing", quests.admitted)

    def expect_joined_completed(self):
        self.expect("the guest joins with it completed and replays nothing",
                    lambda rows: quests.completed(rows, joined=True))

    def expect_joined_with_host_targets(self):
        self.expect("the guest joins with the host's random targets and replays nothing",
                    lambda rows: quests.radiant(rows, joined=True))

    def expect_guest_refused(self):
        check(self.ctx, f"{self.name}: the guest's console cannot advance a shared quest", read(self.ctx, self.form),
              quests.guest_attempt)

    def expect_objective_shown(self):
        self.expect("both journals show the objective and only the host runs a fragment",
                    lambda rows: quests.displayed(rows, self.fragments_before_join))

    def expect_completed(self):
        self.expect("completed in both journals", quests.completed)

    def expect_reset(self):
        self.expect("no stage or completion is left in either journal", quests.reset)

    def expect_guest_world_script_ignored(self):
        self.expect("a guest's world script leaves both journals reset", quests.guest_world_script_ignored)

    def expect_host_ran_its_script_stage(self):
        self.expect("the host's world script sets the stage once and both journals keep it", quests.host_script_stage)

    def expect_host_targets(self):
        self.expect("the guest takes the host's random targets", quests.radiant)

    def expect_stopped(self):
        self.expect("stopped in both journals", quests.stopped)


def world_script_sets_stage(ctx, who, quest, stage):
    """A quest's own script (no caller, no player's action) sets the stage on that game; done when its VM call returns.
    On the guest it is not the supported personal request (Dispatch::PapyrusCall::Suppress), so nothing is sent; a
    sweet roll then makes a round trip to the host's record, after anything the guest sent before it."""
    ctx.script_answer(who, "Quest", "SetCurrentStageID", [stage], on=quest)
    if who != "guest":
        return
    def counted(label, count):
        if type(count) is not int:  # None: the guest is unavailable to the host's record
            raise Missing(f"{label} unreadable ({count!r})")
        return count

    def readable(label):
        return lambda count: counted(label, count) is None or []

    record = guest_record(ctx, SWEETROLL)
    check(ctx, "the host's record of the guest's sweet rolls", record, readable("host record"), setup=True)
    own = ctx.item_count("guest", 0x14, SWEETROLL)
    check(ctx, "the guest's sweet rolls", own, readable("guest count"), setup=True)
    added = False
    ctx.console_on("guest", f"player.additem {SWEETROLL:X} 1")
    try:
        until(ctx, "the guest holds its added sweet roll", lambda: ctx.item_count("guest", 0x14, SWEETROLL),
              lambda count: [] if counted("guest count", count) == own + 1 else [f"guest {count}, expected {own + 1}"],
              5, setup=True)
        added = True
        until(ctx, "the host records the guest's later sweet roll", lambda: guest_record(ctx, SWEETROLL),
              lambda count: [] if counted("host record", count) == record + 1 else [f"host record {count}, expected {record + 1}"],
              10, setup=True)
    finally:
        if added:  # only the roll this step added: never one the guest had before
            with cleanup(ctx):
                ctx.console_on("guest", f"player.removeitem {SWEETROLL:X} 1")


def read(ctx, quest=LUTE_QUEST, **options):
    request = {"cmd": "quest_status", "quest": quest, **options}
    if not options.get("stop"):
        return {who: ctx.player_command(who, request) for who in pickup.PLAYERS}
    # A partial arm or a failed stop on one game must still release the other probe.
    stopped = {}
    for who in pickup.PLAYERS:
        with cleanup(ctx):
            stopped[who] = ctx.player_command(who, request)
    return stopped


def journals(ctx, quest=LUTE_QUEST):
    statuses = {who: ctx.game(who).read_status(live=True) or {} for who in pickup.PLAYERS}
    for who, status in statuses.items():
        if (status.get("session") or {}).get("world_ready") is not True:
            raise Missing(f"{who} world unavailable")
    return read(ctx, quest)


def guest_speaker(ctx, form):
    ctx.console_on("host", f"{form:X}.moveto player")
    ctx.console_on("host", f"{form:X}.setrestrained 1")
    pickup.connect(ctx)
    until(ctx, "guest can speak after arrival", lambda: ctx.takes_input("guest"),
          lambda ready: expected(ready, True, "takes input"), 15, setup=True)

    def ready(host, guest):
        return population.representative(host, guest, population.one(host, "form", form))

    actors = population.observe(ctx, f"{form:X} is alive with one ready copy", ready, timeout=20)
    return ready(actors["host"]["actors"], actors["guest"]["actors"])["form"]


def gift_list(ctx):
    """The guest sees what it can give or take. The host sees no menu."""
    def listing():
        menus = open_menus(ctx, "guest")
        if menus is None or "GiftMenu" not in menus:
            return dict(menus=menus)
        path = ITEM_LISTS + ".ItemsList.entryList"
        count = ctx.menu_var("guest", "GiftMenu", path + ".length")
        if type(count) not in (int, float) or count < 0 or not float(count).is_integer():
            raise Inconclusive(f"unreadable gift list length {count!r}")
        return dict(menus=menus, entries=[ctx.menu_var("guest", "GiftMenu", f"{path}.{i}.text")
                                          for i in range(int(count))])

    row = until(ctx, "[guest] gift list", listing, quests.gift_entries, 15)
    check(ctx, "[host] stays out of guest's gift menu", open_menus(ctx, "host"),
          lambda menus: inventory.menu_state(menus, "GiftMenu", False))
    print(f"[guest] gift list {row['entries']}")


def host_stacks(ctx):
    reply = ctx.player_command("host", {"cmd": "script_stacks"})
    if reply.get("truncated") is not False or not isinstance(reply.get("stacks"), list):
        raise Inconclusive(f"Incomplete host script_stacks for GiftMenu (truncated={reply.get('truncated')})")
    for stack in reply["stacks"]:
        if (type(stack.get("id")) is not int or not isinstance(stack.get("frames"), list)
                or not all(isinstance(frame, str) for frame in stack["frames"])):
            raise Inconclusive(f"Incomplete host VM stack {stack}")
    return reply["stacks"]


def host_gift_stack(ctx):
    stacks = host_stacks(ctx)
    calls = quests.gift_calls(stacks)
    related = [s for s in stacks if any(f.lower().startswith("tif_") or "giftmenu" in f.lower()
                                       for f in s["frames"])]
    check(ctx, "host waits for the gift selection",
          dict(calls=calls, count=len(stacks), related=related[:3] or stacks[:3]), quests.gift_stack_problems)
    print(f"Host waiting for a gift selection {calls[0]}")
    return calls[0]["id"]


def choose_gift(ctx, item):
    name = ctx.player_command("guest", {"cmd": "form", "form": item}).get("name")
    if not isinstance(name, str) or not name.strip():
        raise Inconclusive(f"guest cannot identify gift {item:X}")
    chest_list(ctx, "guest", menu="GiftMenu")
    ctx.select_entry("guest", "GiftMenu", ITEM_LISTS + ".ItemsList", name)
    stack_id = host_gift_stack(ctx)
    ctx.tap_key("guest", ACTIVATE_KEY)
    ctx.held_a_frame("guest")
    still_open = "GiftMenu" in ctx.menus("guest")
    sample(ctx, f"guest picked {name}", dict(gift_menu=still_open, stack=stack_id))
    if still_open:
        ctx.tap_key("guest", TAB_KEY)
    until(ctx, "the guest closes the gift menu", lambda: "GiftMenu" in ctx.menus("guest"),
          lambda opened: expected(opened, False, "GiftMenu open"), 10)
    wait_for_fragment(ctx, stack_id)


def wait_for_fragment(ctx, stack_id):
    until(ctx, f"host gift stack {stack_id} finishes",
          lambda: [s for s in host_stacks(ctx) if s["id"] == stack_id],
          lambda rows: expected(rows, [], "stranded host frames"), 10)


def potions(ctx):
    return tuple(ctx.item_count(player, 0x14, HEALING) for player in pickup.PLAYERS)


def potion_stock(ctx):
    return dict(counts=potions(ctx), recorded=guest_record(ctx, HEALING))


def prepare_valdr(ctx):
    """The quest's own Valdr beside both players, still wounded, and a potion for the guest. Gives his copy and the
    potion counts."""
    population.fresh(ctx, HOME_CELL)
    # The location change fills the original Valdr's alias before he moves.
    ctx.console_on("host", f"player.moveto {VALDR:X}")
    until(ctx, "host meets the original Valdr at Moss Mother Cavern", lambda: journals(ctx, MOSS_MOTHER),
          lambda row: quests.speaker(row["host"], VALDR)
          + expected(row["host"].get("player_location"), MOSS_MOTHER_LOCATION, "host location"), 45, setup=True)
    ctx.console_on("host", f"coc {HOME_CELL}")
    until(ctx, "host keeps Valdr's quest back in the test room",
          lambda: dict(journals(ctx, MOSS_MOTHER), ready=bool(ctx.takes_input("host"))),
          lambda row: quests.speaker(row["host"], VALDR)
          + expected(row["host"].get("player_location"), 0, "host location")
          + expected(row["ready"], True, "host takes input"), 45, setup=True)
    ctx.console_on("host", f"setstage {MOSS_MOTHER:X} 10")
    until(ctx, "host starts the potion offer before admission", lambda: journals(ctx, MOSS_MOTHER),
          lambda row: quests.speaker(row["host"], VALDR) + quests.needs_potion(row["host"], "host"), 15, setup=True)
    copy = guest_speaker(ctx, VALDR)
    until(ctx, "Valdr still needs help", lambda: journals(ctx, MOSS_MOTHER),
          lambda row: quests.needs_potion(row["host"], "host") + quests.needs_potion(row["guest"], "guest"),
          15, setup=True)
    old = check(ctx, "initial potion counts", potions(ctx), quests.initial_counts, setup=True)
    if not old[1]:  # a bigger stack could bring up the "how many" prompt
        ctx.console_on("guest", f"player.additem {HEALING:X} 1")
    before = (old[0], old[1] or 1)
    until(ctx, "both games record the guest's healing potions", lambda: potion_stock(ctx),
          lambda row: quests.stock_problems(row, before), 10, setup=True)
    return copy, before


@contextmanager
def wounded_valdr(ctx):
    """Valdr needs a healing potion. The guest joins beside him and carries one to spare."""
    copy, before = prepare_valdr(ctx)
    try:
        read(ctx, MOSS_MOTHER, arm=True)
        yield PotionForValdr(ctx, copy, before)
    finally:
        read(ctx, MOSS_MOTHER, stop=True)


class PotionForValdr:
    def __init__(self, ctx, copy, before):
        self.ctx, self.copy, self.before = ctx, copy, before

    def guest_offers_potion(self):
        """Valdr asks for help himself (B31F1 opens a blocking branch). The guest offers the potion."""
        self.ctx.activate_on("guest", self.copy)
        native_followers.pick_line(self.ctx, "guest", self.copy, 0xB31F0, 0x40F7E)

    def expect_menu_only_for_guest(self):
        gift_list(self.ctx)

    def expect_still_wounded(self):
        check(self.ctx, "Valdr stays wounded until the player chooses", read(self.ctx, MOSS_MOTHER),
              lambda row: quests.done(row["host"], 20, "host", False) + quests.done(row["guest"], 20, "guest", False))

    def guest_gives_potion(self):
        """The host's script waits for the choice and finishes with it."""
        choose_gift(self.ctx, HEALING)

    def expect_healed_by_one_potion(self):
        until(self.ctx, "only the host resumes Valdr's script after one transfer",
              lambda: journals(self.ctx, MOSS_MOTHER) | potion_stock(self.ctx),
              lambda row: quests.transfer(row, self.before), 15)


def sweetrolls(ctx):
    return (ctx.item_count("host", 0x14, SWEETROLL), ctx.item_count("guest", 0x14, SWEETROLL),
            ctx.item_count("host", ALVOR, SWEETROLL))


def shop_stock(ctx, copy):
    return dict(counts=sweetrolls(ctx), copied=ctx.item_count("guest", copy, SWEETROLL))


@contextmanager
def alvor_offers_supplies(ctx):
    """Alvor helps the party in Before the Storm. The host's Alvor gains a sweet roll after the guest joins."""
    population.fresh(ctx, HOME_CELL)
    ctx.console_on("host", "startquest MQ102A")
    ctx.console_on("host", "setstage MQ102A 40")
    until(ctx, "Alvor fills the Riverwood quest alias",
          lambda: ctx.player_command("host", {"cmd": "quest_status", "quest": RIVERWOOD}),
          lambda quest: quests.supplies_ready(quest, ALVOR), 15, setup=True)
    copy = guest_speaker(ctx, ALVOR)
    old = check(ctx, "initial sweetroll counts", sweetrolls(ctx), quests.initial_counts, setup=True)
    ctx.console_on("host", f"{ALVOR:X}.additem {SWEETROLL:X} 1")
    before = (old[0], old[1], old[2] + 1)
    until(ctx, "Alvor alone has the extra sweetroll", lambda: sweetrolls(ctx),
          lambda counts: quests.stock_problems(dict(counts=counts), before), 10, setup=True)
    try:
        read(ctx, RIVERWOOD, arm=True)
        yield SuppliesFromAlvor(ctx, copy, before)
    finally:
        read(ctx, RIVERWOOD, stop=True)


class SuppliesFromAlvor:
    def __init__(self, ctx, copy, before):
        self.ctx, self.copy, self.before = ctx, copy, before

    def guest_asks(self):
        self.ctx.activate_on("guest", self.copy)
        native_followers.pick_line(self.ctx, "guest", self.copy, 0x2D74B)

    def expect_menu_only_for_guest(self):
        gift_list(self.ctx)

    def expect_stock_unchanged(self):
        check(self.ctx, "both games show unchanged stock at GiftMenu open", shop_stock(self.ctx, self.copy),
              lambda row: quests.stock_problems(row, self.before))

    def guest_takes_sweetroll(self):
        """The host's script waits for the choice and finishes with it."""
        choose_gift(self.ctx, SWEETROLL)

    def expect_one_sweetroll_moved(self):
        """Alvor has one fewer on both games. The guest has it, the host's record agrees and the quest moves on."""
        until(self.ctx, "one sweetroll moved from Alvor to the guest on both games",
              lambda: (journals(self.ctx, RIVERWOOD) | shop_stock(self.ctx, self.copy)
                       | dict(recorded=guest_record(self.ctx, SWEETROLL))),
              lambda row: quests.transfer(row, self.before, supplies=True), 15)
