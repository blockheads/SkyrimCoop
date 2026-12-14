"""Native quit, inventory, death and save controls from the first playtest."""
import argparse
import time
from contextlib import ExitStack

from . import followers, solo_save
from .combat import scenario_death_wipe_host_loads
from ..actions.dialogue import frame, input_state
from ..actions.interface import wait_menu
from ..actions.inventory import count_now, open_menus
from ..actions.magic import event, event_mark, reading, status
from ..actions.travel import starting_cell
from ..checks import Missing, death, join, v1 as rules
from ..checks.actors import guest_copy
from ..checks.dialogue import expect, input_problems
from ..checks.followers import same_cell
from ..checks.inventory import counts, equals
from ..checks.session import differences, field
from ..common import (
    BOOT_TIMEOUT,
    WORLD_TIMEOUT,
    ACTIVATE_KEY,
    BLUE_MOUNTAIN_FLOWER,
    DOWN_KEY,
    ESCAPE_KEY,
    FIRE_DAMAGE_ENCHANTMENT,
    HEIRLOOM,
    INN,
    INN_DOOR_INSIDE,
    IRON_SWORD,
    ITEM_LISTS,
    JOURNAL_ROOT,
    JOURNAL_SYSTEM,
    MENU_RIGHT_KEY,
    SMALL_CHEST,
    TAB_KEY,
    UP_KEY,
    WHEAT,
    WOLF,
    WINDOWS,
    WINDOW_SIZE,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from ..observations import check_lock_orders
from ..utilities import log


def guest_quits(ctx):
    """Quit through System, leave the host running and join again."""
    quit_to_menu(ctx, "client")

    def roster():
        host = ctx.game_state("")
        return dict(players=host.get("players"), hosting=host.get("hosting"),
                    guest_online=ctx.game_state("client").get("online"))

    left = until(ctx, "the host removes the guest", roster, lambda row: differences(row, dict(players=[])), 15)
    check(ctx, "the guest is offline and the host keeps hosting", left,
          lambda row: differences(row, dict(hosting=True, guest_online=False)))
    ctx.joins_with_world("joins after quitting")


def move_quit_cursor(ctx, instance, point):
    width, height = WINDOW_SIZE if WINDOWS else (1280, 720)
    ctx.move_cursor(instance, (round(point[0] * width / 1280), round(point[1] * height / 720)))


def open_quit_panel(ctx, instance):
    def value(path):
        return ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + path)

    ctx.tap_key(instance, ESCAPE_KEY)
    wait_menu(ctx, instance, "Journal Menu", True, 5)
    move_quit_cursor(ctx, instance, (910, 100))
    ctx.click(instance)
    until(ctx, "the system tab opens", lambda: ctx.menu_var(instance, "Journal Menu", JOURNAL_ROOT + ".iCurrentTab"),
          lambda tab: expect("journal tab", tab, 2), 5)
    move_quit_cursor(ctx, instance, (700, 300))
    selected = value("CategoryList.selectedIndex")
    for _ in range(12):
        if not join.index(selected):
            raise Inconclusive(f"unreadable Journal category {selected}")
        text = value(f"CategoryList.entryList.{int(selected)}.text")
        if not isinstance(text, str):
            raise Inconclusive(f"unreadable Journal category label at {selected}")
        if text == "$QUIT":
            break
        ctx.tap_key(instance, DOWN_KEY)
        selected = until(ctx, "the category highlight moves", lambda: value("CategoryList.selectedIndex"),
                         lambda now: join.highlight_problems(now, selected), 5)
    else:
        raise ctx.failure("Quit is absent from the system menu")
    ctx.tap_key(instance, ACTIVATE_KEY)
    until(ctx, "the quit list opens", lambda: value("iCurrentState"), lambda page: expect("page", page, 8), 5)


def quit_to_menu(ctx, instance):
    def selection():
        return ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + "PCQuitList.selectedIndex")

    open_quit_panel(ctx, instance)
    move_quit_cursor(ctx, instance, (700, 150))
    selected = selection()
    if not join.index(selected):
        raise Inconclusive(f"unreadable Quit selection {selected}")
    if selected != 0:
        ctx.tap_key(instance, UP_KEY)
        until(ctx, "Main Menu is selected", selection, lambda index: expect("Quit selection", index, 0), 5)
    ctx.tap_key(instance, ACTIVATE_KEY)
    until(ctx, "the quit confirmation opens",
          lambda: ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + "iCurrentState"),
          lambda page: expect("page", page, 9), 5)
    move_quit_cursor(ctx, instance, (700, 560))
    ctx.click(instance)
    until(ctx, "the game returns to the main menu", lambda: ctx.game_state(instance).get("main_menu"),
          lambda shown: equals(shown, True, "main menu"), 30)


def guest_takes_extra_stack(ctx):
    """Take a tempered, enchanted, named sword through the guest's chest menu."""
    chest = SMALL_CHEST
    swords, held, carried = ctx.heirloom_start()
    stored = ctx.heirlooms("", chest)
    try:
        ctx.player_command("", {"cmd": "give_item", **HEIRLOOM})
        ctx.player_command("", {"cmd": "store", "item": IRON_SWORD, "container": chest})
        until(ctx, "the guest sees the stored heirloom", lambda: ctx.heirlooms("client", chest),
              lambda n: equals(n, stored + 1, "guest chest"), 10)
        take_heirloom(ctx, chest)
        expected = carried["client"] + 1
        until(ctx, "the guest receives the exact stack",
              lambda: dict(guest=ctx.heirlooms("client"), chest=ctx.heirlooms("", chest)),
              lambda row: counts(row, dict(guest=expected, chest=stored)), 10)
        until(ctx, "the host's copy carries the exact stack", lambda: copied_heirlooms(ctx),
              lambda row: rules.copy_has(row, heirlooms=expected), 10)
    finally:
        with cleanup(ctx):
            if "ContainerMenu" in ctx.menus("client", required=True):
                ctx.tap_key("client", TAB_KEY)
                wait_menu(ctx, "client", "ContainerMenu", False, 5)
        with cleanup(ctx):
            extra = ctx.heirlooms("", chest) - stored
            if extra > 0:
                ctx.console_on("", f"{chest:X}.removeitem {IRON_SWORD:X} {extra}")
        with cleanup(ctx):
            ctx.put_back_heirlooms(swords, held, carried)


def take_heirloom(ctx, chest):
    ctx.place_before("client", chest, 110)
    ctx.activate_on("client", chest)
    until(ctx, "the chest's item list takes input",
          lambda: ctx.menu_var("client", "ContainerMenu", ITEM_LISTS + ".currentState"),
          lambda state: expect("ContainerMenu state", state, 2), 5)
    ctx.select_entry("client", "ContainerMenu", ITEM_LISTS + ".ItemsList", HEIRLOOM["name"])
    ctx.tap_key("client", ACTIVATE_KEY)


def copied_heirlooms(ctx):
    actors = field(status(ctx, ""), "actors", dict)
    copy = ctx.other_player(actors)
    return dict(copy=copy or 0, heirlooms=ctx.heirlooms("", copy) if copy else None)


def host_cannot_loot_guest(ctx):
    """Activate the named guest's body and watch for loot until more than 60 frames have passed."""
    load_order = ctx.load_order_file(_game=ctx.game("client")).read_bytes()
    try:
        name_guest(ctx)
        ctx.give_sword("client")
        carried = count_now(ctx, "client", 0x14, IRON_SWORD)
        if carried <= 0:
            raise Inconclusive("guest has no iron sword to check after activation")
        # Combat holds the recovery timer while the ragdoll settles and the host tries to loot it.
        holder = ctx.hold_respawn(standing="")
        try:
            copy = down_guest(ctx)
            activate_body(ctx, copy)
            check(ctx, "the guest keeps its swords", ctx.item_count("client", 0x14, IRON_SWORD),
                  lambda n: equals(n, carried, "guest iron swords"))
        finally:
            for command in (f"{holder:X}.disable", f"{holder:X}.markfordelete", "player.stopcombat"):
                with cleanup(ctx):
                    ctx.console_on("", command)
        until(ctx, "[guest] respawns beside the host", lambda: ctx.death_state("client").get("down"),
              lambda down: equals(down, False, "down"), 30)
    finally:
        with cleanup(ctx):
            if "ContainerMenu" in ctx.menus("", required=True):
                ctx.tap_key("", TAB_KEY)
        with cleanup(ctx):
            ctx.restart_client(load_order, dropped=bool(ctx.game_state("client").get("online")))
            ctx.rejoin_client()


def guest_on_host(ctx):
    copy, actor = guest_copy(status(ctx, "").get("world"))
    return dict(copy=copy, name=(actor.get("identity") or {}).get("name"),
                life_state=((actor.get("mod") or {}).get("runtime") or {}).get("life_state"))


def name_guest(ctx):
    # ActivateRef 19796 ignores a nameless character.
    ctx.console_on("client", "showracemenu")
    until(ctx, "[guest] the race menu opens", lambda: ctx.race_panel("_SubList2.selectedIndex"),
          lambda index: [] if type(index) in (int, float) else [f"slider selection {index}"], 30, setup=True)
    ctx.finishes_race_menu("names the character", "Fallen")
    until(ctx, "[guest] plays on with the race menu closed", lambda: input_state(ctx, "client"),
          input_problems, 30, setup=True)
    until(ctx, "[host] its copy of the guest carries the name", lambda: guest_on_host(ctx),
          lambda row: rules.copy_has(row, name="Fallen"), 30)


def down_guest(ctx):
    ctx.console_on("client", "player.kill")
    # TESNPC::Activate 24715 needs a dead actor whose ragdoll has settled.
    dead = until(ctx, "[host] the guest's body is dead, past dying", lambda: guest_on_host(ctx),
                 lambda row: rules.copy_has(row, life_state=2), 10)
    copy = dead["copy"]
    until(ctx, "[host] the guest's body comes to rest",
          lambda: {"host": [body.get("awake") for body in ctx.ragdoll_of("", copy)]}, death.asleep, 9.5)
    return copy


def activate_body(ctx, copy):
    ctx.place_before("", copy, 100)
    since = event_mark(ctx, "")
    ctx.activate_on("", copy)
    event(ctx, "", since, "[host] the player activates the guest's body", "activate", object=copy)

    def watch(start):
        seen = status(ctx, "")
        row = dict(start=start, frame=(seen.get("frames") or {}).get("frames"), menus=seen.get("menus"))
        if isinstance(row["menus"], list) and "ContainerMenu" in row["menus"]:
            check(ctx, "[host] no loot menu opens", row, rules.no_loot)
        return row

    first = watch(None)
    if type(first["frame"]) is not int or not isinstance(first["menus"], list):
        raise Inconclusive("missing host frame or menus at body activation")
    until(ctx, "[host] no loot menu opens", lambda: watch(first["frame"]), rules.no_loot, 10)


# hand-written: both host knowledge controls use the same isolated save, restart and guest return.
def host_knowledge_after_restart(ctx):
    """Eat an ingredient and disenchant a sword, then follow both discoveries through a fresh load and rejoin."""
    name = knowledge_slot(ctx)
    before = check(ctx, "the fixture needs unknown Fire Damage", knowledge(ctx, FIRE_DAMAGE_ENCHANTMENT),
                   lambda row: differences(row, dict(known=False)), setup=True)
    base = before.get("form")
    if type(base) is not int or base <= 0:
        raise Inconclusive(f"unreadable base enchantment {base}")
    ingredient, learned = learn_ingredient(ctx)
    learn_enchantment(ctx, base)
    rows = reload_host_save(ctx, ingredient, name)
    check(ctx, f"host keeps ingredient {ingredient:X} effects {learned:#x} and Fire Damage {base:X}", rows,
          lambda data: rules.retained(data, learned, base))


def knowledge(ctx, form):
    return reading(ctx, "host", "knowledge", form=form)


def learn_ingredient(ctx):
    """Eat the first available ingredient with an unknown first effect."""
    for form in (BLUE_MOUNTAIN_FLOWER, WHEAT, 0x727E0, 0x59B86):
        before = knowledge(ctx, form)
        try:
            if not rules.effects(before) & 1:
                name = field(before, "name", str)
                break
        except Missing as error:
            raise Inconclusive(f"ingredient {form:X}: {error}") from error
    else:
        raise Inconclusive("the fixture needs an ingredient with an unknown first effect")
    if not name:
        raise Inconclusive(f"ingredient {form:X} has no selectable name")
    sample(ctx, f"ingredient {form:X} before eating", before)
    ctx.player_command("host", {"cmd": "give_item", "item": form, "count": 1})
    ctx.open_inventory("host", "$Ingredients")
    ctx.select_entry("host", "InventoryMenu", ITEM_LISTS + ".ItemsList", name)
    ctx.tap_key("host", ACTIVATE_KEY)
    eaten = until(ctx, "eating teaches the first ingredient effect", lambda: knowledge(ctx, form),
                  lambda row: rules.ingredient(row, 1), 10)
    ctx.tap_key("host", TAB_KEY)
    wait_menu(ctx, "host", "InventoryMenu", False, 5)
    required = before["effects"] | eaten["effects"]
    closed = check(ctx, f"ingredient {form:X} after closing Inventory", knowledge(ctx, form),
                   lambda row: rules.ingredient(row, required))
    return form, closed["effects"]


def learn_enchantment(ctx, base):
    form = FIRE_DAMAGE_ENCHANTMENT
    disenchant_sword(ctx, form)
    until(ctx, "disenchanting teaches Fire Damage", lambda: knowledge(ctx, form),
          lambda row: rules.fire_damage(row, base), 10)
    leave_enchanter(ctx)
    check(ctx, "host keeps Fire Damage after closing the enchanter", knowledge(ctx, form),
          lambda row: rules.fire_damage(row, base))


def disenchant_sword(ctx, form):
    ctx.player_command("host", {"cmd": "give_item", "item": IRON_SWORD, "count": 1,
                                "enchantment": form, "enchant_charge": 1000, "name": "V1 Fire Sword"})
    ctx.place_before("host", 0x101971, 110)
    ctx.activate_on("host", 0x101971)
    wait_menu(ctx, "host", "Crafting Menu", True, 10)
    root = "_root.Menu.InventoryLists"

    def page():
        return ctx.menu_var("host", "Crafting Menu", root + ".currentState")

    until(ctx, "the enchanting categories take input", page, lambda state: expect("category state", state, 1), 10)
    ctx.select_entry("host", "Crafting Menu", root + ".CategoriesList", "$Disenchant")
    ctx.tap_key("host", MENU_RIGHT_KEY)
    until(ctx, "the disenchantment items take input", page, lambda state: expect("item state", state, 2), 5)
    ctx.select_entry("host", "Crafting Menu", root + ".ItemsList", "V1 Fire Sword")
    ctx.tap_key("host", ACTIVATE_KEY)
    wait_menu(ctx, "host", "MessageBoxMenu", True, 5)
    ctx.presses_box_button("host", 0)


def leave_enchanter(ctx):
    def notice():
        menus = open_menus(ctx, "host")
        text = (ctx.menu_var("host", "MessageBoxMenu", "_root.MessageMenu.MessageText.text")
                if isinstance(menus, list) and "MessageBoxMenu" in menus else None)
        return dict(menus=menus, text=text)

    until(ctx, "the learned-enchantment notice opens", notice, rules.notice, 5)
    ctx.presses_box_button("host", 0)
    wait_menu(ctx, "host", "MessageBoxMenu", False, 5)
    ctx.tap_key("host", TAB_KEY)
    wait_menu(ctx, "host", "Crafting Menu", False, 10)
    until(ctx, "the player leaves the enchanter", lambda: ctx.sit_state("host", 0x14),
          lambda state: equals(state, 0, "sit state"), 10)


def knowledge_slot(ctx):
    if WINDOWS:
        raise Inconclusive("the host knowledge controls need isolated Proton saves. Windows shares Documents.")
    return solo_save.console_slot(ctx, "host").stem


def reload_host_save(ctx, ingredient, name):
    """Observe the fresh process before hosting as well as after the guest returns."""
    def read():
        rows = {}
        for kind, form in (("ingredient", ingredient), ("enchantment", FIRE_DAMAGE_ENCHANTMENT)):
            try:
                rows[kind] = knowledge(ctx, form)
            except Inconclusive as error:
                rows[kind] = dict(gap=str(error))
        return rows

    with ExitStack() as files:
        # Check isolation and the unused name again immediately before the write.
        solo_save.console_save(ctx, files, "host", name)
        online = ctx.game_state("client").get("online")
        if type(online) is not bool:
            raise Inconclusive("guest connection unavailable before host restart")
        if online:
            ctx.disconnect_client()
        if not ctx.stop_game(_game=ctx.host):
            raise Inconclusive("could not stop the host for the knowledge check")
        ctx.launch(argparse.Namespace(cell=None, save=name, boot_timeout=BOOT_TIMEOUT, world_timeout=WORLD_TIMEOUT),
                   ctx.new_run_dir("knowledge-host-control"), _game=ctx.host)
        loaded = read()
        ctx.start_session("", _game=ctx.host)
        ctx.joins_with_world("rejoins the host's saved control world")
        return {"on load": loaded, "after rejoin": read()}


def save_does_not_update_frozen_world(ctx):
    """A save drains the frozen VM without running a full world update."""
    def counters():
        reply = ctx.player_command("", {"cmd": "memory_sites"})
        return reply.get("updates") if isinstance(reply, dict) else None

    before = counters()
    if not isinstance(before, dict):
        raise Inconclusive("missing host update counters before saving")
    save = ctx.save_game("", "SkyrimCoopUpdateFreeze")
    ctx.wait_for("the host save and co-save are written", ctx.saves_written(save), 30)
    check(ctx, "world updates during the save", dict(before=before, after=counters()), rules.updates)


def save_load_gate(ctx):
    """Follow the guest through each kind of load, then play through a fight after each one."""
    with followers.recruited(ctx) as (npc, _, _):
        followers.follows(ctx, npc, "guest")
        # Last comes the load door, so the final fight takes place outside the inn.
        for how, load in (("quickload", lambda: ctx.host_loads_party(True)),
                          ("Load menu", lambda: ctx.host_loads_party(False, menu=True)),
                          ("named load", lambda: ctx.host_loads_party(False)),
                          ("party wipe", lambda: scenario_death_wipe_host_loads(ctx)),
                          ("door autosave", lambda: door_autosave_loads(ctx, npc))):
            log(f"=== gate: {how}")
            load()
            follower_still_follows(ctx, npc, how)
            plays_on(ctx, how)
            follower_still_follows(ctx, npc, f"{how} and its fight", 30)


def plays_on(ctx, after, seconds=60):
    """Keep both games advancing through combat, then compare actors and each player's belongings."""
    def bags():
        return {who: ctx.player_record(who).get("items") for who in ("host", "guest")}

    items = bags()
    known = ctx.lock_order_reports()
    wolf = ctx.spawn_beside_host(WOLF)
    try:
        ctx.console_on("", f"{wolf:X}.startcombat {ctx.client_on_host():X}")
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            for game in ("", "client"):
                ctx.console_on(game, "player.restoreav health 10000")
            before = dict(host=frame(ctx, ""), guest=frame(ctx, "client"))
            until(ctx, f"[both] keep playing after the {after}",
                  lambda: dict(before=before, now=dict(host=frame(ctx, ""), guest=frame(ctx, "client"))),
                  rules.progress, 20)
            orders = ctx.new_lock_orders(known)
            sample(ctx, f"new lock orders after the {after}", orders)
            check_lock_orders(ctx, orders)
    finally:
        with cleanup(ctx):
            ctx.console_on("", f"{wolf:X}.kill")
        with cleanup(ctx):
            ctx.remove_host_npc(wolf)
    if problems := ctx.check_desync():
        raise ctx.failure(f"desync after the {after}: " + " | ".join(problems))
    check(ctx, f"players kept their items after the {after}", dict(before=items, after=bags()), rules.inventory)


def door_autosave_loads(ctx, npc):
    """Take the inn's load door and reload its autosave through the Load menu."""
    guest_level = ctx.player_record("client").get("level")
    if type(guest_level) is not int:
        raise Inconclusive("missing guest level before the door autosave")
    goes_with_follower(ctx, INN, npc)
    ctx.console_on("", "set gamehour to 12")
    before, guest_cell = ctx.save_files(""), starting_cell(ctx, "client")
    ctx.travel("", lambda: ctx.activate_on("", INN_DOOR_INSIDE), starting_cell(ctx, ""))
    ctx.follows("client", guest_cell)
    saves = until(ctx, "the load door autosaves the host's game",
                  lambda: sorted(n for n in ctx.save_files("") - before if n.startswith("Autosave")),
                  lambda names: [] if names else ["no new autosave"], 30)
    ctx.wait_for("the autosave and its co-save are written", ctx.saves_written(ctx.save_file("", saves[0][:-4])), 15)
    outside = starting_cell(ctx, "")
    follower_still_follows(ctx, npc, "door, before the load")
    ctx.moves_past_save(guest_level)
    ctx.load_latest_from_menu("")
    ctx.party_restored(guest_level)
    check(ctx, "the door's autosave restores the party outside the inn",
          dict(host=ctx.player_cell(""), guest=ctx.player_cell("client")),
          lambda pair: differences(pair, dict(host=outside, guest=outside)))
    follower_still_follows(ctx, npc, "door autosave, outside")


def goes_with_follower(ctx, cell, npc):
    """The harness's coc leaves followers behind. Move this one beside the guest."""
    ctx.both_go(cell)
    ctx.player_command("", {"cmd": "move_actor", "actor": npc, "position": ctx.my_position("client")})

    def placed():
        actor = ctx.actor_place("", npc)
        return dict(absent=not actor, follower_cell=actor.get("cell"), player_cell=ctx.player_cell(""))

    until(ctx, "the follower is beside the party", placed, same_cell, 15, setup=True)


def follower_still_follows(ctx, npc, after, timeout=15):
    """The native package may take longer to resolve its target after combat."""
    log(f"=== gate: the follower after the {after}")
    until(ctx, "the follower is still in the follower slot, not waiting",
          lambda: dict(slot=followers.alias(ctx), wait=ctx.actor_value("", npc, 95)),
          lambda row: differences(row, dict(slot=npc, wait=0.0)), 30)
    followers.follows(ctx, npc, "guest", timeout)

    def locations():
        world = status(ctx, "").get("world")
        copy, _ = guest_copy(world)
        ai = (world.get(str(npc)) or {}).get("ai")
        return dict(copy=copy, ai=ai, follower=ctx.actor_place("", npc),
                    guest=ctx.actor_place("", copy) if copy else {})

    until(ctx, "the follower is with its guest", locations, rules.beside_guest, 30)
