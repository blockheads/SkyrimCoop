"""Equipment, Take All, gold, dropped heirlooms and form saves."""
import math
import sys
import time

from ..actions.inventory import count_now, equip_roundtrip, open_menus, purses, wait_count
from ..actions.join import base_view
from ..checks import Missing, chest, inventory as bag, join
from ..checks.inventory import counts, equals, menu_state, ready
from ..common import (
    ACTIVATE_KEY, GOLD, HEIRLOOM, IRON_SWORD, ITEM_LISTS, LYDIA, MENU_RIGHT_KEY, REFR_LOCK,
    SMALL_CHEST, SWEETROLL, TAB_KEY,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from . import menus

GAMES = ("", "client")
IRON_ARMOR = 0x00012E49
HIDE_ARMOR = 0x00013911
HELMET = 0x12E4D


def scenario_player_equipment_guest(ctx):
    """The guest equips, draws, sheathes and removes a sword. Its host copy follows each action."""
    equip_roundtrip(ctx, "client", "player", "", ctx.other_player, "client's character", ready_weapon=True)


def scenario_npc_equipment_lifecycle(ctx):
    """A host NPC changes weapons and then puts on a helmet missing from its outfit."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    equip_roundtrip(ctx, "", f"{npc:08X}", "client", lambda actors: copy if str(copy) in actors else None,
                    f"NPC copy {copy:08X}")
    ctx.console_on("", f"{npc:X}.additem 12E4D 1")
    ctx.console_on("", f"{npc:X}.equipitem 12E4D")
    until(ctx, "[host] the NPC wears the helmet", lambda: ctx.actor_state("", npc).get("equipment"),
          lambda row: bag.worn(row, HELMET), 10)
    until(ctx, "[guest] the copy wears what its owner wears",
          lambda: dict(copy=ctx.actor_state("client", copy).get("equipment"),
                       owner=ctx.actor_state("", npc).get("equipment")),
          lambda row: bag.same_equipment(row, HELMET), 10)


def scenario_native_unequip(ctx):
    """A guest removes a whole outfit and its host keeps wearing the same clothes."""
    from .pickup import connect

    connect(ctx)

    def worn(who):
        return ctx.player_command(who, {"cmd": "character"}).get("worn")

    before = check(ctx, "[host] starting outfit", worn("host"), lambda n: bag.raw_count(n, "worn pieces"), setup=True)
    for form in (IRON_ARMOR, HELMET):
        ctx.console_on("guest", f"player.additem {form:08X} 1")
        ctx.console_on("guest", f"player.equipitem {form:08X}")
    until(ctx, "the guest wears two or more pieces", lambda: worn("guest"), bag.outfit, 12, setup=True)
    ctx.player_command("guest", {"cmd": "unequip_all"})
    until(ctx, "every guest stack came off", lambda: worn("guest"), lambda n: equals(n, 0, "guest worn"), 12)
    check(ctx, "the host kept its outfit", worn("host"), lambda n: equals(n, before, "host worn"))


def scenario_chest_take_all(ctx):
    """Refresh each open list on remote removal, then check each Take All and the taker's copy."""
    before = ctx.container_items("", SMALL_CHEST)
    check(ctx, "same starting chest without sweet rolls",
          dict(host=before, guest=ctx.container_items("client", SMALL_CHEST)),
          lambda row: chest.agreement(row) + chest.no_rolls(row["host"], SWEETROLL), setup=True)
    held = {game: {item: count_now(ctx, game, 0x14, item) for item in [*before, SWEETROLL] if item != GOLD}
            for game in GAMES}
    gold = purses(ctx, setup=True)
    try:
        for reader in GAMES:
            menus.chest_list_follows(ctx, reader)
        guest_takes_rolls(ctx, held)
        host_takes_refill(ctx, held)
    finally:
        passed = sys.exc_info()[0] is None
        for game in GAMES:
            with cleanup(ctx):
                if "ContainerMenu" in ctx.menus(game):
                    ctx.menu(game, "ContainerMenu", show=False)
                    until(ctx, f"[{game or 'host'}] the container menu closed", lambda: open_menus(ctx, game),
                          lambda row: menu_state(row, "ContainerMenu", False), 5)
            with cleanup(ctx):
                remove_surplus(ctx, game, held[game])
        with cleanup(ctx):
            ctx.set_golds(gold, wait=False)
        with cleanup(ctx):
            restore_chest(ctx, before)
            if extra := count_now(ctx, "", SMALL_CHEST, SWEETROLL):
                ctx.console_on("", f"{SMALL_CHEST:X}.removeitem {SWEETROLL:X} {extra}")
            if passed:
                until(ctx, "[guest] the chest is as it was", lambda: ctx.container_items("client", SMALL_CHEST),
                      lambda row: chest.item_differences(row, before, "guest", "before"), 5)


def guest_takes_rolls(ctx, held):
    ctx.console_on("", f"{SMALL_CHEST:X}.additem {SWEETROLL:X} 2")
    for game in GAMES:
        wait_count(ctx, f"[{game or 'host'}] chest holds 2 sweet rolls", game, SMALL_CHEST, SWEETROLL, 2, 5)
    ctx.take_all("client", SMALL_CHEST)
    guest = held["client"][SWEETROLL] + 2
    until(ctx, "[guest] the host grants Take All and empties the chest",
          lambda: dict(chest=ctx.item_count("client", SMALL_CHEST, SWEETROLL),
                       player=ctx.item_count("client", 0x14, SWEETROLL)),
          lambda row: counts(row, dict(chest=0, player=guest)), 5)
    check(ctx, "[host] no guest menu", open_menus(ctx, ""), lambda row: menu_state(row, "ContainerMenu", False))
    left = check(ctx, "[guest] no rolls left", ctx.container_items("client", SMALL_CHEST),
                 lambda items: chest.no_rolls(items, SWEETROLL))
    until(ctx, "[host] chest matches the guest's remaining items", lambda: ctx.container_items("", SMALL_CHEST),
          lambda items: chest.item_differences(items, left), 5)
    wait_count(ctx, "[host] the guest copy holds both rolls", "", ctx.client_on_host(), SWEETROLL, 2, 5)
    check(ctx, "only the guest gained sweet rolls",
          dict(host=ctx.item_count("", 0x14, SWEETROLL), guest=ctx.item_count("client", 0x14, SWEETROLL)),
          lambda row: counts(row, dict(host=held[""][SWEETROLL], guest=guest)))


def host_takes_refill(ctx, held):
    ctx.console_on("", f"{SMALL_CHEST:X}.additem {SWEETROLL:X} 1")
    wait_count(ctx, "[guest] the sweet roll is in its chest", "client", SMALL_CHEST, SWEETROLL, 1, 5)
    ctx.take_all("", SMALL_CHEST)
    check(ctx, "[guest] no host menu", open_menus(ctx, "client"), lambda row: menu_state(row, "ContainerMenu", False))
    host = held[""][SWEETROLL] + 1
    wait_count(ctx, "[host] Take All puts the sweet roll in the host's bag", "", 0x14, SWEETROLL, host, 5)

    def host_copy():
        copy = ctx.other_player(ctx.actors_on("client"))
        return dict(form=copy, rolls=ctx.item_count("client", copy, SWEETROLL) if copy else None)

    until(ctx, "[guest] the host copy holds the sweet roll", host_copy, lambda row: equals(row["rolls"], host, "rolls"), 5)
    wait_count(ctx, "[guest] no rolls left", "client", SMALL_CHEST, SWEETROLL, 0, 5)
    check(ctx, "the chests agree and the guest kept its share",
          dict(guest=ctx.container_items("client", SMALL_CHEST), host=ctx.container_items("", SMALL_CHEST),
               rolls=ctx.item_count("client", 0x14, SWEETROLL)),
          lambda row: chest.agreement(row) + equals(row["rolls"], held["client"][SWEETROLL] + 2, "guest rolls"))


def remove_surplus(ctx, game, held):
    for item, count in held.items():
        if (taken := count_now(ctx, game, 0x14, item) - count) > 0:
            ctx.console_on(game, f"player.removeitem {item:X} {taken}")


def restore_chest(ctx, before, *, remove_extra=False):
    for item, count in before.items():
        missing = count - count_now(ctx, "", SMALL_CHEST, item)
        if missing > 0:
            ctx.console_on("", f"{SMALL_CHEST:X}.additem {item:X} {missing}")
        elif missing < 0 and remove_extra:
            ctx.console_on("", f"{SMALL_CHEST:X}.removeitem {item:X} {-missing}")


def scenario_income_shared_spend_own(ctx):
    """Chest income and quest rewards reach both purses. Only the spender pays."""
    before = ctx.container_items("", SMALL_CHEST)
    held = {item: count_now(ctx, "client", 0x14, item) for item in before if item != GOLD}
    start = purses(ctx, setup=True)
    try:
        ctx.set_party_gold(start[""])
        amount = before.get(GOLD, 0) + 50
        ctx.console_on("", f"{SMALL_CHEST:X}.additem f 50")
        wait_count(ctx, "[guest] chest holds the added 50 gold", "client", SMALL_CHEST, GOLD, amount, 5)
        ctx.take_all("client", SMALL_CHEST)
        purse = start[""] + amount
        purses(ctx, "each player gained the guest's take", {"": purse, "client": purse})
        spend_separately(ctx, purse)
        copy = ctx.client_on_host()
        ctx.console_on("", f"{copy:X}.additem f 25")
        purses(ctx, "a reward on the guest's character reaches both players", {"": purse - 5, "client": purse + 5})
        until(ctx, "[guest] HUD shows the scripted reward", lambda: ctx.hud_messages("client"),
              lambda row: bag.message(row, "(25)"), 10)
        ctx.hold()
    finally:
        with cleanup(ctx):
            if "ContainerMenu" in ctx.menus("client"):
                ctx.menu("client", "ContainerMenu", show=False)
            remove_surplus(ctx, "client", held)
        with cleanup(ctx):
            restore_chest(ctx, before, remove_extra=True)
        with cleanup(ctx):
            ctx.set_golds(start, wait=False)


def spend_separately(ctx, purse):
    heard = {game: ctx.system_chat(game) for game in GAMES}
    spender = ctx.player_record("").get("name")
    if not spender:
        raise Inconclusive("missing spender name")
    ctx.console_on("", "player.removeitem f 30")
    purses(ctx, "only the host paid 30", {"": purse - 30, "client": purse})
    for game in GAMES:
        until(ctx, f"[{game or 'host'}] chat names the spender of 30 gold", lambda: ctx.system_chat(game),
              lambda lines: bag.spend_chat(lines, heard[game], spender), 10)
    ctx.console_on("client", "player.removeitem f 20")
    purses(ctx, "only the guest paid 20", {"": purse - 30, "client": purse - 20})


def scenario_host_drop_reaches_guest(ctx):
    """The guest picks up the host's enchanted, tempered and renamed sword."""
    heirloom_exchange(ctx, "", "client")


def scenario_guest_drop_reaches_host(ctx):
    """The guest keeps its original drop as the twin of the host's one sword."""
    heirloom_exchange(ctx, "client", "")


def heirloom_exchange(ctx, dropper, other):
    swords, held, carried = ctx.heirloom_start()
    try:
        ctx.player_command(dropper, {"cmd": "give_item", **HEIRLOOM})
        until(ctx, f"[{dropper or 'host'}] the player carries the heirloom", lambda: ctx.heirlooms(dropper),
              lambda n: equals(n, carried[dropper] + 1, "heirlooms"), 5, setup=True)
        dropped = ctx.player_command(dropper, {"cmd": "drop", "item": IRON_SWORD}).get("object")
        if type(dropped) is not int or not dropped:
            raise Inconclusive("drop returned no sword reference")
        if not dropper:
            check(ctx, f"[host] dropped sword {dropped:X} kept its extra data", ctx.item_stacks("", dropped),
                  lambda row: bag.dropped(row, HEIRLOOM))

        def new_swords():
            ref = ctx.new_loose_sword(other, swords[other])
            return [] if ref is None else [ref]

        twin = until(ctx, f"[{other or 'host'}] one new iron sword lies in the world", new_swords, bag.has_ref, 10)[0]
        until(ctx, f"[{other or 'host'}] the sword carries the heirloom's extra data",
              lambda: ctx.item_stacks(other, twin), lambda row: bag.dropped(row, HEIRLOOM), 5)
        if dropper:
            ctx.settled(twin)
            check(ctx, "[guest] only the original dropped sword remains",
                  sorted(set(ctx.loose_swords("client")) - swords["client"]),
                  lambda refs: equals(refs, [dropped], "new swords"))
        stays_where_it_rests(ctx, dropper, dropped, other, twin)
        pick_up_heirloom(ctx, dropper, dropped, other, twin, held, carried)
    finally:
        with cleanup(ctx):
            ctx.put_back_heirlooms(swords, held, carried)


def pick_up_heirloom(ctx, dropper, dropped, other, twin, held, carried):
    ctx.player_command(other, {"cmd": "activate", "object": twin})
    until(ctx, f"[{other or 'host'}] the player carries the heirloom", lambda: ctx.heirlooms(other),
          lambda n: equals(n, carried[other] + 1, "heirlooms"), 10)
    until(ctx, f"[{dropper or 'host'}] the dropped sword is gone", lambda: list(ctx.loose_swords(dropper)),
          lambda refs: bag.gone(refs, dropped), 10)
    if dropper:
        check(ctx, "[guest] the player did not get the heirloom back", ctx.heirlooms("client"),
              lambda n: equals(n, carried["client"], "guest heirlooms"))
        return
    until(ctx, "[guest] the sword is gone", lambda: list(ctx.loose_swords("client")),
          lambda refs: bag.gone(refs, twin), 10)
    copy = ctx.client_on_host()
    until(ctx, "[host] the guest copy carries the sword", lambda: ctx.item_count("", copy, IRON_SWORD),
          lambda n: bag.gained(n, held["client"]), 5)
    check(ctx, "only the guest carries the extra heirloom",
          dict(host=ctx.heirlooms(""), guest=ctx.heirlooms("client")),
          lambda row: counts(row, dict(host=carried[""], guest=carried["client"] + 1)))


def stays_where_it_rests(ctx, dropper, dropped, other, twin):
    """Keep the two extremes of a ten second watch, including any fall followed by a snap back."""
    rest = until(ctx, f"[{dropper or 'host'}] the sword rests", lambda: ctx.body_of(dropper, dropped),
                 bag.resting, 10)["position"]
    until(ctx, f"[{other or 'host'}] shows it where it rests", lambda: ctx.body_of(other, twin),
          lambda row: bag.near_rest(row, rest), 10)
    watch = dict(rest=rest, farthest=rest, lowest=rest, at=0, samples=0)
    start = time.monotonic()
    while (elapsed := time.monotonic() - start) < 10:
        try:
            body = ctx.body_of(other, twin)
            position = bag.point((body or {}).get("position"), "sword position")
        except (Missing, Inconclusive) as error:
            check(ctx, "sword stayed put before lost reading", watch, bag.drift)
            raise Inconclusive(f"lost sword at {elapsed:.1f}s: {error}") from error
        watch["samples"] += 1
        if position[2] < watch["lowest"][2]:
            watch["lowest"] = position
        if math.dist(position, rest) > math.dist(watch["farthest"], rest):
            watch.update(farthest=position, at=elapsed)
        time.sleep(0.1)
    check(ctx, f"[{other or 'host'}] sword stayed at rest for 10 s", watch, bag.drift)


def scenario_form_state_round_trips(ctx):
    """Compare saved character sections, then save, unlock and restore a door."""
    copy = next(iter(ctx.other_players(_game=ctx.game(""))), None)
    if copy is None:
        raise Inconclusive("[host] no guest copy for form save")
    check(ctx, f"[host] copy {copy:X} saves the guest's bytes", base_view(ctx, copy), join.base_problems)
    door = ctx.inner_door()

    def state():
        return ctx.cell_objects("").get(door)

    try:
        ctx.lock_on("", door, True, 50)
        until(ctx, f"[host] door {door:X} is locked at 50", state, lambda row: bag.lock(row, True), 10, setup=True)
        saved = check(ctx, "saved lock bytes", ctx.form_save("", door, flags=REFR_LOCK).get("data"), bag.saved_lock)
        ctx.lock_on("", door, False)
        until(ctx, f"[host] door {door:X} is unlocked", state, lambda row: bag.lock(row, False), 10, setup=True)
        ctx.player_command("", {"cmd": "form_load", "form": door, "flags": REFR_LOCK, "data": saved})
        until(ctx, f"[host] door {door:X} is locked at 50 again", state, lambda row: bag.lock(row, True), 10)
        check(ctx, "[host] the lock saves the same bytes after load", ctx.form_save("", door, flags=REFR_LOCK).get("data"),
              lambda data: equals(data, saved, "lock bytes"))
    finally:
        for name in GAMES:
            with cleanup(ctx):
                if ctx.door_lock(name, door)[0]:
                    ctx.lock_on(name, door, False)


def scenario_guest_swaps_armor_after_join(ctx):
    """The guest rejoins in iron and switches to hide through the inventory menu."""
    try:
        ctx.console_on("client", f"player.additem {IRON_ARMOR:08X} 1")
        ctx.console_on("client", f"player.equipitem {IRON_ARMOR:08X}")
        until(ctx, "[guest] wears iron armor", lambda: ctx.actor_state("client", 0x14).get("equipment"),
              lambda row: bag.worn(row, IRON_ARMOR), 5, setup=True)
        ctx.player_command("client", {"cmd": "leave_session"})
        until(ctx, "[guest] leaving returns to the main menu", lambda: ctx.game_state("client").get("main_menu"), ready, 30)
        until(ctx, "[host] removes the leaving guest", lambda: ctx.game_state("").get("players"),
              lambda players: equals(players, [], "remaining players"), 15)
        ctx.joins_with_world("joins again")
        until(ctx, "[guest] wears iron armor again", lambda: ctx.actor_state("client", 0x14).get("equipment"),
              lambda row: bag.worn(row, IRON_ARMOR), 10)
        equip_hide(ctx)
        keeps_hide(ctx)
    finally:
        with cleanup(ctx):
            close_inventory(ctx)
        for armor in (HIDE_ARMOR, IRON_ARMOR):
            with cleanup(ctx):
                ctx.console_on("client", f"player.removeitem {armor:X} 1")


def equip_hide(ctx):
    ctx.console_on("client", f"player.additem {HIDE_ARMOR:08X} 1")
    until(ctx, "[guest] takes input", lambda: ctx.takes_input("client"), ready, 10, setup=True)
    ctx.tap_key("client", TAB_KEY)
    until(ctx, "[guest] the character menu opens", lambda: open_menus(ctx, "client"),
          lambda row: menu_state(row, "TweenMenu", True), 5)
    ctx.tap_key("client", MENU_RIGHT_KEY)
    ctx.tap_key("client", ACTIVATE_KEY)
    until(ctx, "[guest] the inventory opens", lambda: open_menus(ctx, "client"),
          lambda row: menu_state(row, "InventoryMenu", True), 5)
    ctx.select_entry("client", "InventoryMenu", ITEM_LISTS + ".CategoriesList", "$Apparel")
    ctx.tap_key("client", MENU_RIGHT_KEY)
    until(ctx, "[guest] the apparel list opens", lambda: ctx.menu_var("client", "InventoryMenu", ITEM_LISTS + ".currentState"),
          lambda row: chest.lists(row, (2,)), 5)
    ctx.select_entry("client", "InventoryMenu", ITEM_LISTS + ".ItemsList", "Hide Armor")
    ctx.tap_key("client", ACTIVATE_KEY)
    until(ctx, "[guest] switched from iron to hide", lambda: ctx.actor_state("client", 0x14).get("equipment"),
          lambda row: bag.worn(row, HIDE_ARMOR, IRON_ARMOR), 5)
    ctx.tap_key("client", TAB_KEY)
    until(ctx, "[guest] the inventory closes", lambda: open_menus(ctx, "client"),
          lambda row: menu_state(row, "InventoryMenu", False), 5)


def keeps_hide(ctx):
    def copy():
        status = ctx.game("").read_status(live=True) or {}
        world = status.get("world") or {}
        form = next((k for k, v in world.items() if v.get("player") and k != "20"), None)
        if form is None and "20" not in world:
            return None
        return dict(form=int(form) if form else None, equipment=world.get(form, {}).get("equipment"),
                    frame=(status.get("frames") or {}).get("frames"))

    first = until(ctx, "[host] the guest copy switched from iron to hide", copy,
                  lambda row: bag.armor(row, HIDE_ARMOR, IRON_ARMOR), 10)
    if type(first["frame"]) is not int:
        raise Inconclusive("no frame for the guest's new armor")

    def watch():
        row = copy()
        if row is not None and (problems := bag.armor(row, HIDE_ARMOR, IRON_ARMOR, first["form"])):
            sample(ctx, "guest copy lost hide armor", row, problems)
            raise ctx.failure("[host] " + " | ".join(problems))
        return row

    # Keep observing across the owner's periodic worn-set snapshot.
    until(ctx, "[host] the guest copy keeps hide armor", watch, lambda row: bag.through_snapshot(row, first["frame"]), 15)


def close_inventory(ctx):
    def open_count():
        menus = open_menus(ctx, "client")
        if menus is None:
            raise Inconclusive("unreadable inventory menus")
        return len({"InventoryMenu", "TweenMenu"}.intersection(menus))

    while (opened := open_count()):
        ctx.tap_key("client", TAB_KEY)
        until(ctx, "[guest] a menu closes", open_count, lambda n: bag.fewer_menus(n, opened), 5)
