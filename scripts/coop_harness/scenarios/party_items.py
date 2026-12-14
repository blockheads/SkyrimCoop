"""Party items (docs/re/systems/inventory-changes.md, "Party items"): an item a quest alias holds is the party's, every
player carrying a mirror named "[Q] <name>"; a drop or a store takes it from everyone, a pickup or a take gives it back
to everyone. A key or the story's gift is copied: every player gets its own, plain. Each step is checked on every
player: each game's own player and its copy of the other."""
from ..actions.physics import place_before
from ..actions.inventory import bind_alias, count_now, open_menus, placed_refs, purses, wait_count
from ..checks import Missing, chest as container, inventory, items, menus
from ..checks.inventory import counts, equals, menu_state, message
from ..common import ACTIVATE_KEY, BASELINE_SAVE, DOWN_KEY, MENU_RIGHT_KEY, SMALL_CHEST, TAB_KEY, UP_KEY
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, observing, sample, until
from ..utilities import log

GAMES = ("", "client")
KEY = 0x93B08  # Key to Breezehome: a key (KEYM) is copied to every player; one an alias holds is the party's
TAGGED = "[Q] Key to Breezehome"


def name(game):
    return game or "host"


def other(game):
    return "" if game == "client" else "client"


def holders(ctx):
    return [(f"{name(game)} {who}", game, holder) for game in GAMES
            for who, holder in (("player", 0x14), ("copy", ctx.player_copy(game))) if holder is not None]


def item_stacks(ctx, game, holder, item):
    return [st for st in ctx.item_stacks(game, holder) if st["item"] == item]


def party_stacks(ctx, item):
    return {who: item_stacks(ctx, game, holder, item) for who, game, holder in holders(ctx)}


def carry_count(ctx, item):
    return {who: ctx.item_count(game, holder, item) for who, game, holder in holders(ctx)}


def stacks_of(ctx, item, match):
    """A None match includes plain stacks too. Keep unread counts distinct from zero."""
    if match is None:
        return carry_count(ctx, item)
    return items.named_stacks(party_stacks(ctx, item), match)


def everyone_has(ctx, item, match, count, what):
    expected = items.everyone(count)
    label = f"every player carries {count} of {what}"
    if match is None:
        until(ctx, label, lambda: carry_count(ctx, item), lambda row: counts(row, expected), 15)
    else:
        until(ctx, label, lambda: party_stacks(ctx, item),
              lambda row: counts(items.named_stacks(row, match), expected), 15)


def tagged_key(stack):
    return stack["name"] == TAGGED


def tagged_keys(ctx, game, holder):
    return items.stack_count(item_stacks(ctx, game, holder, KEY), tagged_key)


def carried(ctx):
    return stacks_of(ctx, KEY, tagged_key)


def all_carry(ctx, count, step):
    until(ctx, f"every player carries {count} of {TAGGED} ({step})", lambda: party_stacks(ctx, KEY),
          lambda row: counts(items.named_stacks(row, tagged_key), items.everyone(count)), 10)


def loose_keys(ctx, game):
    return loose_of(ctx, game, KEY)


def key_state(ctx, *, setup=False):
    """A tagged copy is a violation even if the next poll finds the right count."""
    bags = holders(ctx)
    tagged = {who: tagged_keys(ctx, game, holder) for who, game, holder in bags}
    if problems := items.no_tags(tagged):
        sample(ctx, "copied key is plain", tagged, problems)
        message = f"{TAGGED}: " + " | ".join(problems)
        raise Inconclusive(message) if setup else ctx.failure(message)
    return dict(tagged=tagged, counts={who: ctx.item_count(game, holder, KEY) for who, game, holder in bags})


def plain_keys(ctx):
    return key_state(ctx)["counts"]


def keys_are(ctx, wanted, step):
    until(ctx, f"plain keys after {step}", lambda: key_state(ctx), lambda row: counts(row["counts"], wanted), 10)


def key_in_chest(ctx, chest):
    for game in GAMES:
        wait_count(ctx, f"[{name(game)}] the chest holds the key", game, chest, KEY, 1, 10)


def scenario_party_item_moves(ctx, finder):
    """The finder gets a key: every player carries its own copy, plain, and every game's chat tells it. The other
    player drops its own: only it has none. It picks it up again: one each, nobody a second. It stores it in a chest
    and takes it out: only its own count moves."""
    keeper = other(finder)
    chest = SMALL_CHEST
    before = ctx.container_items("", chest)
    held = {item: count_now(ctx, keeper, 0x14, item) for item in before}
    lying = {game: set(loose_keys(ctx, game)) for game in GAMES}
    check(ctx, "no player starts with a key", key_state(ctx, setup=True),
          lambda row: counts(row["counts"], items.everyone(0)), setup=True)
    try:
        ctx.player_command(finder, {"cmd": "give_item", "item": KEY})
        keys_are(ctx, items.everyone(1), f"the {name(finder)} found it")
        for game in GAMES:
            until(ctx, f"[{name(game)}] chat announces the party key", lambda: ctx.system_chat(game),
                  lambda lines: message(lines, "Key to Breezehome for the party"), 10)

        ctx.player_command(keeper, {"cmd": "drop", "item": KEY, "plain": True})
        keys_are(ctx, items.keepers(finder, 0), f"the {name(keeper)} dropped its own")
        dropped = until(ctx, f"[{name(keeper)}] the dropped key lies in its world",
                        lambda: sorted(set(loose_keys(ctx, keeper)) - lying[keeper]), inventory.has_ref, 10)[0]
        ctx.player_command(keeper, {"cmd": "activate", "object": dropped})
        keys_are(ctx, items.everyone(1), f"the {name(keeper)} picked it up again")
        ctx.hold()
        keys_are(ctx, items.everyone(1), "waiting for a second copy")

        ctx.player_command(keeper, {"cmd": "store", "item": KEY, "plain": True, "container": chest})
        keys_are(ctx, items.keepers(finder, 0), f"the {name(keeper)} stored its own in the chest")
        key_in_chest(ctx, chest)
        ctx.take_all(keeper, chest)
        keys_are(ctx, items.everyone(1), f"the {name(keeper)} took it out")
    finally:
        with cleanup(ctx):
            items_cleanup(ctx, KEY, lying)
        with cleanup(ctx):
            remove_stored_key(ctx, chest)
        for item, count in before.items():
            with cleanup(ctx):
                if (taken := count_now(ctx, keeper, 0x14, item) - held[item]) > 0:
                    ctx.console_on(keeper, f"player.removeitem {item:X} {taken}")
                if (missing := count - count_now(ctx, "", chest, item)) > 0:
                    ctx.console_on("", f"{chest:X}.additem {item:X} {missing}")


def remove_stored_key(ctx, chest):
    if (stored := count_now(ctx, "", chest, KEY)) > 0:
        ctx.console_on("", f"{chest:X}.removeitem {KEY:X} {stored}")


def scenario_party_item_moves_host(ctx):
    scenario_party_item_moves(ctx, "")


def scenario_party_item_moves_guest(ctx):
    scenario_party_item_moves(ctx, "client")


# FreeformCidhnaMineA's stage 35 (Fragment_3: Game.GetPlayer().AddItem(Skooma, 1)): a fixed item. A leveled reward
# (HeartwoodMill's) can roll nothing at a low level: its AddItem ran and added nothing (2026-10-30).
REWARD = 0x57A7A  # Skooma
REWARD_QUEST, REWARD_STAGE = 0xDB851, 35
CLAW_QUEST, CLAW_ALIAS, CLAW = 0x39645, 11, 0x39647  # MS13 and its GoldenClaw alias (a quest object)


def scenario_party_reward_reaches_everyone(ctx):
    """A quest's own stage fragment gives the player an item (Cidhna Mine's skooma): every player gets its own copy,
    plain, and every game's chat says the party received it."""
    before = check(ctx, "starting skooma counts", carry_count(ctx, REWARD), items.starting_counts, setup=True)
    try:
        ctx.console_on("", f"resetquest {REWARD_QUEST:X}")
        ctx.console_on("", f"startquest {REWARD_QUEST:X}")
        until(ctx, "[host] the favour's quest runs", lambda: ctx.quest_snapshot("", REWARD_QUEST).get("flags"),
              items.running, 10, setup=True)
        ctx.reset_quest_fragments()
        ctx.console_on("", f"setstage {REWARD_QUEST:X} {REWARD_STAGE}")
        until(ctx, "every player and copy carries one more skooma", lambda: reward_state(ctx),
              lambda row: items.reward(row["counts"], before), 15)
        check(ctx, "the copied reward is plain", party_stacks(ctx, REWARD), items.plain_reward)
        for game in GAMES:
            until(ctx, f"[{name(game)}] chat says the party received it", lambda: ctx.system_chat(game),
                  lambda lines: message(lines, "The party received Skooma", suffix=True), 10)
    finally:
        for game in GAMES:
            with cleanup(ctx):
                if (extra := count_now(ctx, game, 0x14, REWARD) - before[f"{name(game)} player"]) > 0:
                    ctx.console_on(game, f"player.removeitem {REWARD:X} {extra}")
        with cleanup(ctx):
            ctx.console_on("", f"resetquest {REWARD_QUEST:X}")
            ctx.console_on("", f"stopquest {REWARD_QUEST:X}")


def reward_state(ctx):
    counts = carry_count(ctx, REWARD)
    quest = ctx.quest_snapshot("", REWARD_QUEST)
    fragments = ctx.player_command("", {"cmd": "quest_fragments", "quest": REWARD_QUEST})
    return dict(counts=counts, stage=quest.get("stage"), flags=quest.get("flags"), fragments=fragments)


def scenario_party_quest_item(ctx, finder):
    """A Golden Claw bound to MS13 gives each player exactly one quest item."""
    check(ctx, "no player starts with the Golden Claw", carry_count(ctx, CLAW),
          lambda row: counts(row, items.everyone(0)), setup=True)
    try:
        claw = place_for_ms13(ctx, CLAW, CLAW_ALIAS)
        if finder:
            claw = until(ctx, "[guest] the claw lies in its world", lambda: loose_of(ctx, "client", CLAW),
                         inventory.has_ref, 10, setup=True)[0]
        ctx.player_command(finder, {"cmd": "activate", "object": claw})
        everyone_has(ctx, CLAW, None, 1, "the Golden Claw")
        ctx.hold()
        everyone_has(ctx, CLAW, None, 1, "the Golden Claw, still one a moment later")
    finally:
        with cleanup(ctx):
            ctx.console_on("", f"resetquest {CLAW_QUEST:X}")
        for game in GAMES:
            with cleanup(ctx):
                if (claws := count_now(ctx, game, 0x14, CLAW)) > 0:
                    ctx.console_on(game, f"player.removeitem {CLAW:X} {claws}")
                for ref in loose_of(ctx, game, CLAW):
                    if ref >> 24 == 0xFF:
                        ctx.console_on(game, f"{ref:X}.disable")
                        ctx.console_on(game, f"{ref:X}.markfordelete")


def scenario_party_quest_item_host(ctx):
    scenario_party_quest_item(ctx, "")


def scenario_party_quest_item_guest(ctx):
    scenario_party_quest_item(ctx, "client")


BUCKET = 0x747FB  # Bucket02a: a plain misc item
JOURNAL_ALIAS, ALIAS_EXTRA = 16, 136  # MS13's ArvelsJournal alias (not a quest object); ExtraAliasInstanceArray


def place_for_ms13(ctx, item, alias):
    ctx.console_on("", f"resetquest {CLAW_QUEST:X}")
    ctx.console_on("", f"setstage {CLAW_QUEST:X} 10")
    until(ctx, "[host] MS13 runs", lambda: ctx.quest_stage("", CLAW_QUEST),
          lambda stage: equals(stage, 10, "MS13 stage"), 10, setup=True)
    before = set(ctx.world_state(""))
    ctx.console_on("", f"player.placeatme {item:X} 1")
    ref = until(ctx, f"[host] {item:X} lies in its world",
                lambda: placed_refs(ctx, "", item, before, enabled=False), inventory.has_ref, 10, setup=True)[0]
    bind_alias(ctx, CLAW_QUEST, alias, ref)
    return ref


def alias_places(ctx, item):
    return place_for_ms13(ctx, item, JOURNAL_ALIAS)


def alias_cleanup(ctx, item, lying):
    with cleanup(ctx):
        ctx.console_on("", f"resetquest {CLAW_QUEST:X}")
    items_cleanup(ctx, item, lying)


def loose_of(ctx, game, item):
    return placed_refs(ctx, game, item)


def local_counts(ctx, item):
    return dict(host=ctx.item_count("", 0x14, item), guest=ctx.item_count("client", 0x14, item))


def start_empty(ctx, item, what):
    check(ctx, f"neither player starts with {what}", local_counts(ctx, item),
          lambda row: counts(row, dict(host=0, guest=0)), setup=True)


def host_alias(ctx, holder, item):
    stacks = ctx.expect_stack_extra("", holder, item, ALIAS_EXTRA)
    sample(ctx, f"[host] {holder:X} holds {item:X} with its alias", stacks)


def scenario_alias_item_guest_drops(ctx):
    """The guest drops and recovers the alias's bucket before a host script removes it."""
    # hand-written: the second pickup restores the same MS13 alias for the recorded RemoveItem check.
    start_empty(ctx, BUCKET, "a bucket")
    lying = {game: set(loose_of(ctx, game, BUCKET)) for game in GAMES}

    def loose(game):
        return sorted(set(loose_of(ctx, game, BUCKET)) - lying[game])

    def pickup(lap):
        twin = until(ctx, "[guest] the bucket lies in its world", lambda: loose("client"), inventory.has_ref, 10)[0]
        ctx.player_command("client", {"cmd": "activate", "object": twin})
        until(ctx, f"every player carries one after the guest {lap}", lambda: carry_count(ctx, BUCKET),
              lambda row: counts(row, items.everyone(1)), 10)
        host_alias(ctx, 0x14, BUCKET)
        until(ctx, "[guest] the bucket is gone", lambda: loose("client"), lambda row: equals(row, [], "loose"), 10)

    try:
        ref = alias_places(ctx, BUCKET)
        pickup("picks it up")
        ctx.player_command("client", {"cmd": "drop", "item": BUCKET})
        until(ctx, "nobody carries the bucket", lambda: carry_count(ctx, BUCKET),
              lambda row: counts(row, items.everyone(0)), 10)
        until(ctx, f"[host] the alias's own reference {ref:X} lies in its world", lambda: loose(""),
              lambda row: equals(row, [ref], "loose buckets"), 10)
        pickup("picks it up again")
        ctx.console_on("", f"player.removeitem {BUCKET:X} 1")
        until(ctx, "host RemoveItem clears the bucket from both players and copies", lambda: carry_count(ctx, BUCKET),
              lambda row: counts(row, items.everyone(0)), 5)
    finally:
        alias_cleanup(ctx, BUCKET, lying)


def scenario_arvels_journal_guest_loots(ctx):
    """Taking Arvel's journal and Golden Claw advances MS13 and tags both items for both players."""
    # hand-written: one guest Take All moves both MS13 aliases in the recorded Golden Claw scene.
    ctx.needs_save("LateOutsideHelgen")
    journal = 0x39654
    start_empty(ctx, journal, "Arvel's Journal")
    start_empty(ctx, CLAW, "the Golden Claw")

    def journals():
        return {label: dict(count=ctx.item_count(game, 0x14, journal), stacks=item_stacks(ctx, game, 0x14, journal))
                for label, game in (("host", ""), ("guest", "client"))}

    try:
        for stage in (10, 30):
            ctx.console_on("", f"setstage {CLAW_QUEST:X} {stage}")
            with observing(f"preparing MS13 stage {stage}"):
                ctx.expect(f"{CLAW_QUEST:X}", "stage", value=[stage], seconds=10)
        ctx.stage({"npcs": [{"name": "arvel", "ref": 0x39655, "frozen": False}],
                   "players": {"host": {"near": "arvel", "gap": 150}, "guest": {"near": "arvel", "gap": 150, "bearing": 90}}})
        ctx.console_on("", "39655.setghost 0")  # MS13's web package ghosts him (PF_MS13ArvelWebForcegreetPack)
        ctx.kill("arvel")
        ctx.take("client", "arvel")
        ctx.expect(f"{CLAW_QUEST:X}", "stage", value=[40], seconds=10)
        ctx.expect(f"{CLAW:X}", "party_tag", seconds=5)
        until(ctx, "both local players carry one [Q] Arvel's Journal", journals, items.journal, 10)
        host_alias(ctx, 0x14, journal)
    finally:
        with cleanup(ctx):
            ctx.unstage()
        for game in GAMES:
            for item in (journal, CLAW):
                with cleanup(ctx):
                    if (held := count_now(ctx, game, 0x14, item)) > 0:
                        ctx.console_on(game, f"player.removeitem {item:X} {held}")


def scenario_alias_key_taken(ctx, taker):
    """A key a quest alias holds, taken from a chest: every player carries [Q], the host's player's with the alias."""
    chest, lying = SMALL_CHEST, {game: set(loose_keys(ctx, game)) for game in ("", "client")}
    before = ctx.container_items("", chest)
    held = {item: count_now(ctx, taker, 0x14, item) for item in before}
    try:
        ref = alias_places(ctx, KEY)
        ctx.script_call("", "ObjectReference", "AddItem", [{"form": ref}, 1, True], on=chest)
        key_in_chest(ctx, chest)
        host_alias(ctx, chest, KEY)
        ctx.take_all(taker, chest)
        all_carry(ctx, 1, f"the {name(taker)}'s player took it out")
        ctx.hold()
        all_carry(ctx, 1, "still one a moment later")
        host_alias(ctx, 0x14, KEY)
    finally:
        alias_cleanup(ctx, KEY, lying)
        with cleanup(ctx):
            remove_stored_key(ctx, chest)
        for item, count in before.items():
            with cleanup(ctx):
                if (taken := count_now(ctx, taker, 0x14, item) - held[item]) > 0:
                    ctx.console_on(taker, f"player.removeitem {item:X} {taken}")
                    ctx.console_on("", f"{chest:X}.additem {item:X} {min(taken, count)}")


SWORD = 0x12EB7  # Iron Sword
SWORD_TAGGED = "[Q] Iron Sword"
BELETHOR = "00013BA1"
BARTER = "BarterMenu"
BARTER_LISTS = "_root.Menu_mc.InventoryLists_mc"


def barter_trade(ctx, game, merchant, category, wanted):
    """That game's player opens barter with the merchant, picks the category ((whose, name): the list names the merchant
    and then the player above each one's categories), then the entry named `wanted`, and trades one (E; the quantity
    slider, if shown, accepted)."""
    place_before(ctx, game, merchant, 110)
    ctx.player_script_call(game, "Actor", "ShowBarterMenu", on=merchant)
    lists = BARTER_LISTS + ".currentState"
    until(ctx, f"[{name(game)}] barter's categories take input", lambda: ctx.menu_var(game, BARTER, lists),
          lambda state: container.lists(state, (1,)), 10)
    select_category(ctx, game, category)
    ctx.tap_key(game, MENU_RIGHT_KEY)
    until(ctx, f"[{name(game)}] barter's items take input", lambda: ctx.menu_var(game, BARTER, lists),
          lambda state: container.lists(state, (2,)), 10)
    ctx.select_entry(game, BARTER, BARTER_LISTS + ".ItemsList", wanted)
    offer = until(ctx, f"[{name(game)}] the item card shows {wanted} with its price",
                  lambda: trade_card(ctx, game), lambda row: items.card(row, wanted), 10)
    sample(ctx, f"[{name(game)}] before the trade key", trade_fields(ctx, game) | offer)
    ctx.tap_key(game, ACTIVATE_KEY)
    prompt = check(ctx, f"[{name(game)}] quantity prompt",
                   ctx.menu_var(game, BARTER, "_root.Menu_mc.ItemCard_mc.QuantityMenu_mc._visible"), menus.quantity)
    if prompt:
        ctx.tap_key(game, 0x1C)
    after = barter_gates(ctx, game) if prompt else trade_fields(ctx, game, quantity=prompt) | trade_card(ctx, game)
    sample(ctx, f"[{name(game)}] after the trade key",
           dict(menus=open_menus(ctx, game), gates=after, hud=ctx.hud_messages(game)[-6:], gold=ctx.carried_gold()))


def select_category(ctx, game, category):
    categories = BARTER_LISTS + ".CategoriesList"
    try:
        count = menus.list_length(ctx.menu_var(game, BARTER, categories + ".entryList.length"))
    except Missing as error:
        raise Inconclusive(f"[{name(game)}] barter categories: {error}") from error
    names = [ctx.menu_var(game, BARTER, f"{categories}.entryList.{i}.text") for i in range(count)]
    check(ctx, f"[{name(game)}] barter offers {category}", names, lambda row: items.category_shown(row, category))
    index = items.category_index(names, category)

    def cursor():
        return ctx.menu_var(game, BARTER, categories + ".selectedIndex")

    try:
        selected = inventory.number(cursor(), "category highlight")
    except Missing as error:
        raise Inconclusive(str(error)) from error
    for _ in range(len(names) + 1):
        if selected == index:
            return
        ctx.tap_key(game, DOWN_KEY if selected < index else UP_KEY)
        selected = until(ctx, f"[{name(game)}] the category highlight moves", cursor,
                         lambda row: menus.highlight_moved(row, selected), 5)
    if selected != index:
        raise ctx.failure(f"barter category {index} never selected, last highlight {selected}")


def trade_card(ctx, game):
    card = "_root.Menu_mc.ItemCard_mc.itemInfo"
    return dict(card=ctx.menu_var(game, BARTER, card + ".name"), price=ctx.menu_var(game, BARTER, card + ".value"))


def trade_fields(ctx, game, *, quantity=None):
    items_path = BARTER_LISTS + ".ItemsList"
    card = "_root.Menu_mc.ItemCard_mc"
    paths = dict(faded_in="_root.Menu_mc.bFadedIn", lists_state=BARTER_LISTS + ".currentState",
                 disable_input=items_path + ".disableInput", disable_selection=items_path + ".disableSelection",
                 selected=items_path + ".selectedIndex", entry=items_path + ".selectedEntry.text",
                 entry_enabled=items_path + ".selectedEntry.enabled", card_shown=card + "._visible",
                 vendor_gold="_root.Menu_mc.iVendorGold")
    if quantity is None:
        quantity = ctx.menu_var(game, BARTER, card + ".QuantityMenu_mc._visible")
    return dict({key: ctx.menu_var(game, BARTER, path) for key, path in paths.items()}, quantity=quantity)


def barter_gates(ctx, game):
    """What BarterMenu's item press depends on (ItemMenu's handleInput / onItemSelect): faded in, the list taking input
    and selection, the highlighted entry enabled and the item card showing it."""
    return trade_fields(ctx, game) | trade_card(ctx, game)


def player_name(ctx, game):
    return ctx.player_command(game, {"cmd": "form", "form": 0x14}).get("name", "")


def close_barter(ctx, game):
    if BARTER in ctx.menus(game):
        ctx.tap_key(game, TAB_KEY)
        until(ctx, f"[{name(game)}] barter closes", lambda: open_menus(ctx, game),
              lambda row: menu_state(row, BARTER, False), 5)


def tagged_sword(stack):
    return stack["name"] == SWORD_TAGGED


def scenario_party_item_sold(ctx, seller, buyer=None):
    """Sell the party sword, then buy it back from the same merchant."""
    buyer = other(seller) if buyer is None else buyer
    npc, _, copy = ctx.spawn_host_npc(BELETHOR, restrained=True)
    start_golds = None
    try:
        before = purses(ctx, setup=True)
        check(ctx, f"nobody starts with {SWORD_TAGGED}", party_stacks(ctx, SWORD),
              lambda row: counts(items.named_stacks(row, tagged_sword), items.everyone(0)), setup=True)
        start_golds = before
        ctx.set_party_gold(max(start_golds[""], 5000))
        # Avoid a raw deal prompt on a sale above the merchant's starting gold.
        ctx.console_on("", f"{npc:X}.additem f 1000")
        ctx.player_command(seller, {"cmd": "give_item", "item": SWORD, "name": SWORD_TAGGED})
        everyone_has(ctx, SWORD, tagged_sword, 1, SWORD_TAGGED)
        purse = purses(ctx)[""]
        barter_trade(ctx, seller, copy if seller else npc, (player_name(ctx, seller), "WEAPONS"), SWORD_TAGGED)
        everyone_has(ctx, SWORD, tagged_sword, 0, f"{SWORD_TAGGED} after the {name(seller)} sold it")
        until(ctx, "the purse holds the sale's price", ctx.carried_gold, lambda row: items.sale(row, purse), 10)
        close_barter(ctx, seller)
        barter_trade(ctx, buyer, copy if buyer else npc, ("Belethor", "WEAPONS"), SWORD_TAGGED)
        everyone_has(ctx, SWORD, tagged_sword, 1, f"{SWORD_TAGGED} after the {name(buyer)} bought it back")
        until(ctx, "[host] the merchant holds no sword after the buy-back",
              lambda: item_stacks(ctx, "", npc, SWORD), items.merchant_empty, 5)
    finally:
        restore_shop(ctx, npc, start_golds)


def restore_shop(ctx, npc, start_golds):
    if start_golds is None:  # Blocked before changing the purses or giving a sword.
        with cleanup(ctx):
            ctx.remove_host_npc(npc)
        return
    for game in GAMES:
        with cleanup(ctx):
            try:
                close_barter(ctx, game)
            except GameCrash:
                raise
            except TestFailure as error:
                log(f"cleanup: {error}")
                ctx.menu(game, BARTER, show=False)
    for game in GAMES:
        with cleanup(ctx):
            swords = items.stack_count(item_stacks(ctx, game, 0x14, SWORD), tagged_sword)
            if swords > 0:
                try:
                    ctx.player_command(game, {"cmd": "store", "item": SWORD, "count": swords, "container": 0})
                except GameCrash:
                    raise
                except TestFailure:
                    ctx.console_on(game, f"player.removeitem {SWORD:X} {swords}")
    with cleanup(ctx):
        ctx.remove_host_npc(npc)
    with cleanup(ctx):
        ctx.set_golds(start_golds)


def scenario_party_item_sold_host(ctx):
    scenario_party_item_sold(ctx, "")


def scenario_party_item_sold_guest(ctx):
    scenario_party_item_sold(ctx, "client")


def scenario_party_item_bought_back_guest(ctx):
    scenario_party_item_sold(ctx, "client", "client")


# Ingun's "Few and Far Between": FFR04PlayerScript on FFR04PlayerAlias filters Nightshade, Deathbell and Nirnroot and,
# from stage 20, sets FFR04NightshadeCount to Game.GetPlayer().GetItemCount (FFR04QuestScript).
INGUN_QUEST, NIGHTSHADE, NIGHTSHADE_COUNT = 0x53308, 0x2F44C, 0xFE699


def scenario_guest_items_reach_quest_count(ctx):
    """The guest picks up Nightshade lying before it while Ingun's quest gathers it: the host's player alias hears it,
    run for the guest, and the quest's count reads the guest's (the host's player carrying none). Its drop counts down."""
    # hand-written: driven through the MCP first (inventory-changes.md, "A guest's items heard by the player's aliases")
    lying = {game: set(loose_of(ctx, game, NIGHTSHADE)) for game in GAMES}

    def count():
        value = ctx.global_value("", NIGHTSHADE_COUNT)
        copy = ctx.player_copy("")
        return {"global": value, "copy": ctx.item_count("", copy, NIGHTSHADE) if copy else None}

    start_empty(ctx, NIGHTSHADE, "Nightshade")
    try:
        ctx.console_on("", f"setstage {INGUN_QUEST:X} 20")
        until(ctx, "[host] Ingun's quest gathers", lambda: ctx.quest_stage("", INGUN_QUEST),
              lambda stage: equals(stage, 20, "stage"), 10, setup=True)
        ctx.console_on("", f"player.placeatme {NIGHTSHADE:X} 1")
        root = until(ctx, "[guest] the Nightshade lies in its world",
                     lambda: sorted(set(loose_of(ctx, "client", NIGHTSHADE)) - lying["client"]),
                     inventory.has_ref, 10, setup=True)[0]
        ctx.player_command("client", {"cmd": "activate", "object": root})
        until(ctx, "[host] the quest counts the guest's Nightshade", count, lambda r: items.quest_count(r, 1), 10)
        ctx.player_command("client", {"cmd": "drop", "item": NIGHTSHADE, "plain": True})
        until(ctx, "[host] the quest counts the guest's drop", count, lambda r: items.quest_count(r, 0), 10)
    finally:
        items_cleanup(ctx, NIGHTSHADE, lying)
        with cleanup(ctx):
            ctx.console_on("", "set FFR04NightshadeCount to 0")


# WIRemoveItem02 and 05 (story manager node 18967, on the player's drop): their Item alias is filled from the event
# with the dropped reference, their Bystander by conditions (Orgnar's voice fits both).
DROP_QUESTS, ORGNAR, IRON_DAGGER = (0x18965, 0x35B67), "13479", 0x1397E


def quest_takes_drop(ctx, freeze):
    """The host's drop beside Orgnar that a drop quest notices; `freeze`: Orgnar held before he picks it up."""
    # A drop quest that ran waits 288 game hours (its node's reset): the baseline save has run none.
    ctx.retry(BASELINE_SAVE)
    ctx.name_players()
    for game in ("", "client"):
        if held := count_now(ctx, game, 0x14, IRON_DAGGER):
            ctx.console_on(game, f"player.removeitem {IRON_DAGGER:X} {held}")
    ctx.console_on("", "set WIEventChance to 100")
    ctx.console_on("", "set WINextRemoveItem to 0")
    ctx.stage({"npcs": [{"name": "bystander", "base": ORGNAR, "frozen": False}]})
    ctx.stage({"players": {"host": {"near": "bystander", "gap": 150}}})
    dagger = ctx.drop_item("host", f"{IRON_DAGGER:X}", "dagger")["host"]

    def aliases():
        return {str(quest): [list(binding) for binding in ctx.quest_snapshot("", quest)["aliases"].values()]
                for quest in DROP_QUESTS}

    row = until(ctx, f"a drop quest's Item alias holds the dagger {dagger:X}",
                aliases, lambda row: items.holds_drop(row, dagger), 10, setup=True)
    quest = items.drop_quest(row, dagger)
    if freeze:
        ctx.freeze("", "bystander")
    return quest


def drop_quest_cleanup(ctx):
    with cleanup(ctx):
        ctx.unstage()
    for quest in DROP_QUESTS:
        with cleanup(ctx):
            ctx.console_on("", f"stopquest {quest:X}")
    with cleanup(ctx):
        ctx.console_on("", "set WIEventChance to 30")
    for game in GAMES:
        with cleanup(ctx):
            if held := count_now(ctx, game, 0x14, IRON_DAGGER):
                ctx.console_on(game, f"player.removeitem {IRON_DAGGER:X} {held}")


def owner_and_copy(ctx, game):
    viewer = other(game)
    form = ctx.player_copy(viewer)
    return dict(owner=ctx.item_count(game, 0x14, IRON_DAGGER),
                copy=ctx.item_count(viewer, form, IRON_DAGGER) if form is not None else None)


def daggers(ctx):
    return (f"host's player {ctx.item_count('', 0x14, IRON_DAGGER)}, its copy of the guest "
            f"{ctx.item_count('', ctx.player_copy(''), IRON_DAGGER)}, guest's player {ctx.item_count('client', 0x14, IRON_DAGGER)}")


def scenario_dropped_item_guest_takes(ctx):
    """The host drops a dagger beside a bystander, whose drop quest's alias takes it; the guest picks it up: the
    guest's own, no party item (inventory-changes.md, "A player's drop a quest takes")."""
    # hand-written: played through the MCP first (2026-12-06), the bystander frozen so the guest's pickup comes first
    try:
        quest_takes_drop(ctx, freeze=True)
        ctx.stage({"players": {"guest": {"near": "dagger", "gap": 100}}})
        ctx.use("client", "dagger")
        until(ctx, "the guest and its copy on the host carry the dagger", lambda: owner_and_copy(ctx, "client"),
              lambda row: counts(row, dict(owner=1, copy=1)), 10)
        # A party item would land on the host in the frame the guest copy's count changes.
        check(ctx, "the dagger belongs to the guest alone", local_counts(ctx, IRON_DAGGER),
              lambda row: counts(row, dict(host=0, guest=1)))
    finally:
        drop_quest_cleanup(ctx)


def scenario_dropped_item_handed_back(ctx):
    """The host drops a dagger beside a bystander, who picks it up and hands it back (WIRemoveItem02's script): the
    host's own again, the guest gets no copy as a story gift."""
    # hand-written: played through the MCP first (2026-12-06)
    try:
        check(ctx, "WIRemoveItem02 must take the drop for a hand-back", quest_takes_drop(ctx, freeze=False),
              lambda quest: equals(quest, DROP_QUESTS[0], "drop quest"), setup=True)
        # The host's change and the gift leave in order. Wait for the copy before ruling out a gift.
        until(ctx, "the host and the guest's copy carry the dagger again", lambda: owner_and_copy(ctx, ""),
              lambda row: counts(row, dict(owner=1, copy=1)), 30)
        check(ctx, "the guest received no story gift", ctx.item_count("client", 0x14, IRON_DAGGER),
              lambda n: equals(n, 0, "guest daggers"))
    finally:
        drop_quest_cleanup(ctx)


def items_cleanup(ctx, item, lying):
    """Each player's carried `item` removed, and the loose ones not `lying` before gone."""
    for game in GAMES:
        with cleanup(ctx):
            if (held := count_now(ctx, game, 0x14, item)) > 0:
                ctx.console_on(game, f"player.removeitem {item:X} {held}")
        with cleanup(ctx):
            for ref in set(loose_of(ctx, game, item)) - lying[game]:
                ctx.console_on(game, f"{ref:X}.disable")
                ctx.console_on(game, f"{ref:X}.markfordelete")
