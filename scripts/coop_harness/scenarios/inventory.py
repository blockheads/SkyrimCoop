"""Scenarios inventory for the co-op harness."""
import math
import sys
import time
from ..common import (
    ACTIVATE_KEY,
    GOLD,
    HEIRLOOM,
    IRON_SWORD,
    LYDIA,
    MENU_RIGHT_KEY,
    REFR_LOCK,
    SMALL_CHEST,
    SWEETROLL,
    TAB_KEY,
)
from ..errors import TestFailure
from ..utilities import log


def scenario_player_equipment_guest(ctx):
    """The guest equips, draws, sheathes and removes a sword; its host copy follows each action."""
    ctx.equip_roundtrip("client", "player", "", ctx.other_player, "client's character", ready_weapon=True)

def scenario_npc_equipment_lifecycle(ctx):
    """A host NPC equips and removes a sword, then puts on a helmet its outfit lacks; its copy follows each change.
    (A copy's drift by the engine's own reset: GameTests, equipment_flows.cpp's torch repair.)"""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    ctx.equip_roundtrip("", f"{npc:08X}", "client", lambda actors: copy if str(copy) in actors else None,
                        f"NPC copy {copy:08X}")
    def equipment(instance, form_id):
        _game = ctx.game(instance)
        return set((((_game.read_status() or {}).get("world") or {}).get(str(form_id)) or {}).get("equipment") or [])
    ctx.console_on("", f"{npc:X}.additem 12E4D 1")
    ctx.console_on("", f"{npc:X}.equipitem 12E4D")
    ctx.wait_for("[host] the NPC wears the helmet", lambda: 0x12E4D in equipment("", npc), 10)
    ctx.wait_for("[client] the copy wears what its owner wears", lambda: equipment("client", copy) == equipment("", npc), 10)

def scenario_chest_take_all(ctx):
    """Both players use Take All: items reach the acting player and its copy.
    The other game keeps its menu closed and its own player's inventory unchanged."""
    chest = SMALL_CHEST
    before = ctx.container_items("", chest)
    # Gold: set back by set_party_gold, not per item.
    held = {name: {item: ctx.item_count(name, 0x14, item) or 0 for item in [*before, SWEETROLL] if item != GOLD}
            for name in ("", "client")}
    start_golds = ctx.player_golds()
    try:
        if (theirs := ctx.container_items("client", chest)) != before:
            raise ctx.failure(f"[guest] chest {chest:X} holds other items than the host's to begin with: "
                              + ctx.item_differences(before, theirs, "host", "guest"))
        if SWEETROLL in before:
            raise ctx.failure(f"[host] chest {chest:X} holds sweetrolls to begin with")
        ctx.console_on("", f"{chest:X}.additem {SWEETROLL:X} 2")
        for name in ("", "client"):
            ctx.wait_for(f"[{'guest' if name else 'host'}] chest {chest:X} holds 2 sweetrolls",
                     lambda name=name: ctx.item_count(name, chest, SWEETROLL) == 2, 5)
        ctx.take_all("client", chest)
        ctx.wait_for("[guest] the host grants Take All and empties the chest",
                 lambda: ctx.item_count("client", chest, SWEETROLL) == 0 and
                         ctx.item_count("client", 0x14, SWEETROLL) == held["client"][SWEETROLL] + 2, 5)
        if "ContainerMenu" in ctx.menus(""):
            raise ctx.failure("[host] the guest's opening of the chest opened the host's menu")
        left = ctx.container_items("client", chest)
        if SWEETROLL in left:
            raise ctx.failure(f"[guest] Take All left {left[SWEETROLL]} sweetrolls in the chest")
        try:
            ctx.wait_for(f"[host] chest {chest:X} holds what the guest's does ({len(left)} kinds)",
                     lambda: ctx.container_items("", chest) == left, 5)
        except TestFailure as error:
            raise ctx.failure(f"{error}: {ctx.item_differences(ctx.container_items('', chest), left, 'host', 'guest')}") from None
        copy = ctx.client_on_host()
        ctx.wait_for("[host] the guest player's copy holds the sweetrolls", lambda: ctx.item_count("", copy, SWEETROLL) == 2, 5)
        if ctx.item_count("", 0x14, SWEETROLL) != held[""][SWEETROLL]:
            raise ctx.failure("[host] the guest's Take All changed the host player's inventory")
        if (rolls := ctx.item_count("client", 0x14, SWEETROLL)) != held["client"][SWEETROLL] + 2:
            raise ctx.failure(f"[guest] the player holds {rolls} sweetrolls, not {held['client'][SWEETROLL] + 2}")
        # The host's own take must also empty the guest's copy of the chest.
        ctx.console_on("", f"{chest:X}.additem {SWEETROLL:X} 1")
        ctx.wait_for("[guest] the sweetroll is in its chest", lambda: ctx.item_count("client", chest, SWEETROLL) == 1, 5)
        ctx.take_all("", chest)
        if "ContainerMenu" in ctx.menus("client"):
            raise ctx.failure("[guest] the host's Take All opened the guest's container menu")
        ctx.wait_for("[host] Take All puts the sweetroll in the host player's inventory",
                 lambda: ctx.item_count("", 0x14, SWEETROLL) == held[""][SWEETROLL] + 1, 5)
        copy = ctx.other_player(ctx.actors_on("client"))
        ctx.wait_for("[guest] the host player's copy holds the sweetroll",
                 lambda: ctx.item_count("client", copy, SWEETROLL) == held[""][SWEETROLL] + 1, 5)
        ctx.wait_for(f"[guest] chest {chest:X} holds no sweetroll", lambda: ctx.item_count("client", chest, SWEETROLL) == 0, 5)
        if ctx.container_items("client", chest) != ctx.container_items("", chest):
            raise ctx.failure(f"[guest] chest {chest:X} holds other items than the host's")
        if (rolls := ctx.item_count("client", 0x14, SWEETROLL)) != held["client"][SWEETROLL] + 2:
            raise ctx.failure(f"[guest] the player holds {rolls} sweetrolls: the host's take reached it")
    finally:
        passed = sys.exc_info()[0] is None  # a failed step's name is the failure, not the clean-up's
        for name in ("", "client"):
            if "ContainerMenu" in ctx.menus(name):
                ctx.player_command(name, {"cmd": "menu", "name": "ContainerMenu", "show": False})
                ctx.wait_for(f"[{'guest' if name else 'host'}] the container menu is closed after cleanup",
                         lambda name=name: "ContainerMenu" not in ctx.menus(name), 5)
            for item, count in held[name].items():
                if (taken := (ctx.item_count(name, 0x14, item) or 0) - count) > 0:
                    ctx.console_on(name, f"player.removeitem {item:X} {taken}")
        ctx.set_golds(start_golds, wait=False)
        for item, count in before.items():
            if (missing := count - (ctx.item_count("", chest, item) or 0)) > 0:
                ctx.console_on("", f"{chest:X}.additem {item:X} {missing}")
        if extra := ctx.item_count("", chest, SWEETROLL):
            ctx.console_on("", f"{chest:X}.removeitem {SWEETROLL:X} {extra}")
        if passed:
            ctx.wait_for("[guest] the chest is as it was", lambda: ctx.container_items("client", chest) == before, 5)


def stays_where_it_rests(ctx, dropper, dropped, other, twin):
    """Once the dropper's sword rests, the other game shows its twin there for 10 s, never falling on its own and
    snapped back (the 2026-11-02 report)."""
    ctx.wait_for(f"[{dropper or 'host'}] the sword rests", lambda: (b := ctx.body_of(dropper, dropped)) and not b["awake"], 10)
    rest = ctx.body_of(dropper, dropped)["position"]
    ctx.wait_for(f"[{other or 'host'}] shows it where it rests",
                 lambda: (b := ctx.body_of(other, twin)) and math.dist(b["position"], rest) < 5, 10,
                 explain=lambda: f"rest {[round(x) for x in rest]}, its body {ctx.body_of(other, twin)}")
    lowest, worst, start = 0.0, (0.0, 0.0), time.monotonic()
    while time.monotonic() - start < 10:
        body = ctx.body_of(other, twin)
        lowest = max(lowest, rest[2] - body["position"][2])
        if (off := math.dist(body["position"], rest)) > worst[0]:
            worst = (off, round(time.monotonic() - start, 1))
        time.sleep(0.1)
    if lowest > 5 or worst[0] > 5:
        raise ctx.failure(f"[{other or 'host'}] the sword {dropper or 'host'} dropped does not stay put: it fell up to "
                          f"{lowest:.1f} below its rest, farthest {worst[0]:.1f} off at {worst[1]} s")


def lines_since(before, after):
    """The chat lines after `before`: the chat keeps its last 50, so the old ones may have scrolled off its top."""
    for kept in range(min(len(before), len(after)), -1, -1):
        if after[:kept] == before[len(before) - kept:]:
            return after[kept:]
    return after


def scenario_income_shared_spend_own(ctx):
    """Income is every player's, a spend only its spender's (inventory-changes.md, "Gold"). Both carry the same to
    begin with. The guest takes 50 gold from a chest (Take All): every player gains it. The host's player spends 30
    and the guest's 20: each pays alone. The host's game gives the guest's character 25, as a quest reward its action
    ran does (rule 2): every player gains it. Each copy carries what its player does."""
    chest = SMALL_CHEST
    before = ctx.container_items("", chest)
    held = {item: ctx.item_count("client", 0x14, item) or 0 for item in before if item != GOLD}
    gold = ctx.party_gold()
    start_golds = ctx.player_golds()
    try:
        ctx.set_party_gold(gold)
        in_chest = before.get(GOLD, 0)
        ctx.console_on("", f"{chest:X}.additem f 50")
        ctx.wait_for(f"[guest] chest {chest:X} holds the 50 gold",
                 lambda: ctx.item_count("client", chest, GOLD) == in_chest + 50, 5)
        ctx.take_all("client", chest)
        purse = gold + in_chest + 50
        ctx.wait_party_gold(f"the guest's take is every player's: each carries {purse}", purse)

        heard = {game: ctx.system_chat(game) for game in ("", "client")}  # only lines after the spend count
        spender = ctx.player_record("")["name"]  # the chat names the spender's character
        ctx.console_on("", "player.removeitem f 30")
        ctx.wait_golds("only the host's player paid its 30", {"": purse - 30, "client": purse})
        for game in ("", "client"):  # everyone hears who spent it
            ctx.wait_for(f"[{game or 'host'}] its chat tells the host's player spent 30 gold",
                         lambda game=game: any(line.startswith(f"{spender} ") and line.endswith(" 30 gold")
                                                     for line in lines_since(heard[game], ctx.system_chat(game))), 10)
        ctx.console_on("client", "player.removeitem f 20")
        ctx.wait_golds("only the guest paid its 20", {"": purse - 30, "client": purse - 20})

        copy = ctx.client_on_host()
        ctx.console_on("", f"{copy:X}.additem f 25")
        ctx.wait_golds("a reward on the guest's character is every player's", {"": purse - 5, "client": purse + 5})
        ctx.wait_for("[client] its HUD shows the reward its character got from the host's script",
                     lambda: any("(25)" in m for m in ctx.hud_messages("client")), 10)
        ctx.hold()
    finally:
        if "ContainerMenu" in ctx.menus("client"):
            ctx.player_command("client", {"cmd": "menu", "name": "ContainerMenu", "show": False})
        for item, count in held.items():
            if (taken := (ctx.item_count("client", 0x14, item) or 0) - count) > 0:
                ctx.console_on("client", f"player.removeitem {item:X} {taken}")
        for item, count in before.items():
            if (missing := count - (ctx.item_count("", chest, item) or 0)) > 0:
                ctx.console_on("", f"{chest:X}.additem {item:X} {missing}")
            elif missing < 0:
                ctx.console_on("", f"{chest:X}.removeitem {item:X} {-missing}")
        ctx.set_golds(start_golds, wait=False)

def scenario_host_drop_reaches_guest(ctx):
    """Feature 6: the host's player drops an enchanted, tempered, renamed sword. The guest's world shows one sword
    with all of it, resting where the host's rests; the guest's player picks it up, and it is gone from both worlds, in the guest's player's inventory
    (extra data and all) and on the host's copy of it."""
    swords, held, carried = ctx.heirloom_start()
    try:
        ctx.player_command("", {"cmd": "give_item", **HEIRLOOM})
        ctx.wait_for("[host] the player carries the heirloom", lambda: ctx.heirlooms("") == carried[""] + 1, 5)
        dropped = ctx.player_command("", {"cmd": "drop", "item": IRON_SWORD})["object"]
        stacks = ctx.item_stacks("", dropped)
        if not stacks or not ctx.is_heirloom(stacks[0]):
            raise ctx.failure(f"[host] the dropped sword {dropped:X} lost its extra data: {ctx.describe_stacks(stacks)}")
        twin = ctx.wait_for("[guest] one sword like the host's dropped one lies in its world",
                        lambda: ctx.new_loose_sword("client", swords["client"]), 10)
        try:
            ctx.wait_for("[guest] its sword carries the heirloom's extra data", lambda: ctx.is_heirloom(ctx.item_stacks("client", twin)[0]), 5)
        except TestFailure as error:
            raise ctx.failure(f"{error}: {ctx.describe_stacks(ctx.item_stacks('client', twin))}") from None
        stays_where_it_rests(ctx, "", dropped, "client", twin)
        ctx.player_command("client", {"cmd": "activate", "object": twin})
        ctx.wait_for("[guest] its player carries the heirloom", lambda: ctx.heirlooms("client") == carried["client"] + 1, 10)
        ctx.wait_for("[host] the dropped sword is gone from its world", lambda: dropped not in ctx.loose_swords(""), 10)
        ctx.wait_for("[guest] the sword is gone from its world", lambda: twin not in ctx.loose_swords("client"), 10)
        copy = ctx.client_on_host()
        ctx.wait_for("[host] the guest player's copy carries the sword", lambda: (ctx.item_count("", copy, IRON_SWORD) or 0) > held["client"], 5)
        if ctx.heirlooms("") != carried[""] or ctx.heirlooms("client") != carried["client"] + 1:
            raise ctx.failure(f"[both] the heirloom is carried {ctx.heirlooms('') - carried['']} more times on the host, "
                              f"{ctx.heirlooms('client') - carried['client']} on the guest")
    finally:
        ctx.put_back_heirlooms(swords, held, carried)

def scenario_guest_drop_reaches_host(ctx):
    """Feature 6: the guest's player drops the heirloom. The host's world makes the one sword the party sees, with all
    its extra data; the guest's own stays its twin (one sword, not two), resting where the guest's rests; the host's
    player picks it up and it is gone
    from both worlds."""
    swords, held, carried = ctx.heirloom_start()
    try:
        ctx.player_command("client", {"cmd": "give_item", **HEIRLOOM})
        ctx.wait_for("[guest] the player carries the heirloom", lambda: ctx.heirlooms("client") == carried["client"] + 1, 5)
        dropped = ctx.player_command("client", {"cmd": "drop", "item": IRON_SWORD})["object"]
        made = ctx.wait_for("[host] one sword like the guest's dropped one lies in its world",
                        lambda: ctx.new_loose_sword("", swords[""]), 10)
        try:
            ctx.wait_for("[host] its sword carries the heirloom's extra data", lambda: ctx.is_heirloom(ctx.item_stacks("", made)[0]), 5)
        except TestFailure as error:
            raise ctx.failure(f"{error}: {ctx.describe_stacks(ctx.item_stacks('', made))}") from None
        # The host's creation came back to the guest: its own drop is the twin, no second sword.
        ctx.settled(made)
        if (now := set(ctx.loose_swords("client")) - swords["client"]) != {dropped}:
            raise ctx.failure(f"[guest] lying in its world: {', '.join(f'{r:X}' for r in sorted(now))}, not its own drop {dropped:X} alone")
        stays_where_it_rests(ctx, "client", dropped, "", made)
        ctx.player_command("", {"cmd": "activate", "object": made})
        ctx.wait_for("[host] its player carries the heirloom", lambda: ctx.heirlooms("") == carried[""] + 1, 10)
        ctx.wait_for("[guest] its dropped sword is gone from its world", lambda: dropped not in ctx.loose_swords("client"), 10)
        if ctx.heirlooms("client") != carried["client"]:
            raise ctx.failure("[guest] the player carries the heirloom again")
    finally:
        ctx.put_back_heirlooms(swords, held, carried)


def scenario_form_state_round_trips(ctx):
    """World-state sync step 3: a form's save data through our own buffers. The client's character base
    and the host's copy of it save the same bytes (the appearance went through FormState on spawn, form ids
    as network ids); a door's lock saved on the host, unlocked, and loaded back is locked again."""
    _game = ctx.game('')
    copy = next(iter(ctx.other_players(_game=_game)), None)
    if copy is None:
        raise ctx.failure("[host] no copy of the client's character")
    if differ := ctx.copy_base_differences(copy):
        raise ctx.failure(f"[host] the copy's base {copy:X} saves other bytes than the client's own, in the sections of "
                          f"change flags {differ}")
    log("[host] the copy's base saves the client's bytes")
    door = ctx.inner_door()
    try:
        ctx.lock_on("", door, True, 50)
        ctx.wait_for(f"[host] door {door:X} is locked at 50", lambda: ctx.door_lock("", door) == (True, 50), 10, _game=_game)
        saved = ctx.form_save("", door, flags=REFR_LOCK)
        ctx.lock_on("", door, False)
        ctx.wait_for(f"[host] door {door:X} is unlocked", lambda: not ctx.door_lock("", door)[0], 10, _game=_game)
        ctx.player_command("", {"cmd": "form_load", "form": door, "flags": REFR_LOCK, "data": saved["data"]})
        ctx.wait_for(f"[host] door {door:X} is locked at 50 again", lambda: ctx.door_lock("", door) == (True, 50), 10, _game=_game)
        if ctx.form_save("", door, flags=REFR_LOCK)["data"] != saved["data"]:
            raise ctx.failure(f"[host] door {door:X} saves other bytes after the load")
    finally:
        for name in ("", "client"):
            if ctx.door_lock(name, door)[0]:
                ctx.lock_on(name, door, False)


IRON_ARMOR = 0x00012E49
HIDE_ARMOR = 0x00013911


def scenario_guest_swaps_armor_after_join(ctx):
    """The guest joins again wearing iron armor (the host puts its kept character back on), then puts on hide armor
    from the inventory menu: its game and the host's copy wear the hide armor (the 2026-10-31 playtest S7: the
    join force-equipped the kept worn set, so the menu could not replace it)."""
    worn = lambda instance, actor: ctx.actor_state(instance, actor).get("equipment", [])
    host_copy = lambda: ctx.player_copy("")
    root = "_root.Menu_mc.InventoryLists_mc"
    try:
        ctx.console_on("client", f"player.additem {IRON_ARMOR:08X} 1")
        ctx.console_on("client", f"player.equipitem {IRON_ARMOR:08X}")
        ctx.wait_for("[client] the guest wears iron armor", lambda: IRON_ARMOR in worn("client", 0x14), 5)
        ctx.player_command("client", {"cmd": "leave_session"})
        ctx.wait_for("[client] leaving returns to the main menu", lambda: ctx.game_state("client").get("main_menu"), 30)
        ctx.wait_for("[host] removes the leaving guest", lambda: not ctx.session_players(""), 15)
        ctx.joins_with_world("joins again")
        ctx.wait_for("[client] the guest wears iron armor again", lambda: IRON_ARMOR in worn("client", 0x14), 10)
        ctx.console_on("client", f"player.additem {HIDE_ARMOR:08X} 1")
        ctx.wait_for("[client] the game takes input", lambda: ctx.takes_input("client"), 10)
        ctx.tap_key("client", TAB_KEY)
        ctx.wait_for("[client] the character menu opens", lambda: "TweenMenu" in ctx.menus("client"), 5)
        ctx.tap_key("client", MENU_RIGHT_KEY)
        ctx.tap_key("client", ACTIVATE_KEY)
        ctx.wait_for("[client] the inventory opens", lambda: "InventoryMenu" in ctx.menus("client"), 5)
        ctx.select_entry("client", "InventoryMenu", root + ".CategoriesList", "$Apparel")
        ctx.tap_key("client", MENU_RIGHT_KEY)
        ctx.wait_for("[client] the apparel list opens", lambda: ctx.menu_var("client", "InventoryMenu", root + ".currentState") == 2, 5)
        ctx.select_entry("client", "InventoryMenu", root + ".ItemsList", "Hide Armor")
        ctx.tap_key("client", ACTIVATE_KEY)
        ctx.wait_for("[client] the guest wears the hide armor, not the iron",
                     lambda: HIDE_ARMOR in (w := worn("client", 0x14)) and IRON_ARMOR not in w, 5)
        ctx.tap_key("client", TAB_KEY)
        ctx.wait_for("[client] the inventory closes", lambda: "InventoryMenu" not in ctx.menus("client"), 5)
        ctx.wait_for("[host] the guest's copy wears the hide armor, not the iron",
                     lambda: HIDE_ARMOR in (w := worn("", host_copy())) and IRON_ARMOR not in w, 10)
        # The owner's worn-set snapshots come every 3 s: the copy keeps the hide armor through one.
        frame = ctx.game_frame("")
        def keeps_it():
            if HIDE_ARMOR not in (w := worn("", host_copy())) or IRON_ARMOR in w:
                raise ctx.failure(f"[host] the guest's copy went back to {w}")
            return ctx.game_frame("") > frame + 300
        ctx.wait_for("[host] the guest's copy keeps the hide armor", keeps_it, 15)
    finally:
        menus = lambda: len({"InventoryMenu", "TweenMenu"} & set(ctx.menus("client")))
        while (open_menus := menus()):
            ctx.tap_key("client", TAB_KEY)
            ctx.wait_for("[client] a menu closes", lambda: menus() < open_menus, 5)
        ctx.console_on("client", f"player.removeitem {HIDE_ARMOR:X} 1")
        ctx.console_on("client", f"player.removeitem {IRON_ARMOR:X} 1")

def scenario_native_unequip(ctx):
    """A guest removes a whole outfit and its host keeps wearing the same clothes."""
    from .pickup import connect

    connect(ctx)

    def worn(who):
        return ctx.player_command(who, {"cmd": "character"})["worn"]

    before = worn("host")
    for form in (IRON_ARMOR, 0x12E4D):
        ctx.console_on("guest", f"player.additem {form:08X} 1")
        ctx.console_on("guest", f"player.equipitem {form:08X}")
    ctx.wait_for("the guest wears two or more pieces", lambda: worn("guest") >= 2, 12)
    ctx.player_command("guest", {"cmd": "unequip_all"})
    ctx.wait_for("every guest stack came off", lambda: worn("guest") == 0, 12)
    if worn("host") != before:
        raise ctx.failure("The guest's unequip changed the host's worn set")
