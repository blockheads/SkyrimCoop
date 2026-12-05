"""End-to-end player journeys (docs/design/testing.md): long multi-system sessions for the duo beside the gate."""
import contextlib
import math
import time

from ..common import (
    ACTIVATE_KEY,
    FIREBOLT,
    GOLD,
    HOME_CELL,
    INN_DOOR_OUTSIDE,
    ITEM_LISTS,
    KHAJIIT_RACE,
    KOLBJORN_CELL,
    KOLBJORN_PLATE,
    LUTE_QUEST,
    MELEE_GAP,
    MENU_RIGHT_KEY,
    NEW_CHARACTER_NAME,
    POSITION_TOLERANCE,
    RIGHT_HAND,
    RIVER_CELL,
    SMALL_CHEST,
    SPEECH_SKILL,
    SPELL_GAP,
    SWEETROLL,
    TAB_KEY,
    WOLF,
)
from ..comparisons import distance, is_close, world_differences
from ..errors import TestFailure
from ..objects import GodMode
from ..utilities import log
from .crime import guard_arrest

BARTER_MENU = "BarterMenu"
BARTER_ROOT = "_root.Menu_mc."
BARTER_LISTS = BARTER_ROOT + "InventoryLists_mc."
BELETHOR_CELL = "WhiterunBelethorsGeneralGoods"
BELETHOR_REF = 0x1A672
STARTING_KIT = (0x3C9FE, 0x3CA00)


@contextlib.contextmanager
def _step(ctx, journey, name):
    """Tracks the current journey step and names it on any failure."""
    started = time.monotonic()
    ctx.CURRENT_STEP.update(description=f"{journey}/{name}", time=time.time())
    log(f"[{journey}] step {name}")
    try:
        yield
    except TestFailure as error:
        error.args = (f"[{journey}/{name}] {error}",)
        raise
    log(f"[{journey}] step {name} ok ({time.monotonic() - started:.1f} s)")


def _assert_same_character(ctx, copy, made, made_tints=None, base_sections=None):
    """Checks that guest's player and host's copy agree on identity, kit, spells, face, and optional base bytes."""
    after = ctx.player_snapshot("client").get("identity") or {}
    for what in ("name", "race", "female", "weight"):
        if after.get(what) != made[what]:
            raise ctx.failure(f"[client] its {what} in the host's world is {after.get(what)!r}, made {made[what]!r}")
    if made_tints is not None:
        now_tints = sorted(map(ctx.tint_key, ctx.player_record("client")["tints"]))
        expected_tints = sorted(map(ctx.tint_key, made_tints))
        if now_tints != expected_tints:
            lost = sorted(set(expected_tints) - set(now_tints))[:5]
            raise ctx.failure(f"[client] face tints differ: {len(now_tints)} vs {len(expected_tints)}; missing {lost}")
    if base_sections is not None:
        for flag, expected in base_sections.items():
            now = ctx.form_save("client", 0x14, base=True, flags=flag)["data"]
            if now != expected:
                raise ctx.failure(f"[client] base section {flag:#x} changed on arrival")
    seen = ((ctx.game("").read_status() or {}).get("actors") or {}).get(str(copy), {}).get("identity") or {}
    for what in ("name", "race", "female", "weight"):
        if seen.get(what) != made[what]:
            raise ctx.failure(f"[host] its copy of the client has {what} {seen.get(what)!r}, made {made[what]!r}")
    if differ := ctx.copy_base_differences(copy):
        raise ctx.failure(f"[host] copy base {copy:X} differs in sections {differ}")
    for item in STARTING_KIT:
        if ctx.item_count("client", 0x14, item) != 1:
            raise ctx.failure(f"[client] missing starting kit item {item:X}")
        ctx.wait_for(f"[host] the copy carries starting kit {item:X}",
                     lambda item=item: ctx.item_count("", copy, item) == 1, 15)
    for spell in (0x12FCD, 0x12FCC, 0xAA01D, 0xAA01E):
        if not ctx.has_spell("client", 0x14, spell) or not ctx.has_spell("", copy, spell):
            raise ctx.failure(f"starting spell {spell:X} missing on host or guest")
    ctx.waits_until_same(f"[host] its copy {copy:X} wears the created face", lambda: ctx.copy_face_differences(copy), 15)


def scenario_journey_first_session(ctx):
    """Journey 1: a new friend joins from the main menu, makes a character, arrives beside the host, picks up an
    item, leaves to the main menu, and rejoins as the kept character with its items."""
    journey = "journey-first-session"
    key = ctx.player_record("client")["key"]
    account = ctx.player_record("client")["account"]
    load_order = ctx.load_order_file(_game=ctx.game("client")).read_bytes()
    chest_before = ctx.container_items("", SMALL_CHEST)
    if ctx.container_items("client", SMALL_CHEST) != chest_before:
        raise ctx.failure(f"[{journey}] SMALL_CHEST differs before starting")

    try:
        with _step(ctx, journey, "leave-as-unknown-friend"):
            ctx.quit_to_main_menu("client")
            ctx.wait_for("[host] drops the leaving guest", lambda: not ctx.session_players(""), 15)
            ctx.wait_on("", "the guest's character leaves the host's game", lambda actors: ctx.other_player(actors) is None)
            if not ctx.game_state("").get("hosting") or ctx.game_state("client").get("online"):
                raise ctx.failure("quit did not leave the guest offline and the host hosting")
            # New to the host's save and to co-op: none of its characters kept there or here.
            ctx.player_command("", {"cmd": "forget_record", "account": account})
            ctx.player_command("client", {"cmd": "forget_record", "here": True})

        with _step(ctx, journey, "create-character-and-join"):
            ctx.player_command("client", {"cmd": "join_world", "port": ctx.session_port()})
            made, mine, made_tints = ctx.makes_new_character(KHAJIIT_RACE)
            ctx.wait_for("[client] naming automatically joins the host",
                         lambda: ctx.game_state("client").get("online") and not ctx.join_status("client").get("joining"), 240)
            ctx.wait_for("each game shows the other player", ctx.both_see_each_other, 60)
            key = ctx.player_record("client")["key"]  # the made character's id
            ctx.wait_for("[client] syncs weather and calendar on arrival", lambda: not ctx.world_sync_problems(), 30)
            copy = ctx.client_on_host()
            _assert_same_character(ctx, copy, made, made_tints=made_tints, base_sections=mine)
            gap = distance(ctx.my_position(""), ctx.my_position("client"))
            if gap > 300:
                raise ctx.failure(f"guest arrived {gap:.0f} units from host (expected <= 300)")
            ctx.party_panel_lists_the_other("after first join")
            ctx.wait_for("[host] keeps the new character",
                         lambda: (kept := ctx.kept_records("").get(key)) and kept["name"] == NEW_CHARACTER_NAME, 15)

        with _step(ctx, journey, "keep-new-item"):
            ctx.console_on("", f"{SMALL_CHEST:X}.additem {SWEETROLL:X} 1")
            ctx.wait_for("[client] chest holds the sweetroll", lambda: ctx.item_count("client", SMALL_CHEST, SWEETROLL) == 1, 5)
            ctx.place_before("client", SMALL_CHEST, 100)
            ctx.activate_on("client", SMALL_CHEST)
            ctx.wait_for("[client] container menu lists items",
                         lambda: ctx.menu_var("client", "ContainerMenu", ITEM_LISTS + ".currentState") == 2, 5)
            ctx.select_entry("client", "ContainerMenu", ITEM_LISTS + ".ItemsList", "Sweet Roll")
            ctx.tap_key("client", ACTIVATE_KEY)
            ctx.wait_for("[client] guest receives the sweetroll",
                         lambda: ctx.item_count("client", 0x14, SWEETROLL) == 1 and ctx.item_count("client", SMALL_CHEST, SWEETROLL) == 0, 5)
            ctx.tap_key("client", TAB_KEY)
            ctx.wait_for("[client] container menu closes", lambda: "ContainerMenu" not in ctx.menus("client"), 5)
            if "ContainerMenu" in ctx.menus(""):
                raise ctx.failure("[host] guest looting opened the host's container menu")
            copy = ctx.client_on_host()
            ctx.wait_for("[host] guest copy carries the sweetroll", lambda: ctx.item_count("", copy, SWEETROLL) == 1, 5)
            ctx.wait_for("[host] chest matches after take", lambda: ctx.container_items("", SMALL_CHEST) == chest_before, 5)
            ctx.wait_for("[host] kept record includes the sweetroll",
                         lambda: ctx.kept_records("").get(key, {}).get("items", {}).get(f"0:{SWEETROLL:X}") == 1, 15)

        with _step(ctx, journey, "leave-and-rejoin-kept"):
            left_at = ctx.my_position("client")
            ctx.quit_to_main_menu("client")
            ctx.wait_for("[host] drops the leaving guest", lambda: not ctx.session_players(""), 15)
            ctx.wait_on("", "the guest's character leaves the host's game", lambda actors: ctx.other_player(actors) is None)
            if not ctx.game_state("").get("hosting") or ctx.game_state("client").get("online"):
                raise ctx.failure("quit did not leave the guest offline and the host hosting")
            ctx.joins_with_world("rejoins as kept character")
            record = ctx.player_record("client")
            if record["key"] != key or record["name"] != NEW_CHARACTER_NAME:
                raise ctx.failure(f"[client] rejoined as {record}, expected {NEW_CHARACTER_NAME} under {key}")
            if ctx.item_count("client", 0x14, SWEETROLL) != 1:
                raise ctx.failure(f"[client] kept sweetroll lost on rejoin: {ctx.item_count('client', 0x14, SWEETROLL)}")
            copy = ctx.client_on_host()
            _assert_same_character(ctx, copy, made)
            ctx.wait_for("[host] rejoined copy carries the kept sweetroll", lambda: ctx.item_count("", copy, SWEETROLL) == 1, 10)
            if ctx.player_cell("client") != ctx.player_cell(""):
                raise ctx.failure("rejoined guest is not in the host's cell")
            gap = distance(ctx.my_position("client"), left_at)
            if gap > 300:
                raise ctx.failure(f"kept guest rejoined {gap:.0f} units from where she left (expected <= 300)")
            ctx.party_panel_lists_the_other("after rejoin")
            differences = {}
            def poses_agree():
                nonlocal differences
                differences = {form: fields["pose"] for form, fields in
                               world_differences(ctx.world_state(""), ctx.world_state("client")).items() if "pose" in fields}
                return not differences
            try:
                ctx.wait_for("[client] animated objects agree after rejoin", poses_agree, 10)
            except TestFailure as error:
                raise ctx.failure(f"{error}: {differences}") from None
    finally:
        if "ContainerMenu" in ctx.menus("client"):
            ctx.player_command("client", {"cmd": "menu", "name": "ContainerMenu", "show": False})
        if (extra := (ctx.item_count("", SMALL_CHEST, SWEETROLL) or 0) - chest_before.get(SWEETROLL, 0)) > 0:
            ctx.console_on("", f"{SMALL_CHEST:X}.removeitem {SWEETROLL:X} {extra}")
        if ctx.game_state("client").get("online"):
            ctx.disconnect_client()
            ctx.wait_for("[host] drops the guest before baseline restart", lambda: not ctx.game_state("").get("players"), 15)
        ctx.player_command("", {"cmd": "forget_record", "key": key})
        ctx.player_command("client", {"cmd": "forget_record", "key": key, "here": True})  # main-menu joins pick the newest
        ctx.restart_client(load_order, dropped=bool(ctx.game_state("").get("players")))
        ctx.rejoin_client()


def _fight_wolf_and_verify(ctx, attacker, weapon, held_items):
    """Spawns a wolf, fights it to death with `attacker` using `weapon` ('melee' or 'spell'), and checks kill credit + ragdoll."""
    npc, _, copy = ctx.spawn_host_npc(WOLF, restrained=True)
    try:
        for item, count in held_items.items():
            ctx.console_on("", f"{npc:08X}.additem {item:X} {count}")
            ctx.wait_for(f"[client] wolf copy carries {count} of {item:X}",
                         lambda item=item, count=count: ctx.item_count("client", copy, item) == count, 10)
        ctx.wait_for("[client] wolf copy has faded in",
                     lambda: ctx.actor_state("client", copy).get("mod", {}).get("fade_state") == 0, 10)
        target = copy if attacker else npc
        expected_killer = ctx.client_on_host() if attacker else 0x14
        dead = lambda: ctx.host_world(npc).get("state", {}).get("dead")
        front = math.degrees(ctx.actors_on("client")[str(copy)]["rotation"][2] if attacker
                             else ctx.host_world(npc)["placement"]["rotation"][2])
        with GodMode(ctx):
            if weapon == "spell":
                ctx.give_spell(attacker, FIREBOLT)
                ctx.place_before(attacker, target, SPELL_GAP, front)
            else:
                ctx.give_sword(attacker)
                ctx.place_before(attacker, target, MELEE_GAP, front)
            ctx.draw(attacker)
            in_kill_move = lambda: ctx.player_command("", {"cmd": "kill_move_check", "attacker": npc, "victim": npc})["in_kill_move"]
            for hit in range(1, 16):
                before = ctx.host_npc_health(npc)
                if weapon == "spell":
                    ctx.cast_spell(attacker, target, FIREBOLT)
                    ctx.hit_lands(npc, before, f"spell hit {hit}", 3)
                else:
                    ctx.attack(attacker)
                    ctx.wait_for(f"[host] melee hit {hit} lands or starts a kill move",
                                 lambda: (h := ctx.host_npc_health(npc)) is not None and h < before - 0.5 or in_kill_move(), 3)
                if dead() or in_kill_move():
                    break
            ctx.wait_for("[host] the wolf dies", dead, 8)
        killer = ctx.wait_for("[host] killer recorded", lambda: ctx.host_world(npc).get("ai", {}).get("killer"), 5)
        if killer != expected_killer:
            raise ctx.failure(f"host recorded killer {killer:08X}, expected {expected_killer:08X}")
        ctx.wait_on("client", "the wolf's copy dies too", lambda actors: actors.get(str(copy), {}).get("dead"), 5)
        rest = ctx.wait_for("[host] the wolf's body comes to rest",
                            ctx.comes_to_rest(lambda: ctx.host_world(npc)["placement"]["position"]), 10)
        ctx.wait_on("client", "the copy's body lies with it",
                    lambda actors: distance((actors.get(str(copy)) or {}).get("actual") or [1e9] * 3, rest) <= POSITION_TOLERANCE, 5)
        if weapon == "spell":
            ctx.wait_for(f"[{attacker or 'host'}] cast finishes",
                         lambda: (ctx.local_player(attacker).get("caster_states") or [0, 0])[RIGHT_HAND] == 0
                         and not ctx.graph_bools(attacker, "IsCastingRight")["IsCastingRight"], 5)
        else:
            ctx.wait_for(f"[{attacker or 'host'}] melee action finishes",
                         lambda: not any(ctx.graph_bools(attacker, "IsAttacking", "bIsSynced").values()), 5)
        ctx.sheathe(attacker)
        return npc, copy
    except BaseException:
        with contextlib.suppress(TestFailure):
            ctx.remove_host_npc(npc)
        raise


def scenario_journey_dungeon_trip(ctx):
    """Journey 2: the party fast travels, enters a load door, trips a pressure plate, fights with melee and magic
    (right kill credit), loots a corpse and a chest, and advances a quest stage on both games."""
    journey = "journey-dungeon-trip"
    chest_before = ctx.container_items("", SMALL_CHEST)
    gold_before = ctx.party_gold()
    held_rolls = {g: ctx.item_count(g, 0x14, SWEETROLL) or 0 for g in ("", "client")}
    guest_items_before = ctx.container_items("client", 0x14)
    host_items_before = ctx.container_items("", 0x14)
    had_firebolt = ctx.has_spell("client", 0x14, FIREBOLT)
    spawned = []
    holding_forward = False

    try:
        with _step(ctx, journey, "fast-travel"):
            ctx.both_go("river", RIVER_CELL)
            hour = lambda inst: ctx.game_state(inst).get("time", {}).get("hour")
            before_hour, client_before = hour(""), ctx.player_cell("client")
            ctx.travel("", lambda: ctx.console_on("", f"fasttravel {INN_DOOR_OUTSIDE:X}"), ctx.player_cell(""))
            passed = (hour("") - before_hour) % 24
            if passed < 0.5:
                raise ctx.failure(f"fast travel passed only {passed:.2f} h")
            ctx.follows("client", client_before)
            ctx.players_together("in Riverwood after fast travel")
            ctx.wait_for("[client] keeps host's hour after fast travel", lambda: is_close(hour("client"), hour(""), 0.1), 10)
            ctx.wait_for("[client] keeps host's calendar after fast travel", ctx.same_calendar, 10)

        with _step(ctx, journey, "load-door"):
            host_before = ctx.player_cell("")
            ctx.look_apart()
            ctx.travel("client", lambda: ctx.activate_on("client", INN_DOOR_OUTSIDE), ctx.player_cell("client"))
            ctx.follows("", host_before)
            ctx.players_together("inside the inn")
            ctx.same_view("inside the inn")

        with _step(ctx, journey, "trip-pressure-plate"):
            ctx.both_go(KOLBJORN_CELL)
            for name in ("", "client"):
                if ctx.plate_state(name) != "waiting":
                    raise ctx.failure(f"[{name or 'host'}] plate {KOLBJORN_PLATE:X} is '{ctx.plate_state(name)}', not waiting")
            ctx.place_before("client", KOLBJORN_PLATE, 150)
            ctx.press("client", "forward")
            holding_forward = True
            try:
                ctx.wait_for("[host] plate goes down under guest", lambda: ctx.plate_state("") == "intrigger", 10)
                ctx.wait_for("[host] plate rises again behind guest", lambda: ctx.plate_state("") == "waiting", 10)
            finally:
                ctx.release("client", "forward")
                holding_forward = False
            if ctx.plate_state("client") != "waiting":
                raise ctx.failure(f"[client] own plate ran locally: '{ctx.plate_state('client')}'")
            ctx.players_together("after the pressure plate")

        with _step(ctx, journey, "fight-melee-and-loot-corpse"):
            ctx.both_go(HOME_CELL)
            npc, copy = _fight_wolf_and_verify(ctx, "", "melee", {SWEETROLL: 2})
            spawned.append(npc)
            ctx.take_all("client", copy)
            if "ContainerMenu" in ctx.menus(""):
                raise ctx.failure("[host] guest looting corpse opened the host's container menu")
            ctx.wait_for("[client] guest carries the corpse's sweetrolls",
                         lambda: ctx.item_count("client", 0x14, SWEETROLL) == held_rolls["client"] + 2, 5)
            client_copy = ctx.client_on_host()
            ctx.wait_for("[host] guest copy carries the corpse's sweetrolls",
                         lambda: ctx.item_count("", client_copy, SWEETROLL) == held_rolls["client"] + 2, 5)
            ctx.wait_for("[host] corpse emptied on host", lambda: ctx.item_count("", npc, SWEETROLL) == 0, 5)
            if ctx.item_count("client", copy, SWEETROLL) != 0:
                raise ctx.failure("[client] corpse still holds sweetrolls after Take All")
            if (ctx.item_count("", 0x14, SWEETROLL) or 0) != held_rolls[""]:
                raise ctx.failure("[host] host inventory changed when guest looted corpse")
            ctx.remove_host_npc(npc)
            spawned.remove(npc)

        with _step(ctx, journey, "fight-spell-kill-credit"):
            npc, _ = _fight_wolf_and_verify(ctx, "client", "spell", {})
            spawned.append(npc)
            ctx.remove_host_npc(npc)
            spawned.remove(npc)

        with _step(ctx, journey, "loot-chest"):
            if ctx.container_items("client", SMALL_CHEST) != chest_before:
                raise ctx.failure("[client] SMALL_CHEST differed before chest loot")
            purse_before = ctx.party_gold()
            in_chest_gold = chest_before.get(GOLD, 0)
            ctx.console_on("", f"{SMALL_CHEST:X}.additem {SWEETROLL:X} 2")
            ctx.console_on("", f"{SMALL_CHEST:X}.additem f 50")
            ctx.wait_for("[client] chest shows sweetrolls and gold",
                         lambda: ctx.item_count("client", SMALL_CHEST, SWEETROLL) == 2
                         and ctx.item_count("client", SMALL_CHEST, GOLD) == in_chest_gold + 50, 5)
            ctx.take_all("client", SMALL_CHEST)
            if "ContainerMenu" in ctx.menus(""):
                raise ctx.failure("[host] guest looting chest opened host's menu")
            ctx.wait_for("[client] guest carries chest sweetrolls",
                         lambda: ctx.item_count("client", 0x14, SWEETROLL) == held_rolls["client"] + 4, 5)
            client_copy = ctx.client_on_host()
            ctx.wait_for("[host] guest copy carries chest sweetrolls",
                         lambda: ctx.item_count("", client_copy, SWEETROLL) == held_rolls["client"] + 4, 5)
            ctx.wait_for("[host] chest emptied on both games",
                         lambda: ctx.container_items("", SMALL_CHEST) == ctx.container_items("client", SMALL_CHEST)
                         and ctx.item_count("", SMALL_CHEST, SWEETROLL) == 0, 5)
            if (ctx.item_count("", 0x14, SWEETROLL) or 0) != held_rolls[""]:
                raise ctx.failure("[host] host inventory changed when guest looted chest")
            ctx.wait_party_gold("the shared purse received the chest gold once", purse_before + in_chest_gold + 50)

        with _step(ctx, journey, "quest-stage-sync"):
            ctx.console_on("", "resetquest BardsCollegeLute")
            ctx.client_quest_matches(LUTE_QUEST, "Finn's Lute reset")
            ctx.reset_quest_fragments()
            ctx.script_call("client", "Quest", "SetCurrentStageID", [15], on=LUTE_QUEST)
            ctx.wait_for("[host] stage 15 is done", lambda: 15 in ctx.quest_snapshot("", LUTE_QUEST)["done"], 5)
            ctx.client_quest_matches(LUTE_QUEST, "stage 15 is done")
            ctx.console_on("", "setstage BardsCollegeLute 20")
            ctx.wait_for("[host] stage 20 is done", lambda: 20 in ctx.quest_snapshot("", LUTE_QUEST)["done"], 5)
            ctx.client_quest_matches(LUTE_QUEST, "stage 20 is done")
            if ctx.synced_quest("client", LUTE_QUEST)["objectives"].get(20) != 1:
                raise ctx.failure("[client] objective 20 not shown")
            if not ctx.quest_fragments("", LUTE_QUEST):
                raise ctx.failure("[host] ran no fragment for stages 15/20")
            if ctx.quest_fragments("client", LUTE_QUEST):
                raise ctx.failure(f"[client] ran fragments locally: {ctx.quest_fragments('client', LUTE_QUEST)}")
    finally:
        if holding_forward:
            ctx.release("client", "forward")
        for g in ("", "client"):
            if "ContainerMenu" in ctx.menus(g):
                ctx.player_command(g, {"cmd": "menu", "name": "ContainerMenu", "show": False})
            state = ctx.player_snapshot(g).get("state") or {}
            if state.get("weapon_drawn"):
                with contextlib.suppress(TestFailure):
                    ctx.sheathe(g)
        if not had_firebolt and ctx.has_spell("client", 0x14, FIREBOLT):
            ctx.console_on("client", f"player.removespell {FIREBOLT:08X}")
        for g, before_items in (("client", guest_items_before), ("", host_items_before)):
            now_items = ctx.container_items(g, 0x14)
            for item in set(now_items) | set(before_items):
                if item == GOLD:
                    continue
                if diff := before_items.get(item, 0) - now_items.get(item, 0):
                    ctx.console_on(g, f"player.{'additem' if diff > 0 else 'removeitem'} {item:X} {abs(diff)}")
        for npc in list(spawned):
            ctx.console_on("", f"{npc:08X}.disable")
            ctx.console_on("", f"{npc:08X}.markfordelete")
        if ctx.player_cell("") != ctx.load_home("").get("cell"):
            ctx.both_go(HOME_CELL)
        now_chest = ctx.container_items("", SMALL_CHEST)
        for item in set(now_chest) | set(chest_before):
            if diff := chest_before.get(item, 0) - now_chest.get(item, 0):
                ctx.console_on("", f"{SMALL_CHEST:X}.{'additem' if diff > 0 else 'removeitem'} {item:X} {abs(diff)}")
        ctx.set_party_gold(gold_before, wait=False)
        ctx.console_on("", "resetquest BardsCollegeLute")
        with contextlib.suppress(TestFailure):
            ctx.client_quest_matches(LUTE_QUEST, "Finn's Lute reset in cleanup")


def scenario_journey_town_visit(ctx):
    """Journey 3: NPC dialogue, barter (the guest pays once, from its own gold), crime and fine, shared wait, then the host
    saves and loads and the party is still together with its characters and items."""
    journey = "journey-town-visit"
    golds_start = ctx.player_golds()
    guest_items_before = ctx.container_items("client", 0x14)
    host_items_before = ctx.container_items("", 0x14)
    save_names = []

    try:
        with _step(ctx, journey, "dialogue-and-barter"):
            ctx.both_go(BELETHOR_CELL)
            npc = BELETHOR_REF
            ctx.wait_for("[host] original Belethor is loaded",
                         lambda: ctx.actor_state("", npc).get("placement", {}).get("has_3d"), 15)
            ctx.wait_for("[host] Belethor has a session id",
                         lambda: ctx.host_npc_state(npc).get("session_id", -1) >= 0, 10)
            copy = ctx.copy_of("client", ctx.host_npc_state(npc)["session_id"])
            ctx.set_party_gold(max(*golds_start.values(), 10000))
            ctx.place_before("client", copy, 110)
            ctx.wait_for("[client] Belethor copy has faded in",
                         lambda: ctx.actor_state("client", copy).get("mod", {}).get("fade_state") == 0, 10)
            ctx.activate_on("client", copy)
            ctx.wait_for("[host] Belethor runs the party conversation", lambda: ctx.in_conversation("", npc), 10)
            ctx.wait_for("[client] Belethor dialogue opens on guest", lambda: ctx.talking_to("client", copy), 10)
            if ctx.dialogue("").get("menu"):
                raise ctx.failure("[host] guest activating Belethor opened host's dialogue menu")
            ctx.wait_for("[client] Belethor offers barter line",
                         lambda: any("sale" in o.get("text", "").lower() for o in ctx.dialogue("client").get("options", [])), 30)
            ctx.client_shows_hosts_list("at Belethor's shop")
            topic = next(o["topic"] for o in ctx.dialogue("client")["options"] if "sale" in o.get("text", "").lower())
            golds_before = ctx.player_golds()
            speech_before = {g: ctx.skill(g, SPEECH_SKILL) for g in ("", "client")}
            inv_before = ctx.container_items("client", 0x14)
            host_inv_before = ctx.container_items("", 0x14)

            ctx.pick_with_keys("client", topic)
            ctx.wait_for("[client] barter menu opens", lambda: BARTER_MENU in ctx.menus("client"), 15)
            if BARTER_MENU in ctx.menus(""):
                raise ctx.failure("[host] guest opening barter opened host's barter menu")
            ctx.wait_for("[client] barter categories take input",
                         lambda: ctx.menu_var("client", BARTER_MENU, BARTER_LISTS + "currentState") == 1, 10)
            ctx.tap_key("client", MENU_RIGHT_KEY)
            ctx.wait_for("[client] barter item list takes input",
                         lambda: ctx.menu_var("client", BARTER_MENU, BARTER_LISTS + "currentState") == 2, 10)
            ctx.wait_for("[client] selected item has a price",
                         lambda: (ctx.menu_var("client", BARTER_MENU, BARTER_ROOT + "ItemCard_mc.itemInfo.value") or 0) > 0, 10)
            ctx.tap_key("client", ACTIVATE_KEY)
            if ctx.menu_var("client", BARTER_MENU, BARTER_ROOT + "ItemCard_mc.QuantityMenu_mc._visible"):
                ctx.tap_key("client", 0x1C)
            ctx.wait_for("[client] guest Speech rises from purchase",
                         lambda: ctx.skill("client", SPEECH_SKILL) > speech_before["client"], 15)
            if ctx.skill("", SPEECH_SKILL) != speech_before[""]:
                raise ctx.failure("[host] host's Speech rose from the guest's barter")
            # A spend is its spender's own (inventory-changes.md, "Gold"): only the guest's gold pays.
            spent = ctx.wait_for("the guest's gold decreases on barter",
                                 lambda: (d := golds_before["client"] - ctx.player_golds()["client"]) > 0 and d, 10)
            paid = {"": golds_before[""], "client": golds_before["client"] - spent}
            ctx.wait_golds("only the guest paid, once", paid)

            inv_after = ctx.container_items("client", 0x14)
            gained = {item: cnt - inv_before.get(item, 0) for item, cnt in inv_after.items()
                      if item != GOLD and cnt > inv_before.get(item, 0)}
            if not gained:
                raise ctx.failure(f"[client] barter took {spent} gold but added no item to guest")
            for item in gained:
                if ctx.item_count("", 0x14, item) != host_inv_before.get(item, 0):
                    raise ctx.failure(f"[host] host player received guest's bought item {item:X}")
            client_copy = ctx.client_on_host()
            ctx.wait_for("[host] guest copy carries bought item",
                         lambda: all(ctx.item_count("", client_copy, item) == inv_after[item] for item in gained), 10)

            ctx.tap_key("client", TAB_KEY)
            ctx.wait_for("[client] barter menu closes", lambda: BARTER_MENU not in ctx.menus("client"), 5)
            ctx.wait_for("[client] returned dialogue accepts input", lambda: ctx.menu_takes_pick("client"), 15)
            ctx.close_dialogues()
            ctx.wait_golds("the guest's gold stayed at a single payment", paid)

        with _step(ctx, journey, "crime-and-fine"):
            ctx.both_go(HOME_CELL)
            guard_arrest(ctx, outcome="fine", offender="client")

        with _step(ctx, journey, "shared-wait"):
            ctx.shared_wait_roundtrip("client")

        with _step(ctx, journey, "host-save-and-load"):
            key = ctx.player_record("client")["key"]
            names = {inst: ctx.player_record(inst)["name"] for inst in ("", "client")}
            guest_level = ctx.player_record("client")["level"]
            ctx.console_on("", "set gamehour to 12")
            ctx.wait_for("[client] syncs to noon before save",
                         lambda: is_close(ctx.calendar("client").get("hour"), 12.0, 0.1), 10)
            ctx.console_on("client", f"player.additem {SWEETROLL:X} 3")
            saved_rolls = ctx.wait_for("[client] carries 3 sweetrolls before save",
                                       lambda: (c := ctx.item_count("client", 0x14, SWEETROLL)) and c >= 3 and c, 10)
            client_copy = ctx.client_on_host()
            ctx.wait_for("[host] guest copy carries sweetrolls before save",
                         lambda: ctx.item_count("", client_copy, SWEETROLL) == saved_rolls, 10)
            ctx.wait_for("[host] kept record carries sweetrolls before save",
                         lambda: ctx.kept_records("").get(key, {}).get("items", {}).get(f"0:{SWEETROLL:X}") == saved_rolls, 15)
            positions = {inst: ctx.player_rests(inst) for inst in ("", "client")}

            worlds = ctx.game("client").my_games / "SkyrimCoop" / "worlds"
            held = set(worlds.glob("*.world"))
            name = f"JourneyTown_{int(time.time())}"
            save_names.append(name)
            checkpoint = ctx.save_game("", name)
            ctx.wait_for("the chosen save and its co-save are written", ctx.saves_written(checkpoint), 15)
            ctx.wait_for("the guest holds the host's new save", lambda: set(worlds.glob("*.world")) - held, 30)

            ctx.moves_past_save(guest_level)
            ctx.console_on("client", f"player.additem {SWEETROLL:X} 2")
            ctx.wait_for("[client] gained post-save sweetrolls",
                         lambda: ctx.item_count("client", 0x14, SWEETROLL) == saved_rolls + 2, 10)

            timing = lambda: (ctx.join_status("client") or {}).get("timings")
            before = ctx.wait_for("[client] last join timings read", lambda: (t := timing()) is not None and (t,), 10)[0]
            newer = name + "_newer"
            save_names.append(newer)
            newer_path = ctx.save_game("", newer)
            ctx.wait_for("the newer save is written", ctx.saves_written(newer_path), 15)
            ctx.console_on("", f"load {name}")
            ctx.wait_for("[host] its load reaches the guest", lambda: (t := timing()) is not None and t != before, 30)
            ctx.wait_for("the guest loads the save from its store and rejoins",
                         lambda: (t := timing()) is not None and t != before and t.get("from_store") and t.get("outcome") == "joined", 120)
            if (done := timing() or {}).get("payload_bytes"):
                raise ctx.failure(f"the guest held the save, yet the load sent it again: {done}")
            ctx.party_restored(guest_level)
            for inst in ("", "client"):
                if ctx.player_record(inst)["name"] != names[inst]:
                    raise ctx.failure(f"[{inst or 'host'}] load restored another character")
                if distance(at := ctx.my_position(inst), positions[inst]) > 100:
                    raise ctx.failure(f"[{inst or 'host'}] did not return to saved place: {[round(v) for v in at]} vs {[round(v) for v in positions[inst]]}")
            if ctx.item_count("client", 0x14, SWEETROLL) != saved_rolls:
                raise ctx.failure(f"[client] sweetrolls after load {ctx.item_count('client', 0x14, SWEETROLL)}, expected {saved_rolls}")
            client_copy = ctx.client_on_host()
            ctx.wait_for("[host] guest copy carries saved sweetrolls after load",
                         lambda: ctx.item_count("", client_copy, SWEETROLL) == saved_rolls, 10)
    finally:
        for g in ("", "client"):
            if BARTER_MENU in ctx.menus(g):
                ctx.player_command(g, {"cmd": "menu", "name": BARTER_MENU, "show": False})
        if any(ctx.dialogue(g).get("speaker") for g in ("", "client")):
            with contextlib.suppress(TestFailure):
                ctx.close_dialogues()
        saves_dir = ctx.game("").my_games / "Saves"
        for sname in save_names:
            for suffix in (".ess", ".skse"):
                (saves_dir / (sname + suffix)).unlink(missing_ok=True)
        for g, before_items in (("client", guest_items_before), ("", host_items_before)):
            now_items = ctx.container_items(g, 0x14)
            for item in set(now_items) | set(before_items):
                if item == GOLD:
                    continue
                if diff := before_items.get(item, 0) - now_items.get(item, 0):
                    ctx.console_on(g, f"player.{'additem' if diff > 0 else 'removeitem'} {item:X} {abs(diff)}")
        ctx.set_golds(golds_start, wait=False)
        if ctx.player_cell("") != ctx.load_home("").get("cell"):
            ctx.both_go(HOME_CELL)
