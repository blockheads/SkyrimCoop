"""Read Skyrim's journals, roles, stage dispatch and story-manager outcomes."""
from . import native_followers, pickup, population
from ..actions.inventory import open_menus
from ..checks import Missing, inventory, quests
from ..checks.story import expected
from ..common import ACTIVATE_KEY, BANNERED_MARE, CR03_QUEST, HOME_CELL, ITEM_LISTS, LUTE_QUEST, LYDIA, SWEETROLL, TAB_KEY
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until

MOSS_MOTHER, VALDR, HEALING = 0x376EE, 0x411B9, 0x3EADD
MOSS_MOTHER_LOCATION = 0x1927E
RIVERWOOD, ALVOR = 0x2BF9C, 0x13482


def run(ctx):
    population.fresh(ctx, HOME_CELL)
    try:
        read(ctx, arm=True)
        ctx.console_on("host", "resetquest BardsCollegeLute")
        ctx.console_on("host", "setstage BardsCollegeLute 15")
        before = until(ctx, "host has stage 15 before admission", lambda: journals(ctx),
                       quests.before_admission, 15, setup=True)
        pickup.connect(ctx)
        until(ctx, "guest loads stage 15 quietly", lambda: journals(ctx), quests.admitted, 15)
        journal_size(ctx)
        finish_lute(ctx, before["host"].get("fragments"))
        radiant_roles(ctx)
    finally:
        read(ctx, stop=True)


def finish_lute(ctx, prior_fragments):
    read(ctx, arm=True)
    ctx.console_on("guest", "setstage BardsCollegeLute 20")
    check(ctx, "guest cannot advance a shared quest", read(ctx), quests.guest_attempt)
    ctx.console_on("host", "setstage BardsCollegeLute 20")
    until(ctx, "both journals show the objective and only the host can run a fragment",
          lambda: journals(ctx), lambda row: quests.displayed(row, prior_fragments), 15)
    ctx.console_on("host", "completequest BardsCollegeLute")
    until(ctx, "the host completes Finn's Lute on both games", lambda: journals(ctx), quests.completed, 15)
    ctx.console_on("host", "resetquest BardsCollegeLute")
    until(ctx, "reset removes the completed state and stages", lambda: journals(ctx), quests.reset, 15)


def radiant_roles(ctx):
    ctx.console_on("host", "stopquest CR03")
    until(ctx, "CR03 stops", lambda: journals(ctx, CR03_QUEST), quests.stopped, 15)
    read(ctx, CR03_QUEST, arm=True)
    ctx.console_on("host", "startquest CR03")
    roles = until(ctx, "guest adopts the host's radiant picks", lambda: journals(ctx, CR03_QUEST), quests.radiant, 15)
    guest = roles["guest"]
    print(f"CR03 guest saved roles {guest['native_roles']}, displayed {guest['roles']}, "
          f"marker reads {guest['marker_reads']}")
    ctx.console_on("host", "stopquest CR03")
    until(ctx, "CR03 stops on both games", lambda: journals(ctx, CR03_QUEST), quests.stopped, 15)


def journal_size(ctx):
    host = ctx.player_command("host", {"cmd": "quest_status", "quest": LUTE_QUEST, "census": True})
    print(f"Journal with {host['journal_length']} entries sent {host['snapshot_bytes']} bytes "
          f"in {host['snapshot_pages']} pages with {host['snapshot_records']} quests "
          f"and {host['snapshot_history']} history entries. "
          f"{host['snapshot_role_records']} records carried roles, "
          f"{host['shared_running']} shared quests currently running")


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


def wait_for(ctx, label, quest, check, timeout=15):
    """Keep the two-journal predicate interface for callers supplying their own checks."""
    return until(ctx, label, lambda: journals(ctx, quest),
                 lambda row: [] if check(row["host"], row["guest"]) else [f"last quest observations {row}"], timeout)


def matches(host, guest):
    return not quests.journal_problems(dict(host=host, guest=guest))


def at_stage(quest, stage):
    return not quests.at_stage(quest, stage, "quest")


def single_arrival(host, guest, guest_id, origin):
    try:
        return not quests.arrival_problems(dict(host=host, guest=guest), guest_id, origin)
    except Missing:
        return False


def arrivals(ctx):
    population.fresh(ctx, HOME_CELL)
    pickup.connect(ctx)
    guest_id = ctx.player_command("guest", {"cmd": "status"}).get("player_id")
    try:
        origin = read(ctx, arm=True)["guest"].get("player_location")
        if type(guest_id) is not int or not guest_id or type(origin) is not int:
            raise Inconclusive(f"missing guest or starting location ({guest_id}, {origin})")
        ctx.console_on("guest", f"coc {BANNERED_MARE}")
        until(ctx, "one party arrival starts quests on the host and none on the guest",
              lambda: journals(ctx), lambda row: quests.arrival_problems(row, guest_id, origin), 75)
    finally:
        read(ctx, stop=True)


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


def gift_list(ctx, who="guest"):
    def listing():
        menus = open_menus(ctx, who)
        if menus is None or "GiftMenu" not in menus:
            return dict(menus=menus)
        path = ITEM_LISTS + ".ItemsList.entryList"
        count = ctx.menu_var(who, "GiftMenu", path + ".length")
        if type(count) not in (int, float) or count < 0 or not float(count).is_integer():
            raise Inconclusive(f"unreadable gift list length {count!r}")
        return dict(menus=menus, entries=[ctx.menu_var(who, "GiftMenu", f"{path}.{i}.text")
                                          for i in range(int(count))])

    row = until(ctx, f"[{who}] gift list", listing, quests.gift_entries, 15)
    other = "host" if who == "guest" else "guest"
    check(ctx, f"[{other}] stays out of {who}'s gift menu", open_menus(ctx, other),
          lambda menus: inventory.menu_state(menus, "GiftMenu", False))
    print(f"[{who}] gift list {row['entries']}")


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


def guest_record(ctx, item):
    return ctx.player_command("host", {"cmd": "guest_item_count", "item": item}).get("count")


def gift_finished(host, guest, before, after, recorded):
    try:
        return not quests.transfer(dict(host=host, guest=guest, counts=after, recorded=recorded), before)
    except Missing:
        return False


def potions(ctx):
    return tuple(ctx.item_count(player, 0x14, HEALING) for player in pickup.PLAYERS)


def potion_stock(ctx):
    return dict(counts=potions(ctx), recorded=guest_record(ctx, HEALING))


def valdr_can_speak(quest):
    return not quests.speaker(quest, VALDR)


def prepare_valdr(ctx, who):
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
    ctx.console_on(who, f"player.additem {HEALING:X} 1")
    before = tuple(count + int(player == who) for player, count in zip(pickup.PLAYERS, old))
    until(ctx, f"both games record {who}'s extra healing potion", lambda: potion_stock(ctx),
          lambda row: quests.stock_problems(row, before), 10, setup=True)
    return (copy if who == "guest" else VALDR), before


def offer_potion(ctx, who, speaker):
    ctx.activate_on(who, speaker)
    native_followers.pick_line(ctx, who, speaker, 0xB31F1, 0xB8C94)
    native_followers.pick_line(ctx, who, speaker, 0xB31F0, 0x40F7E)
    gift_list(ctx, who)
    check(ctx, "Valdr stays wounded until the player chooses", read(ctx, MOSS_MOTHER),
          lambda row: quests.done(row["host"], 20, "host", False) + quests.done(row["guest"], 20, "guest", False))


def gift(ctx):
    """A guest gives Valdr one potion. Its value lets the host set stage 20."""
    copy, before = prepare_valdr(ctx, "guest")
    try:
        read(ctx, MOSS_MOTHER, arm=True)
        offer_potion(ctx, "guest", copy)
        choose_gift(ctx, HEALING)
        result = until(ctx, "only the host resumes Valdr's script after one transfer",
                       lambda: journals(ctx, MOSS_MOTHER) | potion_stock(ctx),
                       lambda row: quests.transfer(row, before), 15)
        print(f"Valdr reached stage 20 on both games. Player potion counts {before} -> {result['counts']}")
    finally:
        read(ctx, MOSS_MOTHER, stop=True)


def interrupt_picker(ctx, greeter):
    stack_id = host_gift_stack(ctx)
    check(ctx, "Lydia starts a forced greeting", ctx.force_greet("host", greeter["host"]),
          lambda started: expected(started, True, "started"))
    until(ctx, "Lydia interrupts the gift on both games",
          lambda: {who: dict(open="GiftMenu" in ctx.menus(who), talking=ctx.talking_to(who, greeter[who]))
                   for who in pickup.PLAYERS}, quests.greeting, 15)
    wait_for_fragment(ctx, stack_id)


def interrupt_gift(ctx):
    """Lydia interrupts the host's gift. Valdr's waiting script must finish without a potion."""
    speaker, before = prepare_valdr(ctx, "host")
    greeter = native_followers.spawn(ctx, int(LYDIA, 16))
    ctx.console_on("host", f"{greeter['host']:X}.setrestrained 1")
    offer_potion(ctx, "host", speaker)
    interrupt_picker(ctx, greeter)
    check(ctx, "interrupted gift leaves stage 10 and both potion counts unchanged",
          read(ctx, MOSS_MOTHER) | potion_stock(ctx), lambda row: quests.interrupted(row, before))


def supplies_ready(quest):
    return not quests.supplies_ready(quest, ALVOR)


def supplies_finished(host, guest, before, after, recorded, copied):
    row = dict(host=host, guest=guest, counts=after, recorded=recorded, copied=copied)
    try:
        return not quests.transfer(row, before, supplies=True)
    except Missing:
        return False


def sweetrolls(ctx):
    return (ctx.item_count("host", 0x14, SWEETROLL), ctx.item_count("guest", 0x14, SWEETROLL),
            ctx.item_count("host", ALVOR, SWEETROLL))


def shop_stock(ctx, copy):
    return dict(counts=sweetrolls(ctx), copied=ctx.item_count("guest", copy, SWEETROLL))


def supplies(ctx):
    """A guest asks Alvor for supplies and takes an item added on the host after arrival."""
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
        ctx.activate_on("guest", copy)
        native_followers.pick_line(ctx, "guest", copy, 0x2D74B)
        gift_list(ctx)
        check(ctx, "both games show unchanged stock at GiftMenu open", shop_stock(ctx, copy),
              lambda row: quests.stock_problems(row, before))
        choose_gift(ctx, SWEETROLL)
        until(ctx, "one sweetroll moved from Alvor to the guest on both games",
              lambda: journals(ctx, RIVERWOOD) | shop_stock(ctx, copy) | dict(recorded=guest_record(ctx, SWEETROLL)),
              lambda row: quests.transfer(row, before, supplies=True), 15)
    finally:
        read(ctx, RIVERWOOD, stop=True)
