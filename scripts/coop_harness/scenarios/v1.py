"""Scenarios v1 for the co-op harness."""
import argparse
import functools
import time
from contextlib import ExitStack

from . import followers, solo_save
from .combat import scenario_death_wipe_host_loads
from ..common import (
    BOOT_TIMEOUT,
    WORLD_TIMEOUT,
    ACTIVATE_KEY,
    BLUE_MOUNTAIN_FLOWER,
    DOWN_KEY,
    FIRE_DAMAGE_ENCHANTMENT,
    HEIRLOOM,
    INN,
    INN_DOOR_INSIDE,
    IRON_SWORD,
    ITEM_LISTS,
    JOURNAL_ROOT,
    JOURNAL_SYSTEM,
    MENU_RIGHT_KEY,
    RACE_MENU,
    SMALL_CHEST,
    TAB_KEY,
    UP_KEY,
    WHEAT,
    WOLF,
    WINDOWS,
    WINDOW_SIZE,
)
from ..errors import TestFailure
from ..utilities import log


def move_quit_cursor(ctx, instance, point):
    width, height = WINDOW_SIZE if WINDOWS else (1280, 720)
    ctx.move_cursor(instance, (round(point[0] * width / 1280), round(point[1] * height / 720)))


def open_quit_panel(ctx, instance):
    value = lambda field: ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + field)
    ctx.tap_key(instance, 0x01)
    ctx.wait_for("the journal opens", lambda: "Journal Menu" in ctx.menus(instance), 5)
    move_quit_cursor(ctx, instance, (910, 100))
    ctx.click(instance)
    ctx.wait_for("the system tab opens",
                lambda: ctx.menu_var(instance, "Journal Menu", JOURNAL_ROOT + ".iCurrentTab") == 2, 5)
    move_quit_cursor(ctx, instance, (700, 300))
    for _ in range(12):
        selected = value("CategoryList.selectedIndex")
        if value(f"CategoryList.entryList.{int(selected)}.text") == "$QUIT":
            break
        ctx.tap_key(instance, DOWN_KEY)
        ctx.wait_for("the category highlight moves", lambda: value("CategoryList.selectedIndex") != selected, 5)
    else:
        raise ctx.failure("Quit is absent from the system menu")
    ctx.tap_key(instance, ACTIVATE_KEY)
    ctx.wait_for("the quit list opens", lambda: value("iCurrentState") == 8, 5)

def quit_to_menu(ctx, instance):
    open_quit_panel(ctx, instance)
    value = lambda field: ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + field)
    move_quit_cursor(ctx, instance, (700, 150))
    if value("PCQuitList.selectedIndex") != 0:
        ctx.tap_key(instance, UP_KEY)
        ctx.wait_for("Main Menu is selected", lambda: value("PCQuitList.selectedIndex") == 0, 5)
    ctx.tap_key(instance, ACTIVATE_KEY)
    ctx.wait_for("the quit confirmation opens", lambda: value("iCurrentState") == 9, 5)
    move_quit_cursor(ctx, instance, (700, 560))
    ctx.click(instance)
    ctx.wait_for("the game returns to the main menu", lambda: ctx.game_state(instance).get("main_menu"), 30)

def guest_quits(ctx):
    """A guest uses System > Quit > Main Menu, leaves its host running, and joins again."""
    quit_to_menu(ctx, "client")
    ctx.wait_for("the host removes the guest", lambda: not ctx.session_players(""), 15)
    if not ctx.game_state("").get("hosting") or ctx.game_state("client").get("online"):
        raise ctx.failure("Quit did not leave the guest offline and the host hosting")
    ctx.joins_with_world("joins after quitting")


def guest_takes_extra_stack(ctx):
    """A native chest-menu take retains the exact tempered, enchanted, named stack."""
    chest = SMALL_CHEST
    swords, held, carried = ctx.heirloom_start()
    stored = ctx.heirlooms("", chest)
    try:
        ctx.player_command("", {"cmd": "give_item", **HEIRLOOM})
        ctx.player_command("", {"cmd": "store", "item": IRON_SWORD, "container": chest})
        ctx.wait_for("the guest sees the stored heirloom", lambda: ctx.heirlooms("client", chest) == stored + 1, 10)
        ctx.place_before("client", chest, 110)
        ctx.activate_on("client", chest)
        ctx.wait_for("the chest's item list takes input",
                    lambda: ctx.menu_var("client", "ContainerMenu", ITEM_LISTS + ".currentState") == 2, 5)
        ctx.select_entry("client", "ContainerMenu", ITEM_LISTS + ".ItemsList", HEIRLOOM["name"])
        ctx.tap_key("client", ACTIVATE_KEY)
        ctx.wait_for("the guest receives the exact stack",
                    lambda: ctx.heirlooms("client") == carried["client"] + 1 and ctx.heirlooms("", chest) == stored, 10)
        ctx.wait_for("the host's copy carries the exact stack",
                    lambda: ctx.heirlooms("", ctx.client_on_host()) == carried["client"] + 1, 10)
    finally:
        if "ContainerMenu" in ctx.menus("client"):
            ctx.tap_key("client", TAB_KEY)
            ctx.wait_for("the container menu closes", lambda: "ContainerMenu" not in ctx.menus("client"), 5)
        extra = ctx.heirlooms("", chest) - stored
        if extra > 0:
            ctx.console_on("", f"{chest:X}.removeitem {IRON_SWORD:X} {extra}")
        ctx.put_back_heirlooms(swords, held, carried)


def host_cannot_loot_guest(ctx):
    """Players can't loot each other: the guest dies, the host activates its body and no loot menu opens (it once
    crashed the host taking the body's clothes, the 2026-10-31 playtest C1). The guest keeps its items.
    The duo's guest is unnamed and Skyrim activates nothing nameless (ActivateRef 19796), so it names its character in
    the race menu first, as a new player does. The client's game then starts again as the duo's."""
    _game = ctx.game('client')
    load_order = ctx.load_order_file(_game=_game).read_bytes()
    try:
        ctx.console_on("client", "showracemenu")
        ctx.wait_for("[client] the race menu opens", lambda: ctx.race_panel("_SubList2.selectedIndex") is not None, 30, _game=_game)
        ctx.finishes_race_menu("names the character", "Fallen")
        ctx.wait_for("[client] plays on, the race menu closed",
                     lambda: RACE_MENU not in ctx.menus("client") and ctx.takes_input("client"), 30, _game=_game)
        ctx.wait_for("[host] its copy of the guest carries the name",
                     lambda: (c := ctx.player_copy("")) and ctx.actor_snapshot("", c).get("identity", {}).get("name") == "Fallen", 30)
        ctx.give_sword("client")
        carried = ctx.item_count("client", 0x14, IRON_SWORD)
        # Keep HostDeath's 10 s recovery timer held while the ragdoll settles and the host tests activation.
        holder = ctx.hold_respawn(standing="")
        try:
            ctx.console_on("client", "player.kill")
            # Its body can be activated once dead, not while dying (ACTOR_LIFE_STATE 2).
            ctx.wait_for("[host] its copy of the guest is dead, not dying",
                         lambda: (c := ctx.player_copy("")) and
                         ctx.actor_snapshot("", c).get("mod", {}).get("runtime", {}).get("life_state") == 2, 10)
            copy = ctx.player_copy("")
            # A body in its ragdoll can't be activated yet (TESNPC::Activate 24715): a player waits for it to settle.
            ctx.wait_for("[host] the guest's body comes to rest",
                         lambda: (bodies := ctx.ragdoll_of("", copy)) and not any(b["awake"] for b in bodies), 9.5)
            ctx.place_before("", copy, 100)
            _, since = ctx.engine_events("")
            ctx.activate_on("", copy)
            ctx.wait_for("[host] the player activates the guest's body",
                         lambda: any(e.get("kind") == "activate" and e.get("object") == copy
                                     for e in ctx.engine_events("", since)[0]), 5)
            frame = ctx.game_frame("")
            def stays_closed():
                if "ContainerMenu" in ctx.menus(""):
                    raise ctx.failure("[host] the guest's body opened as loot")
                return ctx.game_frame("") > frame + 60
            ctx.wait_for("[host] no loot menu opens", stays_closed, 10)
            if ctx.item_count("client", 0x14, IRON_SWORD) != carried:
                raise ctx.failure("[client] the guest's items changed")
        finally:
            ctx.console_on("", f"{holder:X}.disable")
            ctx.console_on("", f"{holder:X}.markfordelete")
            ctx.console_on("", "player.stopcombat")
        ctx.wait_for("[client] the guest respawns beside the host", lambda: not ctx.death_state("client").get("down"), 30)
    finally:  # the duo's character again, in QASmoke, joined
        if "ContainerMenu" in ctx.menus(""):
            ctx.tap_key("", TAB_KEY)
        ctx.restart_client(load_order, dropped=bool(ctx.game_state("client").get("online")))
        ctx.rejoin_client()


def knowledge(ctx, form):
    return ctx.player_command("host", {"cmd": "knowledge", "form": form})


def learn_ingredient(ctx):
    """Eat an ingredient whose first effect the player has not learned yet."""
    for form in (BLUE_MOUNTAIN_FLOWER, WHEAT, 0x727E0, 0x59B86):
        before = knowledge(ctx, form)
        if not before["effects"] & 1:
            break
    else:
        raise ctx.failure("The fixture needs an ingredient with an unknown first effect")
    ctx.player_command("host", {"cmd": "give_item", "item": form, "count": 1})
    ctx.open_inventory("host", "$Ingredients")
    ctx.select_entry("host", "InventoryMenu", ITEM_LISTS + ".ItemsList", before["name"])
    ctx.tap_key("host", ACTIVATE_KEY)

    def discovered():
        effects = knowledge(ctx, form)["effects"]
        return effects if effects & 1 else None

    eaten = ctx.wait_for("eating teaches the first ingredient effect", discovered, 10)
    ctx.tap_key("host", TAB_KEY)
    ctx.wait_for("Inventory closes", lambda: "InventoryMenu" not in ctx.menus("host"), 5)
    learned = knowledge(ctx, form)["effects"]
    required = before["effects"] | eaten
    if learned & required != required:
        raise ctx.failure(f"Ingredient {form:X} lost effects on closing Inventory, expected {required:#x}, got {learned:#x}")
    return form, learned


def knowledge_slot(ctx):
    if WINDOWS:
        raise ctx.failure("The host knowledge controls need isolated Proton saves. Windows shares Documents.")
    return solo_save.console_slot(ctx, "host").stem


def ingredient_host_control(ctx):
    """The same native ingredient knowledge survives the host's own save/load."""
    name = knowledge_slot(ctx)
    form, learned = learn_ingredient(ctx)
    for when, row in reload_host_save(ctx, form, name):
        if row["effects"] & learned != learned:
            raise ctx.failure(f"Host ingredient {form:X} lost effects {when}, {learned:#x} -> {row['effects']:#x}")


def learn_enchantment(ctx):
    form = FIRE_DAMAGE_ENCHANTMENT
    before = knowledge(ctx, form)
    if before["known"] is not False:
        raise ctx.failure("The fixture needs an unknown Fire Damage enchantment")
    ctx.player_command("host", {"cmd": "give_item", "item": IRON_SWORD, "count": 1,
                                "enchantment": form, "enchant_charge": 1000, "name": "V1 Fire Sword"})
    ctx.place_before("host", 0x101971, 110)
    ctx.activate_on("host", 0x101971)
    ctx.wait_for("the enchanter opens", lambda: "Crafting Menu" in ctx.menus("host"), 10)
    root = "_root.Menu.InventoryLists"
    ctx.wait_for("the enchanting categories take input",
                lambda: ctx.menu_var("host", "Crafting Menu", root + ".currentState") == 1, 10)
    ctx.select_entry("host", "Crafting Menu", root + ".CategoriesList", "$Disenchant")
    ctx.tap_key("host", MENU_RIGHT_KEY)
    ctx.wait_for("the disenchantment items take input",
                lambda: ctx.menu_var("host", "Crafting Menu", root + ".currentState") == 2, 5)
    ctx.select_entry("host", "Crafting Menu", root + ".ItemsList", "V1 Fire Sword")
    ctx.tap_key("host", ACTIVATE_KEY)
    ctx.wait_for("the disenchantment confirmation opens", lambda: "MessageBoxMenu" in ctx.menus("host"), 5)
    ctx.presses_box_button("host", 0)

    def learned():
        row = knowledge(ctx, form)
        return row["form"] == before["form"] and row["known"] is True

    ctx.wait_for("disenchanting teaches Fire Damage", learned, 10)
    ctx.wait_for("the learned-enchantment notice opens",
                lambda: "MessageBoxMenu" in ctx.menus("host") and
                "You learned" in (ctx.menu_var("host", "MessageBoxMenu", "_root.MessageMenu.MessageText.text") or ""), 5)
    ctx.presses_box_button("host", 0)
    ctx.wait_for("the learned-enchantment notice closes", lambda: "MessageBoxMenu" not in ctx.menus("host"), 5)
    ctx.tap_key("host", TAB_KEY)
    ctx.wait_for("the enchanter closes", lambda: "Crafting Menu" not in ctx.menus("host"), 10)
    ctx.wait_for("the player leaves the enchanter", lambda: ctx.sit_state("host", 0x14) == 0, 10)
    if not learned():
        raise ctx.failure("Host lost the learned base enchantment on closing the enchanter")
    return form, before["form"]


def enchantment_host_control(ctx):
    """The host learns by disenchanting and retains that knowledge across its own save/load."""
    name = knowledge_slot(ctx)
    form, base = learn_enchantment(ctx)
    for when, row in reload_host_save(ctx, form, name):
        if row["form"] != base or row["known"] is not True:
            raise ctx.failure(f"Expected the host to know Fire Damage {base:X} {when}, got {row}")


def reload_host_save(ctx, form, name):
    """Observe the fresh process before hosting as well as after the guest returns."""
    with ExitStack() as files:
        # Check isolation and the unused name again immediately before the write.
        solo_save.console_save(ctx, files, "host", name)
        if ctx.game_state("client").get("online"):
            ctx.disconnect_client()
        if not ctx.stop_game(_game=ctx.host):
            raise ctx.failure("Could not stop the host for the knowledge check")
        ctx.launch(argparse.Namespace(cell=None, save=name, boot_timeout=BOOT_TIMEOUT, world_timeout=WORLD_TIMEOUT),
                   ctx.new_run_dir("knowledge-host-control"), _game=ctx.host)
        loaded = knowledge(ctx, form)
        ctx.start_session("", _game=ctx.host)
        ctx.joins_with_world("rejoins the host's saved control world")
        return ("on load", loaded), ("after rejoin", knowledge(ctx, form))


def save_does_not_update_frozen_world(ctx):
    """Saving drains a frozen VM: that drain must not run the full co-op world update."""
    before = ctx.player_command("", {"cmd": "memory_sites"})["updates"]
    save = ctx.save_game("", "SkyrimCoopUpdateFreeze")
    ctx.wait_for("the host save and co-save are written", ctx.saves_written(save), 30)
    after = ctx.player_command("", {"cmd": "memory_sites"})["updates"]
    if after["total"] <= before["total"]:
        raise ctx.failure("no between-frame session pump observed across the save")
    if after["vm_missing"] != before["vm_missing"]:
        raise ctx.failure("the VM was unavailable during the save measurement")
    if after["frozen"] != before["frozen"]:
        raise ctx.failure(f"the save ran {after['frozen'] - before['frozen']} full world updates while the VM was frozen")
    if after["update_overlaps"] != before["update_overlaps"]:
        raise ctx.failure("full co-op world updates overlapped during the save")

def plays_on(ctx, after, seconds=60):
    """The party plays on after a load: a wolf, spawned where the host stands, fights the guest's character on the
    host's game while every ~10 s both games must still be advancing (no freeze; a crash fails any wait), with no
    lock-order report of ours; then the copies agree with their owners and the players kept their items."""
    items = {game: ctx.player_record(game)["items"] for game in ("", "client")}
    known = ctx.lock_order_reports()
    wolf = ctx.spawn_beside_host(WOLF)
    try:
        ctx.console_on("", f"{wolf:X}.startcombat {ctx.client_on_host():X}")
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            for game in ("", "client"):
                ctx.console_on(game, "player.restoreav health 10000")
            # Each round is 300 frames of both games (~5-10 s): a frozen game fails it.
            frames = {game: ctx.game_frame(game) for game in ("", "client")}
            ctx.wait_for(f"[both] keep playing after the {after}", lambda: all(ctx.game_frame(game) > frame + 300
                                                                            for game, frame in frames.items()), 20)
            ours = [f"{game}: {report}" for game, report, mine in ctx.new_lock_orders(known) if mine]
            if ours:
                raise ctx.failure(f"lock order after the {after} (our code on the stack): " + " | ".join(ours))
    finally:
        ctx.console_on("", f"{wolf:X}.kill")
        ctx.remove_host_npc(wolf)
    if problems := ctx.check_desync():
        raise ctx.failure(f"desync after the {after}: " + " | ".join(problems))
    for game, before in items.items():
        if ctx.player_record(game)["items"] != before:
            raise ctx.failure(f"[{game or 'host'}] its items changed while playing on after the {after}")

def goes_with_follower(ctx, cell, npc):
    """The party goes to the cell (the harness's coc, which takes no follower along) and the follower is put beside it."""
    ctx.both_go(cell)
    ctx.player_command("", {"cmd": "move_actor", "actor": npc, "position": ctx.my_position("client")})
    ctx.wait_for("the follower is beside the party", lambda: ctx.actor_place("", npc).get("cell") == ctx.player_cell(""), 15)

def door_autosave_loads(ctx, npc):
    """The party walks out of the inn with the follower: the host's game autosaves at the load door, and that
    autosave, loaded from the Load menu, restores the party outside."""
    guest_level = ctx.player_record("client")["level"]
    goes_with_follower(ctx, INN, npc)
    ctx.console_on("", "set gamehour to 12")
    before, guest_cell = ctx.save_files(""), ctx.player_cell("client")
    ctx.travel("", lambda: ctx.activate_on("", INN_DOOR_INSIDE), ctx.player_cell(""))
    ctx.follows("client", guest_cell)
    autosave = ctx.wait_for("the load door autosaves the host's game",
                           lambda: sorted(n for n in ctx.save_files("") - before if n.startswith("Autosave")), 30)[0]
    ctx.wait_for("the autosave and its co-save are written", ctx.saves_written(ctx.save_file("", autosave[:-4])), 15)
    outside = ctx.player_cell("")
    follower_still_follows(ctx, npc, "door, before the load")
    ctx.moves_past_save(guest_level)
    ctx.load_latest_from_menu("")
    ctx.party_restored(guest_level)
    if {ctx.player_cell(game) for game in ("", "client")} != {outside}:
        raise ctx.failure("the door's autosave did not restore the party outside the inn")
    follower_still_follows(ctx, npc, "door autosave, outside")

def follower_still_follows(ctx, npc, after, timeout=15):
    """The follower recruited before the loads is still the party's, following the guest's new copy. After a fight
    the engine's follower first ends combat (its line, then the package's target resolves again: ~10 s)."""
    log(f"=== gate: the follower after the {after}")
    ctx.wait_for("the follower is still in the follower slot, not waiting",
                lambda: ctx.follower_in_slot() == npc and ctx.actor_value("", npc, 95) == 0, 30)
    try:
        followers.follows(ctx, npc, lambda: ctx.player_copy(""), timeout)
        copy = ctx.player_copy("")
        ctx.wait_for("the follower is with its guest", lambda: ctx.actor_place("", npc).get("cell") ==
                    ctx.actor_place("", copy).get("cell"), 30)
    except TestFailure as failure:
        place, ai = ctx.actor_place("", npc), ctx.actor_state("", npc).get("ai", {})
        raise ctx.failure(f"{failure} (the follower in cell {place.get('cell')} at {place.get('position')}, "
                             f"AI {ai}; the guest's copy {ctx.player_copy('')} in cell "
                             f"{ctx.actor_place('', ctx.player_copy('')).get('cell')})") from None

def save_load_gate(ctx):
    """The reload-freeze gate (v1-playtest-todo.md): with a guest in and the follower it recruited, the host's game
    saves and loads each way a player does (quicksave and quickload, a save loaded from the Load menu, the load door's
    autosave, a named save loaded by name, a party wipe, then the host's load of its checkpoint), and after each the party plays on
    through a fight, checked every ~10 s, with the follower still following its guest."""
    with followers.recruited(ctx) as (npc, _, _):
        followers.follows(ctx, npc, lambda: ctx.player_copy(""))
        # The door last: the party ends outside the inn, and the fight after it is there.
        for how, load in (("quickload", lambda: ctx.host_loads_party(True)),
                          ("Load menu", lambda: ctx.host_loads_party(False, menu=True)),
                          ("named load", lambda: ctx.host_loads_party(False)),
                          ("party wipe", functools.partial(scenario_death_wipe_host_loads, ctx)),
                          ("door autosave", lambda: door_autosave_loads(ctx, npc))):
            log(f"=== gate: {how}")
            load()
            follower_still_follows(ctx, npc, how)
            plays_on(ctx, how)
            follower_still_follows(ctx, npc, f"{how} and its fight", 30)
