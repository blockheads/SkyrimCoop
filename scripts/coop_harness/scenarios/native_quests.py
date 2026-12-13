"""Read Skyrim's player journal, roles, stage dispatch and actual story-manager outcomes."""
from . import native_followers, pickup, population
from ..common import ACTIVATE_KEY, BANNERED_MARE, CR03_QUEST, HOME_CELL, ITEM_LISTS, LUTE_QUEST, SWEETROLL, TAB_KEY


def read(ctx, quest=LUTE_QUEST, **options):
    return {who: ctx.player_command(who, {"cmd": "quest_status", "quest": quest, **options})
            for who in pickup.PLAYERS}


def wait_for(ctx, label, quest, check, timeout=15):
    last = {}

    def sample():
        for who in pickup.PLAYERS:
            state = ctx.game(who).read_status() or {}
            if not state.get("session", {}).get("world_ready"):
                return False
        last.update(read(ctx, quest))
        return check(last["host"], last["guest"])

    ctx.wait_for(label, sample, timeout, explain=lambda: f"last quest observations {last}")
    return last


def matches(host, guest):
    return all(host[field] == guest[field] for field in
               ("flags", "stage", "done", "objectives", "roles", "history"))


def at_stage(quest, stage):
    return quest["stage"] == stage and stage in quest["done"]


def run(ctx):
    population.fresh(ctx, HOME_CELL)
    # Set a stage before admission. A guest loading the save must not run its fragment or issue a live notice.
    read(ctx, arm=True)
    try:
        ctx.console_on("host", "resetquest BardsCollegeLute")
        ctx.console_on("host", "setstage BardsCollegeLute 15")
        before = wait_for(ctx, "host has stage 15 before admission", LUTE_QUEST,
                          lambda h, g: at_stage(h, 15) and g["stage"] != 15 and 15 not in g["done"] and h["stages"])
        pickup.connect(ctx)
        wait_for(ctx, "guest loads stage 15 quietly", LUTE_QUEST,
                 lambda h, g: h["snapshot_pages"] and at_stage(g, 15) and matches(h, g)
                 and not g["stages"] and not g["fragments"])
        host = ctx.player_command("host", {"cmd": "quest_status", "quest": LUTE_QUEST, "census": True})
        print(f"Journal with {host['journal_length']} entries sent {host['snapshot_bytes']} bytes "
              f"in {host['snapshot_pages']} pages with {host['snapshot_records']} quests "
              f"and {host['snapshot_history']} history entries. "
              f"{host['snapshot_role_records']} records carried roles, "
              f"{host['shared_running']} shared quests currently running")
        read(ctx, arm=True)
        ctx.console_on("guest", "setstage BardsCollegeLute 20")
        attempted = read(ctx)
        guest = attempted["guest"]
        if (not matches(attempted["host"], guest) or not at_stage(guest, 15)
                or guest["stages"] or guest["fragments"] or 20 in guest["done"]):
            raise ctx.failure(f"guest advanced a shared quest {attempted}")
        ctx.console_on("host", "setstage BardsCollegeLute 20")

        def displayed(host, guest):
            return (matches(host, guest) and at_stage(guest, 20) and [20, 1] in guest["objectives"]
                    and guest["listed"] and host["stages"] > 0
                    and guest["stages"] == guest["skipped"] == host["stages"]
                    and (host["fragments"] or before["host"]["fragments"]) and not guest["fragments"])

        wait_for(ctx, "both journals show the objective and only the host can run a fragment", LUTE_QUEST, displayed)
        ctx.console_on("host", "completequest BardsCollegeLute")
        wait_for(ctx, "the host completes Finn's Lute on both games", LUTE_QUEST,
                 lambda h, g: h["flags"] & 2 and matches(h, g) and not g["fragments"])
        ctx.console_on("host", "resetquest BardsCollegeLute")
        wait_for(ctx, "reset removes the completed state and stages", LUTE_QUEST,
                 lambda h, g: not h["flags"] & 2 and 20 not in h["done"] and matches(h, g))

        ctx.console_on("host", "stopquest CR03")
        wait_for(ctx, "CR03 stops", CR03_QUEST, lambda h, g: not h["flags"] & 0x81 and matches(h, g))
        read(ctx, CR03_QUEST, arm=True)
        ctx.console_on("host", "startquest CR03")
        roles = wait_for(ctx, "guest adopts the host's radiant picks", CR03_QUEST,
                         lambda h, g: h["flags"] & 1 and any(not r[1] and r[2] != 0x14 for r in h["roles"])
                         and matches(h, g) and not g["fragments"])
        guest = roles["guest"]
        print(f"CR03 guest saved roles {guest['native_roles']}, displayed {guest['roles']}, "
              f"marker reads {guest['marker_reads']}")
        ctx.console_on("host", "stopquest CR03")
        wait_for(ctx, "CR03 stops on both games", CR03_QUEST, lambda h, g: not h["flags"] & 0x81 and matches(h, g))
    finally:
        read(ctx, stop=True)


def single_arrival(host, guest, guest_id, origin):
    # CLOC names a location form. Each game has its own actor handles and event IDs.
    destination = guest["player_location"]
    if (not destination or destination == origin or host["player_location"] != destination
            or not host["player_handle"] or not guest["player_handle"]):
        return False
    own = [row for row in guest["arrivals"] if row["location"] == destination
           and row["handle"] == guest["player_handle"]]
    if not own or any(not row["done"] or row["visited"] or row["started"] for row in own):
        return False

    local = host["player_handle"]
    participants = {local, *host["copies"]}
    group = [row for row in host["arrivals"] if row["location"] == destination and row["handle"] in participants]
    handles = {row["handle"] for row in group}
    if local not in handles or len(handles) < 2 or not all(row["done"] for row in group):
        return False
    judged = [row for row in group if row["visited"]]
    return (len(judged) == 1 and judged[0]["started"] and sum(row["started"] for row in group) == 1
            and (judged[0]["handle"] == local or judged[0]["guest"] == guest_id))


def arrivals(ctx):
    population.fresh(ctx, HOME_CELL)
    pickup.connect(ctx)
    guest_id = ctx.player_command("guest", {"cmd": "status"})["player_id"]
    try:
        origin = read(ctx, arm=True)["guest"]["player_location"]
        ctx.console_on("guest", f"coc {BANNERED_MARE}")
        wait_for(ctx, "one party arrival starts quests on the host and none on the guest",
                 LUTE_QUEST, lambda h, g: single_arrival(h, g, guest_id, origin), timeout=75)
    finally:
        read(ctx, stop=True)


MOSS_MOTHER, VALDR, HEALING = 0x376EE, 0x411B9, 0x3EADD
RIVERWOOD, ALVOR = 0x2BF9C, 0x13482


def guest_speaker(ctx, form):
    ctx.console_on("host", f"{form:X}.moveto player")
    ctx.console_on("host", f"{form:X}.setrestrained 1")
    pickup.connect(ctx)
    ctx.wait_for("guest can speak after arrival", lambda: ctx.takes_input("guest"), 15)

    def ready(host, guest):
        return population.representative(host, guest, population.one(host, "form", form))

    actors = population.observe(ctx, f"{form:X} is alive with one ready copy", ready, timeout=20)
    return ready(actors["host"]["actors"], actors["guest"]["actors"])["form"]


def gift_list(ctx):
    entries = ctx.wait_for("the guest sees the gift list", lambda: ctx.menu_entries("guest", "GiftMenu"), 15,
                           explain=lambda: f"menus {[ctx.menus(who) for who in pickup.PLAYERS]}")
    if "GiftMenu" in ctx.menus("host"):
        raise ctx.failure("The host opened the guest's gift menu")
    print(f"Guest gift list {entries}")


def host_stacks(ctx):
    reply = ctx.player_command("host", {"cmd": "script_stacks"})
    if reply.get("truncated") is not False or not isinstance(reply.get("stacks"), list):
        raise ctx.failure(f"Incomplete host script_stacks for GiftMenu (truncated={reply.get('truncated')}, "
                          f"fields {list(reply)})")
    return reply["stacks"]


def host_gift_stack(ctx):
    # The latent native stays on top of its caller. Alvor has more than one possible INFO.
    stacks = host_stacks(ctx)
    calls = [s for s in stacks if s["frames"] and s["frames"][0].lower() == "actor.showgiftmenu"]
    if (len(calls) != 1 or not calls[0]["id"]
            or not any(frame.lower().startswith("tif_") for frame in calls[0]["frames"][1:])):
        related = [s for s in stacks if any(f.lower().startswith("tif_") or "giftmenu" in f.lower()
                                           for f in s["frames"])]
        raise ctx.failure("Expected one host TIF calling Actor.ShowGiftMenu while the guest chooses. "
                          f"Found {len(calls)} gift calls in {len(stacks)} stacks. Host frames {related or stacks[:3]}")
    print(f"Host waiting for the guest's gift selection {calls[0]}")
    return calls[0]["id"]


def choose_gift(ctx, item):
    name = ctx.player_command("guest", {"cmd": "form", "form": item})["name"]
    ctx.select_entry("guest", "GiftMenu", ITEM_LISTS + ".ItemsList", name)
    stack_id = host_gift_stack(ctx)
    ctx.tap_key("guest", ACTIVATE_KEY)
    ctx.held_a_frame("guest")
    still_open = "GiftMenu" in ctx.menus("guest")
    print(f"Guest picked {name}. GiftMenu open after selection = {still_open}")
    if still_open:
        ctx.tap_key("guest", TAB_KEY)
    ctx.wait_for("the guest closes the gift menu", lambda: "GiftMenu" not in ctx.menus("guest"), 10)
    last = None

    def finished():
        nonlocal last
        last = next((s for s in host_stacks(ctx) if s["id"] == stack_id), None)
        return last is None

    ctx.wait_for(f"host gift stack {stack_id} finishes", finished, 10, explain=lambda: str(last))


def guest_record(ctx, item):
    return ctx.player_command("host", {"cmd": "guest_item_count", "item": item})["count"]


def gift_finished(host, guest, before, after, recorded):
    """Valdr can drink the potion. The two players' bags and both stage histories are decisive."""
    return (20 in host["done"] and 20 in guest["done"] and not guest["fragments"]
            and recorded == after[1] and after == (before[0], before[1] - 1))


def gift(ctx):
    """A guest picks the healing line and gives Valdr one potion. Its value lets the host set stage 20."""
    population.fresh(ctx, HOME_CELL)
    ctx.console_on("host", "setstage dunMossMotherQST 10")
    copy = guest_speaker(ctx, VALDR)
    wait_for(ctx, "Valdr still needs help", MOSS_MOTHER,
             lambda h, g: all(at_stage(row, 10) and 20 not in row["done"] for row in (h, g)))

    def counts():
        return tuple(ctx.item_count(who, 0x14, HEALING) for who in pickup.PLAYERS)

    old = counts()
    if None in old:
        raise ctx.failure(f"Cannot read initial potion counts {old}")
    ctx.console_on("guest", f"player.additem {HEALING:X} 1")
    before = (old[0], old[1] + 1)
    ctx.wait_for("both games record the guest's extra healing potion",
                 lambda: guest_record(ctx, HEALING) == before[1] and counts() == before, 10)
    read(ctx, MOSS_MOTHER, arm=True)
    try:
        ctx.activate_on("guest", copy)
        native_followers.pick_line(ctx, "guest", copy, 0xB31F1, 0xB8C94)
        native_followers.pick_line(ctx, "guest", copy, 0xB31F0, 0x40F7E)
        gift_list(ctx)
        if any(20 in r["done"] for r in read(ctx, MOSS_MOTHER).values()):
            raise ctx.failure("Valdr healed before the guest chose")
        choose_gift(ctx, HEALING)
        wait_for(ctx, "only the host resumes Valdr's script after one transfer", MOSS_MOTHER,
                 lambda h, g: gift_finished(h, g, before, counts(), guest_record(ctx, HEALING)))
        print(f"Valdr reached stage 20 on both games. Player potion counts {before} -> {counts()}")
    finally:
        read(ctx, MOSS_MOTHER, stop=True)


def supplies_ready(quest):
    return bool(quest["flags"] & 1 and 40 in quest["done"] and 50 not in quest["done"]
                and [3, False, ALVOR] in quest["native_roles"])


def supplies_finished(host, guest, before, after, recorded, copied):
    """Stage 47 runs before the menu opens. It says nothing about the player's selection."""
    return (47 in host["done"] and 47 in guest["done"] and not guest["fragments"]
            and recorded == after[1] and copied == after[2]
            and after == (before[0], before[1] + 1, before[2] - 1))


def supplies(ctx):
    """A guest asks Alvor for supplies and takes an item added on the host after arrival."""
    population.fresh(ctx, HOME_CELL)
    ctx.console_on("host", "startquest MQ102A")
    ctx.console_on("host", "setstage MQ102A 40")
    quest = lambda: ctx.player_command("host", {"cmd": "quest_status", "quest": RIVERWOOD})
    ctx.wait_for("Alvor fills the Riverwood quest alias", lambda: supplies_ready(quest()), 15,
                 explain=lambda: f"host quest {quest()}")
    copy = guest_speaker(ctx, ALVOR)

    def counts():
        return (ctx.item_count("host", 0x14, SWEETROLL), ctx.item_count("guest", 0x14, SWEETROLL),
                ctx.item_count("host", ALVOR, SWEETROLL))

    def copy_count():
        return ctx.item_count("guest", copy, SWEETROLL)

    old = counts()
    if None in old:
        raise ctx.failure(f"Cannot read original sweetroll counts {old}")
    ctx.console_on("host", f"{ALVOR:X}.additem {SWEETROLL:X} 1")
    before = (old[0], old[1], old[2] + 1)
    ctx.wait_for("Alvor alone has the extra sweetroll", lambda: counts() == before, 10,
                 explain=lambda: f"expected {before}, got {counts()}")
    read(ctx, RIVERWOOD, arm=True)
    try:
        ctx.activate_on("guest", copy)
        native_followers.pick_line(ctx, "guest", copy, 0x2D74B)
        gift_list(ctx)
        opened, copied = counts(), copy_count()
        if opened != before or copied != before[2]:
            raise ctx.failure(f"Expected {before} at GiftMenu open. Got {opened}, Alvor's guest copy {copied}")
        choose_gift(ctx, SWEETROLL)

        def transferred(host, guest):
            after, copied = counts(), copy_count()
            if supplies_finished(host, guest, before, after, guest_record(ctx, SWEETROLL), copied):
                print(f"Host, guest and Alvor sweetroll counts {before} -> {after}, Alvor's guest copy {copied}")
                return True

        wait_for(ctx, "one sweetroll moved from Alvor to the guest on both games", RIVERWOOD, transferred)
    finally:
        read(ctx, RIVERWOOD, stop=True)
