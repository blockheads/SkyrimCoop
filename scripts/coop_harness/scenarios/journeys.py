"""Long player journeys across the seams between individual feature tests."""
import contextlib
import time

from ..actions import dialogue as talk
from ..actions.actors import spawn_session
from ..actions.combat import comes_to_rest, heading, npc_health, strike_wolf
from ..actions.interface import wait_menu
from ..actions.inventory import count_now, open_menus, wait_count
from ..actions.join import base_view, face_view
from ..actions.magic import reading, status
from ..actions.physics import place_before, player_position
from ..actions.session import host_alone
from ..actions.travel import forward, starting_cell, through_door
from ..actions.world import calendars
from ..checks import Missing, chest, combat, dialogue, inventory, join, menus, quests, travel, world
from ..checks.inventory import equals, menu_state
from ..checks.session import differences
from ..common import (
    ACTIVATE_KEY, FIREBOLT, GOLD, HOME_CELL, INN_DOOR_OUTSIDE, ITEM_LISTS, KOLBJORN_CELL, KOLBJORN_PLATE,
    LUTE_QUEST, MELEE_GAP, NEW_CHARACTER_NAME, POSITION_TOLERANCE, RIGHT_HAND, RIVER_CELL, SMALL_CHEST, SPELL_GAP,
    SWEETROLL, TAB_KEY, WOLF,
)
from ..errors import Inconclusive, TestFailure, cleanup
from ..evidence import check, until
from ..objects import GodMode
from ..utilities import log
from . import menus as shop
from .crime import guard_arrest
from .join import poses_end_as_hosts

BARTER_MENU = shop.BARTER
BARTER_ROOT = "_root.Menu_mc."
BARTER_LISTS = BARTER_ROOT + "InventoryLists_mc."
BELETHOR_CELL = "WhiterunBelethorsGeneralGoods"
BELETHOR_REF = 0x1A672
STARTING_KIT = (0x3C9FE, 0x3CA00)


def scenario_journey_first_session(ctx):
    """Create a guest, pick up a roll and rejoin with the same character and item."""
    journey = "journey-first-session"
    original = ctx.player_record("client")["key"]
    load_order = ctx.load_order_file(_game=ctx.game("client")).read_bytes()
    before = ctx.container_items("", SMALL_CHEST)
    check(ctx, "the starting chest agrees", dict(host=before, guest=ctx.container_items("client", SMALL_CHEST)),
          chest.agreement, setup=True)

    try:
        with _step(ctx, journey, "leave-to-main-menu"):
            _leave(ctx)
        with _step(ctx, journey, "create-character-and-join"):
            made, sections, tints = ctx.joins_creating("names a new character and joins")
            ctx.check_arrival_panels()
            record = ctx.player_record("client")
            key = record["key"]
            _assert_same_character(ctx, ctx.client_on_host(), made, tints, sections, record)
            _arrival(ctx, player_position(ctx, ""), "near the host")
            _kept(ctx, key, name=NEW_CHARACTER_NAME)
        with _step(ctx, journey, "keep-new-item"):
            _take_roll(ctx, key, before)
        with _step(ctx, journey, "leave-and-rejoin-kept"):
            left_at = player_position(ctx, "client")
            _leave(ctx)
            _rejoin(ctx, key, made, left_at)
    finally:
        with cleanup(ctx):
            _close_menu(ctx, "client", "ContainerMenu")
        with cleanup(ctx):
            extra = count_now(ctx, "", SMALL_CHEST, SWEETROLL) - before.get(SWEETROLL, 0)
            if extra > 0:
                ctx.console_on("", f"{SMALL_CHEST:X}.removeitem {SWEETROLL:X} {extra}")
        with cleanup(ctx):
            if ctx.game_state("client").get("online"):
                ctx.disconnect_client()
                host_alone(ctx, "[host] drops the guest before baseline restart", 15, hosting=False)
        with cleanup(ctx):
            ctx.restart_client(load_order, dropped=bool(ctx.game_state("").get("players")))
            ctx.joins_picking("returns as the original guest", "kept", key=original)


def scenario_journey_dungeon_trip(ctx):
    """Travel, cross the plate, fight with each player, loot and advance Finn's Lute."""
    journey = "journey-dungeon-trip"
    before = ctx.container_items("", SMALL_CHEST)
    gold = ctx.party_gold()
    rolls = {game: count_now(ctx, game, 0x14, SWEETROLL) for game in ("", "client")}
    bags = _bags(ctx)
    had_firebolt = ctx.has_spell("client", 0x14, FIREBOLT)
    spawned = []
    try:
        with _step(ctx, journey, "fast-travel"):
            _to_riverwood(ctx)
        with _step(ctx, journey, "load-door"):
            through_door(ctx, "client", "", INN_DOOR_OUTSIDE, "inside the inn", wait_fade=False)
        with _step(ctx, journey, "trip-pressure-plate"):
            _cross_plate(ctx)
        with _step(ctx, journey, "fight-melee-and-loot-corpse"):
            ctx.both_go(HOME_CELL)
            npc, copy = _fight_wolf_and_verify(ctx, "", "melee", {SWEETROLL: 2})
            spawned.append(npc)
            _loot_corpse(ctx, npc, copy, rolls)
            ctx.remove_host_npc(npc)
            spawned.remove(npc)
        with _step(ctx, journey, "fight-spell-kill-credit"):
            npc, _ = _fight_wolf_and_verify(ctx, "client", "spell", {})
            spawned.append(npc)
            ctx.remove_host_npc(npc)
            spawned.remove(npc)
        with _step(ctx, journey, "loot-chest"):
            _loot_chest(ctx, before, rolls)
        with _step(ctx, journey, "quest-stage-sync"):
            _advance_lute(ctx)
    finally:
        _reset_dungeon(ctx, before, gold, bags, had_firebolt, spawned)


def scenario_journey_town_visit(ctx):
    """Shop, pay a fine, wait together and load an earlier save from the guest's store."""
    journey = "journey-town-visit"
    golds = ctx.player_golds()
    bags = _bags(ctx)
    saved = []

    try:
        with _step(ctx, journey, "dialogue-and-barter"):
            _shop_at_belethors(ctx, golds)
        with _step(ctx, journey, "crime-and-fine"):
            ctx.both_go(HOME_CELL)
            guard_arrest(ctx, outcome="fine", offender="client")
        with _step(ctx, journey, "shared-wait"):
            ctx.shared_wait_roundtrip("client")
        with _step(ctx, journey, "host-save-and-load"):
            _save_and_load(ctx, saved)
    finally:
        for game in ("", "client"):
            with cleanup(ctx):
                _close_menu(ctx, game, BARTER_MENU)
        with cleanup(ctx):
            if any(ctx.dialogue(game).get("speaker") for game in ("", "client")):
                ctx.close_dialogues()
        for name in saved:
            for suffix in (".ess", ".skse"):
                with cleanup(ctx):
                    (ctx.game("").my_games / "Saves" / (name + suffix)).unlink(missing_ok=True)
        _restore_bags(ctx, bags)
        with cleanup(ctx):
            ctx.set_golds(golds, wait=False)
        with cleanup(ctx):
            _return_home(ctx)


@contextlib.contextmanager
def _step(ctx, journey, name):
    started = time.monotonic()
    ctx.CURRENT_STEP.update(description=f"{journey}/{name}", time=time.time())
    log(f"[{journey}] step {name}")
    try:
        yield
    except Missing as error:
        raise Inconclusive(f"[{journey}/{name}] {error}") from error
    except TestFailure as error:
        error.args = (f"[{journey}/{name}] {error}",)
        raise
    log(f"[{journey}] step {name} ok ({time.monotonic() - started:.1f} s)")


def _leave(ctx):
    ctx.quit_to_main_menu("client")
    host_alone(ctx, "[host] drops the leaving guest", 15, hosting=False)

    def remaining():
        actors = status(ctx, "").get("actors")
        if not isinstance(actors, dict):
            raise Missing("host actor list unavailable")
        return dict(copy=ctx.other_player(actors))

    until(ctx, "the guest's character leaves the host's game", remaining,
          lambda row: [] if row["copy"] is None else [f"guest copy {row['copy']:X} remains"], 15)
    check(ctx, "the host keeps hosting and the guest goes offline",
          dict(hosting=ctx.game_state("").get("hosting"), online=ctx.game_state("client").get("online")),
          lambda row: differences(row, dict(hosting=True, online=False)))


def _assert_same_character(ctx, copy, made, made_tints=None, base_sections=None, record=None):
    identity = {k: made[k] for k in ("name", "race", "female", "weight")}
    guest = ctx.player_snapshot("client").get("identity")
    now = {}
    if base_sections is not None:
        now = {flag: ctx.form_save("client", 0x14, base=True, flags=flag).get("data") for flag in base_sections}
    actor = _copy(ctx, "", copy)
    check(ctx, "the installed guest and host copy have the created identity", dict(guest=guest, host=actor.get("identity")),
          lambda pair: [p for who, seen in pair.items() for p in differences(seen, identity, f"{who} ")])
    if made_tints is not None:
        check(ctx, "guest kept the chosen face tints", dict(made=made_tints, now=record.get("tints")),
              lambda row: join.tint_problems(row["made"], row["now"]))
    if base_sections is not None:
        sections = {f"{flag:#x}": dict(own=data, copy=now[flag]) for flag, data in base_sections.items()}
        check(ctx, "guest kept the created base sections", sections, join.base_problems)
    check(ctx, f"host copy {copy:X} has the guest's base", base_view(ctx, copy, now), join.base_problems)

    for item in STARTING_KIT:
        check(ctx, f"guest carries starting kit {item:X}", ctx.item_count("client", 0x14, item),
              lambda n: equals(n, 1, "starting count"))
        wait_count(ctx, f"host copy carries starting kit {item:X}", "", copy, item, 1, 15)
    spells = {f"{who} {spell:X}": ctx.has_spell(game, actor, spell)
              for spell in (0x12FCD, 0x12FCC, 0xAA01D, 0xAA01E)
              for who, game, actor in (("guest", "client", 0x14), ("host", "", copy))}
    check(ctx, "starting spells in both games", spells, lambda row: differences(row, dict.fromkeys(row, True)))
    until(ctx, f"[host] copy {copy:X} wears the created face", lambda: face_view(ctx, copy), join.face_problems, 15)


def _copy(ctx, game, form):
    actors = status(ctx, game).get("actors")
    if not isinstance(actors, dict):
        raise Missing(f"[{game or 'host'}] actor list unavailable")
    if str(form) not in actors:
        raise ctx.failure(f"[{game or 'host'}] copy {form:X} disappeared")
    return actors[str(form)]


def _arrival(ctx, target, where):
    check(ctx, f"guest arrived {where}", dict(position=ctx.my_position("client"), target=target),
          lambda row: travel.nearby(row, 300))


def _kept(ctx, key, *, name=None, rolls=None):
    item = f"0:{SWEETROLL:X}"

    def record():
        rows = reading(ctx, "", "records").get("records")
        if not isinstance(rows, list) or any(not isinstance(r, dict) or not r.get("key") for r in rows):
            raise Missing("unreadable host records")
        kept = next((r for r in rows if r["key"] == key), {})
        items = kept.get("items")
        return dict(present=bool(kept), name=kept.get("name"),
                    items={item: items.get(item, 0)} if isinstance(items, dict) else None)

    until(ctx, f"host keeps {name or f'{rolls} sweetrolls'} for {key}", record,
          lambda row: travel.kept(row, key, name=name, item=item, count=rolls), 15)


def _take_roll(ctx, key, before):
    ctx.console_on("", f"{SMALL_CHEST:X}.additem {SWEETROLL:X} 1")
    wait_count(ctx, "[guest] chest holds the sweetroll", "client", SMALL_CHEST, SWEETROLL, 1, 5)
    place_before(ctx, "client", SMALL_CHEST, 100)
    ctx.activate_on("client", SMALL_CHEST)
    until(ctx, "[guest] container menu lists items",
          lambda: ctx.menu_var("client", "ContainerMenu", ITEM_LISTS + ".currentState"),
          lambda value: dialogue.expect("container list state", value, 2), 5)
    ctx.select_entry("client", "ContainerMenu", ITEM_LISTS + ".ItemsList", "Sweet Roll")
    ctx.tap_key("client", ACTIVATE_KEY)
    until(ctx, "guest takes one roll from the chest",
          lambda: dict(guest=ctx.item_count("client", 0x14, SWEETROLL), chest=ctx.item_count("client", SMALL_CHEST, SWEETROLL)),
          lambda row: inventory.counts(row, dict(guest=1, chest=0)), 5)
    ctx.tap_key("client", TAB_KEY)
    wait_menu(ctx, "client", "ContainerMenu", False, 5)
    _host_menu_closed(ctx, "ContainerMenu")
    wait_count(ctx, "guest copy carries the sweetroll", "", ctx.client_on_host(), SWEETROLL, 1, 5)
    until(ctx, "host chest matches after take", lambda: ctx.container_items("", SMALL_CHEST),
          lambda items: chest.item_differences(items, before, "now", "before"), 5)
    _kept(ctx, key, rolls=1)


def _rejoin(ctx, key, made, left_at):
    ctx.joins_picking("rejoins as kept character", "kept", key=key)
    ctx.check_arrival_panels()
    record = ctx.player_record("client")
    check(ctx, "rejoined as the kept guest", {k: record.get(k) for k in ("key", "name")},
          lambda row: differences(row, dict(key=key, name=NEW_CHARACTER_NAME)))
    check(ctx, "kept sweetroll on rejoin", ctx.item_count("client", 0x14, SWEETROLL), lambda n: equals(n, 1))
    copy = ctx.client_on_host()
    _assert_same_character(ctx, copy, made)
    wait_count(ctx, "rejoined copy carries the kept sweetroll", "", copy, SWEETROLL, 1, 10)
    check(ctx, "rejoined in the host's cell", dict(guest=ctx.player_cell("client"), host=ctx.player_cell("")),
          lambda row: equals(travel.cell(row["guest"]), travel.cell(row["host"]), "guest cell"))
    _arrival(ctx, left_at, "near the departure point")
    poses_end_as_hosts(ctx)


def _to_riverwood(ctx):
    ctx.both_go("river", RIVER_CELL)
    hour = inventory.number(ctx.calendar("").get("hour"), "host hour before fast travel")
    before = starting_cell(ctx, "client")
    ctx.travel("", lambda: ctx.console_on("", f"fasttravel {INN_DOOR_OUTSIDE:X}"), starting_cell(ctx, ""))
    check(ctx, "fast travel advances at least half an hour", ctx.calendar(""),
          lambda clock: travel.advanced(clock, hour, wrap=True))
    ctx.follows("client", before)
    ctx.players_together("in Riverwood after fast travel")
    until(ctx, "guest keeps the host's hour", lambda: calendars(ctx), travel.hour_agreement, 10)
    until(ctx, "guest keeps the host's calendar", lambda: calendars(ctx), world.calendar_problems, 10)


def _cross_plate(ctx):
    ctx.both_go(KOLBJORN_CELL)
    check(ctx, f"plate {KOLBJORN_PLATE:X} starts raised", dict(host=ctx.plate_state(""), guest=ctx.plate_state("client")),
          lambda row: differences(row, dict(host="waiting", guest="waiting")), setup=True)
    place_before(ctx, "client", KOLBJORN_PLATE, 150)
    with forward(ctx, "client"):
        for phase in ("intrigger", "waiting"):
            until(ctx, f"host plate enters {phase} as the guest crosses", lambda: ctx.plate_state(""),
                  lambda state: equals(state, phase, "plate state"), 10)
    check(ctx, "guest plate stayed raised", ctx.plate_state("client"), lambda state: equals(state, "waiting"))
    ctx.players_together("after the pressure plate")


def _fight_wolf_and_verify(ctx, attacker, weapon, held_items):
    npc, _, copy = ctx.spawn_host_npc(WOLF, restrained=True)
    try:
        for item, count in held_items.items():
            ctx.console_on("", f"{npc:08X}.additem {item:X} {count}")
            wait_count(ctx, f"wolf copy carries {item:X}", "client", copy, item, count, 10, setup=True)
        _faded(ctx, copy, "wolf")
        target = copy if attacker else npc
        killer = ctx.client_on_host() if attacker else 0x14
        front = heading(_copy(ctx, "client", copy) if attacker else ctx.host_world(npc).get("placement") or {})
        with GodMode(ctx):
            if weapon == "spell":
                ctx.give_spell(attacker, FIREBOLT)
                place_before(ctx, attacker, target, SPELL_GAP, bearing=front)
            else:
                ctx.give_sword(attacker)
                place_before(ctx, attacker, target, MELEE_GAP, bearing=front)
            ctx.draw(attacker)
            _strike_until_down(ctx, attacker, weapon, target, npc, killer)
            until(ctx, "the wolf dies on the host", lambda: (ctx.host_world(npc).get("state") or {}).get("dead"),
                  lambda dead: equals(dead, True, "wolf dead"), 8)

        recorded = until(ctx, "host records the killer", lambda: (ctx.host_world(npc).get("ai") or {}).get("killer"),
                         travel.killer, 5)
        check(ctx, "kill credited to the attacker", recorded, lambda form: equals(form, killer, "killer"))
        until(ctx, "the wolf's copy dies too", lambda: _copy(ctx, "client", copy).get("dead"),
              lambda dead: equals(dead, True, "copy dead"), 5)
        rest = comes_to_rest(ctx, "the wolf's body comes to rest",
                             lambda: (ctx.host_world(npc).get("placement") or {}).get("position"), 0.5)
        until(ctx, "the copy's body lies with it", lambda: dict(owner=rest, copy=_copy(ctx, "client", copy).get("actual")),
              lambda row: combat.together(row, POSITION_TOLERANCE), 5)
        _finish_attack(ctx, attacker, weapon)
        ctx.sheathe(attacker)
        return npc, copy
    except BaseException:
        with cleanup(ctx):
            ctx.remove_host_npc(npc)
        raise


def _faded(ctx, copy, name):
    until(ctx, f"[guest] {name} copy has faded in", lambda: (ctx.actor_state("client", copy).get("mod") or {}).get("fade_state"),
          lambda state: equals(state, 0, "fade state"), 10)


def _strike_until_down(ctx, attacker, weapon, target, npc, killer):
    if attacker == "client":
        for hit in range(1, 16):
            if strike_wolf(ctx, npc, target, killer, weapon, hit):
                break
        return

    def outcome():
        wolf = ctx.host_world(npc)
        dead = (wolf.get("state") or {}).get("dead")
        # GraphFixture reads the first actor's flag and requires two distinct loaded forms.
        paired = None if dead is True else reading(ctx, "", "kill_move_check", attacker=npc, victim=killer).get("in_kill_move")
        return dict(health=(wolf.get("values") or {}).get("health"), dead=dead, paired=paired)

    for hit in range(1, 16):
        before = npc_health(ctx, npc)
        ctx.attack(attacker)
        row = until(ctx, f"[host] melee hit {hit} lands or starts a kill move", outcome,
                    lambda state: combat.wolf_hit(state, before), 3)
        if row["dead"] or row["paired"]:
            break


def _finish_attack(ctx, attacker, weapon):
    hand = RIGHT_HAND if weapon == "spell" else None

    def read():
        casters = ctx.local_player(attacker).get("caster_states") if hand is not None else None
        names = ["IsCastingRight"] if hand is not None else ["IsAttacking", "bIsSynced"]
        flags = reading(ctx, attacker, "graph_bool", actor=0x14, names=names)
        return dict(casters=casters, missing=flags.get("missing"), values=flags.get("values"))

    until(ctx, f"[{attacker or 'host'}] {weapon} action finishes", read, lambda row: travel.action_finished(row, hand), 5)


def _host_menu_closed(ctx, menu):
    check(ctx, f"guest action left host {menu} closed", open_menus(ctx, ""),
          lambda names: menu_state(names, menu, False))


def _guest_loots(ctx, target, total):
    ctx.take_all("client", target)
    _host_menu_closed(ctx, "ContainerMenu")
    wait_count(ctx, "guest carries the loot", "client", 0x14, SWEETROLL, total, 5)
    wait_count(ctx, "guest copy carries the loot", "", ctx.client_on_host(), SWEETROLL, total, 5)


def _loot_corpse(ctx, npc, copy, rolls):
    _guest_loots(ctx, copy, rolls["client"] + 2)
    wait_count(ctx, "host corpse emptied", "", npc, SWEETROLL, 0, 5)
    check(ctx, "corpse looted only by guest",
          dict(corpse=ctx.item_count("client", copy, SWEETROLL), host=ctx.item_count("", 0x14, SWEETROLL)),
          lambda row: inventory.counts(row, dict(corpse=0, host=rolls[""])))


def _loot_chest(ctx, before, rolls):
    check(ctx, "guest chest unchanged before loot", ctx.container_items("client", SMALL_CHEST),
          lambda items: chest.item_differences(items, before, "guest", "starting chest"))
    purse, gold = ctx.party_gold(), before.get(GOLD, 0)
    ctx.console_on("", f"{SMALL_CHEST:X}.additem {SWEETROLL:X} 2")
    ctx.console_on("", f"{SMALL_CHEST:X}.additem f 50")
    until(ctx, "guest chest shows both rolls and gold",
          lambda: dict(rolls=ctx.item_count("client", SMALL_CHEST, SWEETROLL), gold=ctx.item_count("client", SMALL_CHEST, GOLD)),
          lambda row: inventory.counts(row, dict(rolls=2, gold=gold + 50)), 5)
    _guest_loots(ctx, SMALL_CHEST, rolls["client"] + 4)
    until(ctx, "both games agree on the emptied chest",
          lambda: dict(host=ctx.container_items("", SMALL_CHEST), guest=ctx.container_items("client", SMALL_CHEST),
                       rolls=ctx.item_count("", SMALL_CHEST, SWEETROLL)),
          lambda row: chest.agreement(row) + equals(row["rolls"], 0, "rolls remaining"), 5)
    check(ctx, "host roll count unchanged", ctx.item_count("", 0x14, SWEETROLL), lambda n: equals(n, rolls[""]))
    ctx.wait_party_gold("the shared purse received the chest gold once", purse + gold + 50)


def _advance_lute(ctx):
    ctx.console_on("", "resetquest BardsCollegeLute")
    ctx.client_quest_matches(LUTE_QUEST, "Finn's Lute reset")
    ctx.reset_quest_fragments()
    ctx.script_call("client", "Quest", "SetCurrentStageID", [15], on=LUTE_QUEST)

    def stage_done(stage):
        until(ctx, f"[host] stage {stage} is done", lambda: ctx.quest_snapshot("", LUTE_QUEST),
              lambda row: quests.done(row, stage, "host"), 5)
        return ctx.client_quest_matches(LUTE_QUEST, f"stage {stage} is done")

    stage_done(15)
    ctx.console_on("", "setstage BardsCollegeLute 20")
    pair = stage_done(20)
    row = dict(objective=pair["guest"]["objectives"].get(20, 0), host=ctx.quest_fragments("", LUTE_QUEST),
               guest=ctx.quest_fragments("client", LUTE_QUEST))
    check(ctx, "objective 20 shown and fragments run only on the host", row, quests.fragments)


def _shop_at_belethors(ctx, golds):
    ctx.both_go(BELETHOR_CELL)
    npc = BELETHOR_REF
    until(ctx, "[host] original Belethor is loaded", lambda: (ctx.actor_state("", npc).get("placement") or {}).get("has_3d"),
          lambda loaded: equals(loaded, True, "has 3D"), 15, setup=True)
    copy = ctx.copy_of("client", spawn_session(ctx, npc))
    ctx.set_party_gold(max(*golds.values(), 10000))
    place_before(ctx, "client", copy, 110)
    _faded(ctx, copy, "Belethor")
    ctx.activate_on("client", copy)
    talk.background(ctx, npc)
    talk.wait_open(ctx, "client", copy)
    check(ctx, "guest talking left host dialogue closed", ctx.dialogue(""), dialogue.menu_closed)
    until(ctx, "[guest] Belethor offers barter", lambda: ctx.dialogue("client"), menus.merchant_offer, 30)
    choices = ctx.client_shows_hosts_list("at Belethor's shop")
    topic = next((topic for topic, _, text in choices if "sale" in text.lower()), None)
    if topic is None:
        raise ctx.failure(f"sale option disappeared from shared list {choices}")

    golds_before = ctx.player_golds()
    speech = shop.speech(ctx, "client")
    bags = _bags(ctx)
    ctx.pick_with_keys("client", topic)
    wait_menu(ctx, "client", BARTER_MENU, True, 15)
    _host_menu_closed(ctx, BARTER_MENU)
    shop.buy(ctx, "client", speech)
    paid = _account_for_purchase(ctx, golds_before, bags)

    ctx.tap_key("client", TAB_KEY)
    wait_menu(ctx, "client", BARTER_MENU, False, 5)
    talk.ready(ctx, "client", 15, description="returned dialogue accepts input")
    ctx.close_dialogues()
    ctx.wait_golds("the guest's gold stayed at a single payment", paid)


def _account_for_purchase(ctx, golds, bags):
    row = until(ctx, "guest gold decreases on barter", ctx.carried_gold,
                lambda counts: travel.guest_paid(counts, golds["client"]), 10)
    paid = {"": golds[""], "client": row["client player"]}
    ctx.wait_golds("only the guest paid, once", paid)
    purchase = dict(before=bags["client"], after=ctx.container_items("client", 0x14))
    check(ctx, "guest received the purchase", purchase,
          lambda row: [] if travel.purchased(row, GOLD) else [f"guest paid {golds['client'] - paid['client']} but gained no item"])
    gained = travel.purchased(purchase, GOLD)
    expected = {f"{item:X}": bags[""].get(item, 0) for item in gained}

    def carried(holder):
        return {f"{item:X}": ctx.item_count("", holder, item) for item in gained}

    check(ctx, "host did not receive the purchase", carried(0x14), lambda row: inventory.counts(row, expected))
    copy = ctx.client_on_host()
    until(ctx, "guest copy carries each bought item", lambda: carried(copy),
          lambda row: inventory.counts(row, {f"{item:X}": count for item, count in gained.items()}), 10)
    return paid


def _save_and_load(ctx, saved):
    guest = ctx.player_record("client")
    key, level = guest["key"], guest["level"]
    names = {"": ctx.player_record("")["name"], "client": guest["name"]}
    ctx.console_on("", "set gamehour to 12")
    until(ctx, "guest syncs to noon before save", lambda: ctx.calendar("client"),
          lambda clock: travel.hour_agreement(dict(host=dict(hour=12), guest=clock)), 10, setup=True)
    ctx.console_on("client", f"player.additem {SWEETROLL:X} 3")
    rolls = until(ctx, "guest carries at least 3 rolls before save", lambda: ctx.item_count("client", 0x14, SWEETROLL),
                  lambda count: inventory.gained(count, 2), 10)
    wait_count(ctx, "guest copy carries rolls before save", "", ctx.client_on_host(), SWEETROLL, rolls, 10)
    _kept(ctx, key, rolls=rolls)
    positions = {game: ctx.player_rests(game) for game in ("", "client")}

    name = f"JourneyTown_{int(time.time())}"
    with ctx.guest_receives_save():
        _save(ctx, saved, name)
    ctx.moves_past_save(level)
    ctx.console_on("client", f"player.additem {SWEETROLL:X} 2")
    wait_count(ctx, "guest gained post-save rolls", "client", 0x14, SWEETROLL, rolls + 2, 10)
    _load_earlier(ctx, saved, name)

    ctx.party_restored(level)
    pair = {game or "host": dict(saved=dict(name=names[game]), now=dict(name=ctx.player_record(game).get("name")),
                                 at=ctx.my_position(game), position=positions[game]) for game in ("", "client")}
    check(ctx, "both characters and saved places restored", pair, join.restored_problems)
    check(ctx, "guest carries saved rolls", ctx.item_count("client", 0x14, SWEETROLL), lambda n: equals(n, rolls))
    wait_count(ctx, "guest copy carries saved rolls after load", "", ctx.client_on_host(), SWEETROLL, rolls, 10)


def _save(ctx, saved, name):
    saved.append(name)
    checkpoint = ctx.save_game("", name)
    until(ctx, f"{name} and its co-save are written", ctx.saves_written(checkpoint),
          lambda written: equals(written, True, "both files stable"), 15)


def _load_earlier(ctx, saved, name):
    def timing():
        return ctx.join_status("client").get("timings")

    before = until(ctx, "[guest] last join timings read", timing, travel.reload_timing, 10)
    _save(ctx, saved, name + "_newer")
    ctx.console_on("", f"load {name}")
    until(ctx, "the host's load reaches the guest", timing, lambda row: travel.reload_timing(row, before), 30)
    done = until(ctx, "guest loads the save from its store and rejoins", timing,
                 lambda row: travel.reload_timing(row, before, joined=True), 120)
    check(ctx, "host sent no duplicate payload", done, lambda row: differences(row, dict(payload_bytes=0)))


def _bags(ctx):
    return {game: ctx.container_items(game, 0x14) for game in ("client", "")}


def _close_menu(ctx, game, menu):
    if menu in ctx.menus(game):
        ctx.menu(game, menu, show=False)


def _restore_items(ctx, game, holder, ref, before):
    current = ctx.container_items(game, holder)
    for item in set(current) | set(before):
        if holder == 0x14 and item == GOLD:
            continue
        if diff := before.get(item, 0) - current.get(item, 0):
            ctx.console_on(game, f"{ref}.{'additem' if diff > 0 else 'removeitem'} {item:X} {abs(diff)}")


def _restore_bags(ctx, bags):
    for game, before in bags.items():
        with cleanup(ctx):
            _restore_items(ctx, game, 0x14, "player", before)


def _return_home(ctx):
    if ctx.player_cell("") != ctx.load_home("").get("cell"):
        ctx.both_go(HOME_CELL)


def _reset_dungeon(ctx, before, gold, bags, had_firebolt, spawned):
    for game in ("", "client"):
        with cleanup(ctx):
            _close_menu(ctx, game, "ContainerMenu")
        with cleanup(ctx):
            if (ctx.player_snapshot(game).get("state") or {}).get("weapon_drawn"):
                ctx.sheathe(game)
    with cleanup(ctx):
        if not had_firebolt and ctx.has_spell("client", 0x14, FIREBOLT):
            ctx.console_on("client", f"player.removespell {FIREBOLT:08X}")
    _restore_bags(ctx, bags)
    for npc in spawned:
        with cleanup(ctx):
            ctx.console_on("", f"{npc:08X}.disable")
            ctx.console_on("", f"{npc:08X}.markfordelete")
    with cleanup(ctx):
        _return_home(ctx)
    with cleanup(ctx):
        _restore_items(ctx, "", SMALL_CHEST, f"{SMALL_CHEST:X}", before)
    with cleanup(ctx):
        ctx.set_party_gold(gold, wait=False)
    with cleanup(ctx):
        ctx.console_on("", "resetquest BardsCollegeLute")
        ctx.client_quest_matches(LUTE_QUEST, "Finn's Lute reset in cleanup")
