"""Scenarios menus for the co-op harness."""
from .join import _guest_chat
from ..actions.inventory import chest_list, count_now, open_menus, purses, wait_count
from ..actions.physics import place_before
from ..checks import Missing, dialogue, menus as rules
from ..checks.inventory import menu_state, equals
from ..checks.menus import PAUSE_FLAGS as PAUSE_FLAGS
from ..comparisons import pose_difference, reference_differences
from ..errors import Inconclusive, TestFailure, cleanup
from ..evidence import check, observing, sample, until
from ..common import (
    ACTIVATE_KEY,
    AMREN,
    COOKING_SPIT,
    DOOR_CLOSED,
    ESCAPE_KEY,
    HOME_CELL,
    IN_FURNITURE,
    ITEM_LISTS,
    MENU_RIGHT_KEY,
    OUTDOOR_CELL,
    SAVE_REFUSAL,
    SMALL_CHEST,
    SPEECH_SKILL,
    SWEETROLL,
    TAB_KEY,
    TYPED_KEYS,
)
from ..utilities import log


ITEM_NAMES = ITEM_LISTS + ".ItemsListHolder.List_mc.entryList"


def assert_live(ctx, game, menu):
    """Check the native pause flags through regeneration and the host clock deadline."""
    ctx.wait_for(f"[{game or 'host'}] {menu} opens", lambda: menu in ctx.menus(game), 10)

    def read():
        flags = ctx.menu_flags(game, menu)
        if problems := rules.running(flags):
            sample(ctx, f"{menu} simulation", flags, problems)
            raise ctx.failure(f"{menu}: " + " | ".join(problems))
        status = ctx.game(game).read_status(live=True) or {}
        host = (ctx.game("").read_status(live=True) or {}) if game else status
        player = (status.get("world") or {}).get("20") or {}
        return dict(flags, stamina=(player.get("values") or {}).get("stamina"),
                    hour=((host.get("game") or {}).get("time") or {}).get("hour"))

    try:
        before = check(ctx, f"{menu} before regeneration", read(), rules.initial)
    except Missing as error:
        raise Inconclusive(f"{menu} before regeneration: {error}") from error
    until(ctx, f"[{game or 'host'}] stamina recovers with {menu} open", read,
          lambda r: rules.stamina(r, before["stamina"]), 15)
    until(ctx, f"host clock advances with {menu} still running", read, lambda r: rules.simulation(r, before), 5)


def damage_stamina(ctx, game):
    ctx.console_on(game, "player.restoreav stamina 1000")
    ctx.console_on(game, "player.damageav stamina 70")


def close(ctx, game, menu):
    if menu in ctx.menus(game):
        ctx.tap_key(game, TAB_KEY)
        ctx.wait_for(f"[{game or 'host'}] {menu} closes", lambda: menu not in ctx.menus(game), 10)


def maps_run(ctx):
    """Test both views on both games, then disconnect and check the offline journal."""
    for game in ("", "client"):
        map_runs(ctx, game)
    offline_journal_pauses(ctx)


def map_runs(ctx, game):
    try:
        ctx.both_go(OUTDOOR_CELL)
        ctx.wait_for("the player takes input before opening the map", lambda: ctx.takes_input(game), 10)
        before = first_person_model(ctx, game)
        damage_stamina(ctx, game)
        ctx.open_world_map(game)
        wait_model(ctx, game, True, "the map hides first-person arms")
        assert_live(ctx, game, "MapMenu")
        ctx.tap_key(game, 0x26)
        ctx.wait_for("the map switches to local view", lambda: map_flag(ctx, game, "local_map"), 10)
        ctx.wait_for("the local map takes input", lambda: map_flag(ctx, game, "local_map_ready"), 10)
        damage_stamina(ctx, game)
        assert_live(ctx, game, "MapMenu")
        ctx.tap_key(game, 0x26)
        ctx.wait_for("the map returns to world view", lambda: world_map(ctx, game), 10)
        close(ctx, game, "MapMenu")
        ctx.wait_for("the player's first-person camera returns",
                     lambda: ctx.player_command(game, {"cmd": "camera"}).get("state") == 0, 5)
        wait_model(ctx, game, before["first_person_hidden"], "the model regains its original visibility")
    finally:
        with cleanup(ctx):
            close(ctx, game, "MapMenu")
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def first_person_model(ctx, game):
    def camera():
        return ctx.player_command(game, {"cmd": "camera"}).get("state")

    state = camera()
    if type(state) is not int:
        raise Inconclusive("missing camera state before the map")
    if state != 0:
        ctx.tap_key(game, TYPED_KEYS["f"][0])

    def model():
        row = dict(camera=camera(), first_person_hidden=ctx.menu_flags(game, "MapMenu").get("first_person_hidden"))
        if row["first_person_hidden"] is None:
            return None
        problems = rules.model(row)
        sample(ctx, "first-person model before the map", row, problems)
        return row if not problems else None

    return ctx.wait_for("the first-person model is loaded", model, 5)


def wait_model(ctx, game, hidden, description):
    def observed():
        value = ctx.menu_flags(game, "MapMenu").get("first_person_hidden")
        sample(ctx, description, value, [] if value is hidden else [f"model hidden {value}, expected {hidden}"])
        return value is hidden

    ctx.wait_for(description, observed, 5)


def map_flag(ctx, game, key):
    value = ctx.map_status(game).get(key)
    if type(value) is not bool:
        raise Inconclusive(f"unreadable map flag {key}")
    sample(ctx, key, value, equals(value, True, key))
    return value


def world_map(ctx, game):
    state = ctx.map_status(game)
    row = dict(local_map=state.get("local_map"))
    if "map_ready" in state or "ok" in state:
        # The native reply carries both flags. map_takes_input would ask for this same reply again.
        row.update(map_ready=state.get("map_ready"), menus=open_menus(ctx, game))
    else:
        # A view-only probe reports its controls separately.
        row.update(takes_input=ctx.map_takes_input(game))
    try:
        problems = rules.world_map(row)
    except Missing as error:
        raise Inconclusive(f"returning to the world map: {error}") from error
    sample(ctx, "world map controls", row, problems)
    return not problems


def journal_runs(ctx, game):
    try:
        damage_stamina(ctx, game)
        ctx.tap_key(game, ESCAPE_KEY)
        assert_live(ctx, game, "Journal Menu")
        if game == "client":
            host = ctx.difficulty("")
            # Compare both fields in the write's own reply before the next frame can correct them.
            row = ctx.player_command(game, {"cmd": "difficulty", "value": 0 if host else 1})
            check(ctx, "guest changed difficulty despite the host's choice", row, lambda r: rules.difficulty(r, host))
    finally:
        with cleanup(ctx):
            close(ctx, game, "Journal Menu")


def lock_runs(ctx, game):
    door = ctx.inner_door()
    previous = ctx.door_lock("", door)
    picks = count_now(ctx, game, 0x14, 0xA)

    def locks(games):
        return {who: ctx.cell_objects(who).get(door) for who in games}

    try:
        if not picks:
            ctx.console_on(game, "player.additem a 1")
        ctx.lock_on("", door, True, 25)
        until(ctx, "the level 25 lock reaches the guest", lambda: locks(["guest"]),
              lambda rows: rules.locks(rows, True), 10)
        damage_stamina(ctx, game)
        place_before(ctx, game, door, 100)
        ctx.activate_on(game, door)
        assert_live(ctx, game, "Lockpicking Menu")
        ctx.wait_for_lockpick(game)
        ctx.player_command(game, {"cmd": "crime", "action": "lock_unlock"})
        wait_closed(ctx, game, "Lockpicking Menu", "on the pick")
        until(ctx, "the door unlocks on both games", lambda: locks(["host", "guest"]),
              lambda rows: rules.locks(rows, False), 10)
    finally:
        with cleanup(ctx):
            close(ctx, game, "Lockpicking Menu")
        with cleanup(ctx):
            ctx.lock_on("", door, previous[0], previous[1] or 0)
        if not picks:
            with cleanup(ctx):
                ctx.console_on(game, "player.removeitem a 1")


def training_runs(ctx, game):
    npc, _, copy = ctx.spawn_host_npc(AMREN, restrained=True)
    try:
        damage_stamina(ctx, game)
        ctx.player_script_call(game, "Game", "ShowTrainingMenu", [{"form": copy if game else npc}])
        assert_live(ctx, game, "Training Menu")
    finally:
        with cleanup(ctx):
            close(ctx, game, "Training Menu")
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def crafting_runs(ctx, game):
    try:
        damage_stamina(ctx, game)
        place_before(ctx, game, COOKING_SPIT, 100)
        ctx.activate_on(game, COOKING_SPIT)
        until(ctx, "the player reaches the spit", lambda: ctx.sit_state(game, 0x14),
              lambda value: equals(value, IN_FURNITURE, "sit state"), 15)
        assert_live(ctx, game, "Crafting Menu")
    finally:
        with cleanup(ctx):
            close(ctx, game, "Crafting Menu")
        with cleanup(ctx):
            if ctx.sit_state(game, 0x14) == IN_FURNITURE:
                ctx.activate_on(game, COOKING_SPIT)
            until(ctx, "the player finishes leaving the spit", lambda: ctx.sit_state(game, 0x14),
                  lambda value: equals(value, 0, "sit state"), 10)


def barter_runs(ctx, game):
    npc, _, copy = ctx.spawn_host_npc("00013BA1", restrained=True)
    try:
        damage_stamina(ctx, game)
        ctx.player_script_call(game, "Actor", "ShowBarterMenu", on=copy if game else npc)
        assert_live(ctx, game, "BarterMenu")
    finally:
        with cleanup(ctx):
            close(ctx, game, "BarterMenu")
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def npcs_keep_simulating(ctx):
    npc, _, copy = ctx.spawn_host_npc(AMREN, restrained=True)
    try:
        for game in ("", "client"):
            ctx.tap_key(game, ESCAPE_KEY)
            until(ctx, f"[{game or 'host'}] the journal opens", lambda: open_menus(ctx, game),
                  lambda row: menu_state(row, "Journal Menu", True), 10)
        try:
            floor = dialogue.position(ctx.host_npc_state(npc).get("position"))
        except Missing as error:
            raise Inconclusive(f"NPC floor: {error}") from error
        raised = [floor[0], floor[1], floor[2] + 400]
        ctx.player_command("", {"cmd": "move_actor", "actor": npc, "position": raised})
        for who, rise, falling in (("host", 200, False), ("guest", 100, False),
                                   ("host", 80, True), ("guest", 80, True)):
            until(ctx, f"{who} sees Amren " + ("fall" if falling else "raised"),
                  lambda: watch_journals(ctx, who, npc, copy),
                  lambda row: rules.height(row, floor[2], rise, falling=falling), 10 if falling else 5)
        check(ctx, "both journals stayed open through the fall",
              {who: open_menus(ctx, who) for who in ("host", "guest")}, rules.journals)
    finally:
        for game in ("", "client"):
            with cleanup(ctx):
                close(ctx, game, "Journal Menu")
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def watch_journals(ctx, who, npc, copy):
    statuses = {g: ctx.game(g).read_status(live=True) or {} for g in ("host", "guest")}
    row = {g: status.get("menus") for g, status in statuses.items()}
    if problems := rules.journals(row):
        sample(ctx, "a journal closed during the fall", row, problems)
        raise ctx.failure(" | ".join(problems))
    if who == "host":
        actor = ((statuses[who].get("player") or {}).get("local_actors") or {}).get(str(npc), {})
        row["position"] = actor.get("position")
    else:
        row["position"] = (statuses[who].get("actors") or {}).get(str(copy), {}).get("actual")
    return row


def journal_saves(ctx):
    """Use New Save on the host and guest through the same journal callback."""
    journal_save(ctx, "")
    journal_save(ctx, "client")


def journal_save(ctx, game):
    folder = ctx.save_file(game, "menus").parent

    def files():
        return {p.name: p.stat().st_mtime_ns for p in folder.glob("*.ess")}

    before = files()
    history = _guest_chat(ctx, "before the journal save") if game else None
    saved = ctx.journal_new_save(game)
    if game:
        _guest_chat(ctx, "the journal save", history, SAVE_REFUSAL)
    row = dict(before=before, after=files(), saved=saved.name if saved else None)
    check(ctx, "journal save files", row, lambda r: rules.saves(r, bool(game)))


def offline_journal_pauses(ctx):
    ctx.disconnect_client()
    try:
        ctx.tap_key("client", ESCAPE_KEY)
        until(ctx, "the offline journal opens", lambda: open_menus(ctx, "client"),
              lambda row: menu_state(row, "Journal Menu", True), 5)
        check(ctx, "the offline journal pauses", ctx.menu_flags("client", "Journal Menu"), rules.paused)
    finally:
        with cleanup(ctx):
            close(ctx, "client", "Journal Menu")
        with cleanup(ctx):
            ctx.rejoin_client()


def host_menus_run(ctx):
    """The host keeps playing through books, training, barter, lockpicking and cooking."""
    book_runs(ctx)
    training_runs(ctx, "")
    barter_runs(ctx, "")
    lock_runs(ctx, "")
    crafting_runs(ctx, "")


def book_runs(ctx):
    book = 0x1ACD1
    before = set(ctx.world_state(""))
    made = []

    def added():
        return [ref for ref, row in ctx.world_state("").items() if ref not in before and row.get("base") == book]

    try:
        ctx.console_on("", f"player.placeatme {book:X} 1")
        made = until(ctx, "the host's book is placed", added, lambda refs: [] if refs else ["no new book"], 5, setup=True)
        damage_stamina(ctx, "")
        place_before(ctx, "", made[0], 100)
        ctx.activate_on("", made[0])
        assert_live(ctx, "", "Book Menu")
    finally:
        with cleanup(ctx):
            close(ctx, "", "Book Menu")
        for ref in made:
            with cleanup(ctx):
                ctx.console_on("", f"{ref:X}.disable")
                ctx.console_on("", f"{ref:X}.markfordelete")


BARTER = "BarterMenu"
CARD = "_root.Menu_mc.ItemCard_mc."
CATEGORY = "_root.Menu_mc.InventoryLists_mc.currentState"


def barter_speech(ctx, game, then):
    """Each purchase raises the picker's Speech. Return to the same conversation or reopen it."""
    ctx.both_go("WhiterunBelethorsGeneralGoods")
    npc = 0x1A672
    until(ctx, "the original Belethor is loaded", lambda: ctx.actor_state("", npc).get("placement", {}).get("has_3d"),
          lambda value: equals(value, True, "merchant 3D"), 15, setup=True)
    subject = until(ctx, "the merchant has a session id", lambda: ctx.host_npc_state(npc).get("session_id"),
                    lambda value: [] if value >= 0 else [f"unassigned merchant {value}"], 10, setup=True)
    copy = ctx.copy_of("client", subject)
    start_golds = purses(ctx, setup=True)
    gold = start_golds[""]
    target = copy if game else npc
    steps = ("open", *then)
    try:
        ctx.set_party_gold(max(gold, 10000))
        place_before(ctx, game, target, 110)
        until(ctx, "the merchant has faded in", lambda: ctx.actor_state(game, target).get("mod", {}).get("fade_state"),
              lambda value: equals(value, 0, "fade state"), 10, setup=True)
        for transaction, how in enumerate(steps):
            log(f"[{game or 'host'}] Belethor transaction {transaction + 1} ({how})")
            before = speech(ctx, game)
            if how == "reopen":
                until(ctx, "the merchant finishes the previous goodbye",
                      lambda: {who: ctx.actor_state(who, form).get("ai", {}).get("talking")
                               for who, form in (("host", npc), ("guest", copy))}, rules.goodbye, 10)
            if how != "stay":
                ctx.activate_on(game, target)
            else:
                check(ctx, "closing barter preserves the conversation", ctx.dialogue(game),
                      lambda row: dialogue.talking(row, target))
            open_shop(ctx, game)
            buy(ctx, game, before)
            close_shop(ctx, game)
            if steps[transaction + 1:transaction + 2] == ("stay",):
                merchant_return(ctx, game, target)
            else:
                ctx.close_dialogues()
                scenes = until(ctx, "the merchant's gameplay scene follows its owner after barter",
                               lambda: merchant_scenes(ctx, npc, copy), rules.scenes, 5)
                log(f"Belethor {npc:X} scenes {scenes}")
    finally:
        with cleanup(ctx):
            close(ctx, game, BARTER)
        with cleanup(ctx):
            ctx.close_dialogues()
        with cleanup(ctx):
            ctx.set_golds(start_golds)
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def speech(ctx, game):
    rows = {who: ctx.skill(who, SPEECH_SKILL) for who in ("", "client")}
    return dict(trader=rows[game], other=rows["" if game else "client"])


def shop_menus(ctx, game):
    return dict(trader=open_menus(ctx, game), other=open_menus(ctx, "" if game else "client"))


def shop_open(ctx, game):
    row = shop_menus(ctx, game)
    if problems := rules.merchant_menus(row):
        sample(ctx, "only the trader keeps barter open", row, problems)
        raise ctx.failure(" | ".join(problems))
    return row


def open_shop(ctx, game):
    state = until(ctx, "the merchant offers its barter line", lambda: ctx.dialogue(game), rules.merchant_offer, 30)
    topic = next(o["topic"] for o in state["options"] if "sale" in o["text"].lower())
    ctx.pick_with_keys(game, topic)

    def opening():
        row = shop_menus(ctx, game)
        if menu_state(row["other"], BARTER, False):
            check(ctx, "the other player opened barter", row, rules.merchant_menus)
        return row

    until(ctx, "the picker opens barter", opening, rules.merchant_menus, 15)


def close_shop(ctx, game):
    # The returned dialogue must follow the player's Tab, even on a stay/reopen boundary.
    ctx.tap_key(game, TAB_KEY)
    until(ctx, "Tab closes the trader's barter menu", lambda: shop_menus(ctx, game),
          lambda r: rules.menu_stacks(r, BARTER, {"trader": False, "other": False}), 10)


def buy(ctx, game, before):
    def movie(path):
        return dict(shop_open(ctx, game), value=ctx.menu_var(game, BARTER, path))

    until(ctx, "the merchant's categories take input", lambda: movie(CATEGORY),
          lambda r: dialogue.expect("list state", r["value"], 1), 10)
    ctx.tap_key(game, MENU_RIGHT_KEY)
    until(ctx, "the merchant's item list takes input", lambda: movie(CATEGORY),
          lambda r: dialogue.expect("list state", r["value"], 2), 10)
    until(ctx, "the purchase has a price", lambda: movie(CARD + "itemInfo.value"),
          lambda r: rules.price(r["value"]), 10)
    ctx.tap_key(game, ACTIVATE_KEY)
    prompt = ctx.menu_var(game, BARTER, CARD + "QuantityMenu_mc._visible")
    check(ctx, "read the quantity prompt", prompt, rules.quantity)
    if prompt:
        ctx.tap_key(game, 0x1C)

    def progress():
        state = shop_open(ctx, game)
        skills = speech(ctx, game)
        if skills["other"] != before["other"]:
            check(ctx, "the non-trader's Speech changed", skills, lambda row: rules.purchase(row, before))
        return dict(state, skills=skills, before=before)

    until(ctx, "only the trader gains Speech", progress, lambda r: rules.purchase(r["skills"], r["before"]), 15)


def merchant_return(ctx, game, target):
    try:
        until(ctx, "the returned dialogue accepts another merchant choice", lambda: ctx.dialogue(game),
              lambda r: dialogue.talking(r, target) + dialogue.pick_ready(r), 15)
    except TestFailure:
        from .dialogue_repro import capture, evidence_folder
        with cleanup(ctx):
            capture(ctx, evidence_folder("barter-return"), "blocked-return")
        raise


def merchant_scenes(ctx, npc, copy):
    # ActorSnapshot uses ActorRead::Gameplay. Query 37247 resolves the effective scene on a copy.
    def read(game, form):
        reply = ctx.game(game).rpc({"cmd": "actor", "actor": form}) or {}
        if reply.get("ok") is not True:
            return dict(error=reply.get("error", "actor unavailable"))
        actor = reply.get("actor") or {}
        return dict(scene=(actor.get("ai_state") or {}).get("scene"),
                    process=(actor.get("mod") or {}).get("process_level"))

    return dict(original=f"{npc:X}", copy=f"{copy:X}", owner=read("", npc),
                guest={f"{form:X}": read("client", form) for form in sorted({npc, copy})})


def item_list(ctx, game, menu):
    menus = open_menus(ctx, game)
    if problems := menu_state(menus, menu, True):
        sample(ctx, "item list closed", menus, problems)
        raise ctx.failure(f"{menu} closed during list refresh")
    count = rules.list_length(ctx.menu_var(game, menu, ITEM_NAMES + ".length"))
    return dict(menus=menus, entries=[ctx.menu_var(game, menu, f"{ITEM_NAMES}.{i}.text") for i in range(count)])


def listed(ctx, game, menu, name):
    try:
        return not rules.list_entry(item_list(ctx, game, menu), name, True)
    except Missing as error:
        raise Inconclusive(f"{menu} listing {name}: {error}") from error


def open_chest(ctx, game, chest):
    place_before(ctx, game, chest, 100)
    ctx.activate_on(game, chest)
    chest_list(ctx, game)


def chest_list_follows(ctx, game):
    """The open menu must refresh when the other game removes the rolls."""
    other = "" if game else "client"
    chest = SMALL_CHEST
    try:
        ctx.console_on("", f"{chest:X}.additem {SWEETROLL:X} 2")
        for name in ("", "client"):
            wait_count(ctx, f"[{name or 'host'}] the chest holds two sweetrolls", name, chest, SWEETROLL, 2, 5)
        open_chest(ctx, game, chest)
        until(ctx, "the open list shows the sweetrolls", lambda: item_list(ctx, game, "ContainerMenu"),
              lambda row: rules.list_entry(row, "Sweet Roll", True), 5)
        ctx.console_on(other, f"{chest:X}.removeitem {SWEETROLL:X} 2")
        for name in ("", "client"):
            wait_count(ctx, f"[{name or 'host'}] the chest holds no sweetrolls", name, chest, SWEETROLL, 0, 5)
        until(ctx, "the open list no longer shows sweetrolls", lambda: item_list(ctx, game, "ContainerMenu"),
              lambda row: rules.list_entry(row, "Sweet Roll", False), 5)
    finally:
        with cleanup(ctx):
            close(ctx, game, "ContainerMenu")
        with cleanup(ctx):
            if extra := count_now(ctx, "", chest, SWEETROLL):
                ctx.console_on("", f"{chest:X}.removeitem {SWEETROLL:X} {extra}")


def wait_closed(ctx, game, menu, reason):
    until(ctx, f"[{game or 'host'}] {menu} closes {reason}", lambda: open_menus(ctx, game),
          lambda names: menu_state(names, menu, False), 5)


def menus_close_when_target_goes(ctx, game):
    """Lose two merchants, then disable an open chest and compare its lid after enabling it."""
    def barter(what, change):
        npc, _, copy = ctx.spawn_host_npc("00013BA1", restrained=True)
        try:
            target = copy if game else npc
            place_before(ctx, game, target, 110)
            ctx.player_script_call(game, "Actor", "ShowBarterMenu", on=target)
            until(ctx, "barter opens", lambda: open_menus(ctx, game), lambda row: menu_state(row, BARTER, True), 10)
            change(npc)
            wait_closed(ctx, game, BARTER, f"when the merchant {what}")
        finally:
            with cleanup(ctx):
                close(ctx, game, BARTER)
            with cleanup(ctx):
                ctx.remove_host_npc(npc)

    trader = "player" if not game else f"{ctx.client_on_host():X}"
    barter("moves away", lambda npc: ctx.console_on("", f"{npc:X}.moveto {trader} 700 0 0"))
    barter("dies", lambda npc: ctx.console_on("", f"{npc:X}.kill"))
    disable_open_chest(ctx, game)


def disable_open_chest(ctx, game):
    # hand-written: let the menu close while C2CE8 has no model, as in the recorded lid regression.
    chest = SMALL_CHEST

    def models():
        return {who: ctx.world_state(side, [chest]).get(chest, {"absent": True})
                for who, side in (("host", ""), ("guest", "client"))}

    disabled = False
    try:
        place_before(ctx, game, chest, 100)
        with observing(f"aiming at chest {chest:X}"):
            ctx.activate_ref(game, chest, "chest")
        chest_list(ctx, game)
        disabled = True
        ctx.console_on("", f"{chest:X}.disable")
        wait_closed(ctx, game, "ContainerMenu", "when the chest is disabled")
        until(ctx, f"[{game or 'host'}] chest {chest:X} is disabled", lambda: ctx.ref_enabled(game, chest),
              lambda enabled: equals(enabled, False, "enabled"), 5)
        ctx.console_on("", f"{chest:X}.enable")
        disabled = False
        until(ctx, f"chest {chest:X} returns with the same closed lid in both games", models,
              lambda row: rules.chest_lid(row, DOOR_CLOSED, reference_differences, pose_difference), 5)
    finally:
        with cleanup(ctx):
            close(ctx, game, "ContainerMenu")
        if disabled:
            with cleanup(ctx):
                ctx.console_on("", f"{chest:X}.enable")


def save_with_menu_open(ctx, game):
    """The guest chest stays open while the host writes the save and co-save."""
    try:
        damage_stamina(ctx, game)
        open_chest(ctx, game, SMALL_CHEST)
        saved = ctx.save_game("", "menus-open")
        written = ctx.saves_written(saved)

        def saving():
            menus = open_menus(ctx, game)
            if problems := menu_state(menus, "ContainerMenu", True):
                sample(ctx, "guest menu closed during the host save", menus, problems)
                raise ctx.failure("guest menu closed during the host save")
            return dict(menus=menus, written=written())

        until(ctx, "the save and co-save are written", saving, lambda row: equals(row["written"], True, "written"), 20)
        assert_live(ctx, game, "ContainerMenu")
    finally:
        with cleanup(ctx):
            close(ctx, game, "ContainerMenu")
