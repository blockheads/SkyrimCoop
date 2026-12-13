"""Party items (docs/re/systems/inventory-changes.md, "Party items"): an item a quest alias holds is the party's, every
player carrying a mirror named "[Q] <name>"; a drop or a store takes it from everyone, a pickup or a take gives it back
to everyone. A key or the story's gift is copied: every player gets its own, plain. Each step is checked on every
player: each game's own player and its copy of the other."""
from ..common import ACTIVATE_KEY, BASELINE_SAVE, DOWN_KEY, FORM_DELETED, FORM_DISABLED, MENU_RIGHT_KEY, SMALL_CHEST, TAB_KEY, UP_KEY
from ..errors import TestFailure
from ..utilities import log

KEY = 0x93B08  # Key to Breezehome: a key (KEYM) is copied to every player; one an alias holds is the party's
TAGGED = "[Q] Key to Breezehome"


def name(game):
    return game or "host"


def other(game):
    return "" if game == "client" else "client"


def tagged_keys(ctx, game, holder):
    return sum(st["count"] for st in ctx.item_stacks(game, holder) if st["item"] == KEY and st["name"] == TAGGED)


def carried(ctx):
    """The tagged keys each player carries on each game: {"host player": 1, "host copy": 1, ...}."""
    counts = {}
    for game in ("", "client"):
        for who, holder in (("player", 0x14), ("copy", ctx.player_copy(game))):
            if holder is not None:
                counts[f"{name(game)} {who}"] = tagged_keys(ctx, game, holder)
    return counts


def all_carry(ctx, count, step):
    try:
        ctx.wait_for(f"every player carries {count} of {TAGGED} ({step})",
                     lambda: len(now := carried(ctx)) == 4 and set(now.values()) == {count}, 10)
    except TestFailure as error:
        stacks = {f"{name(g)} {who}": [(f"{st['item']:X}", st["name"], st["count"]) for st in ctx.item_stacks(g, holder) if st["item"] == KEY]
                  for g in ("", "client") for who, holder in (("player", 0x14), ("copy", ctx.player_copy(g))) if holder is not None}
        raise ctx.failure(f"{error}: carried {carried(ctx)}; the key's stacks {stacks}") from None


def loose_keys(ctx, game):
    return [ref for ref, fields in ctx.world_state(game).items()
            if fields["base"] == KEY and not fields["flags"] & (FORM_DELETED | FORM_DISABLED)]


def plain_keys(ctx):
    """Each player's keys, none tagged allowed: {"host player": 1, ...}; a tagged one fails at once."""
    if (tagged := {who: n for who, n in carried(ctx).items() if n}):
        raise ctx.failure(f"a player carries {TAGGED}, a copied key is plain: {tagged}")
    return stacks_of(ctx, KEY, None)


def keys_are(ctx, wanted, step):
    """Each player's keys reach `wanted` ({"host player": 1, ...}; who it leaves out: any)."""
    try:
        ctx.wait_for(f"the players' keys are {wanted} ({step})",
                     lambda: all(plain_keys(ctx).get(who) == n for who, n in wanted.items()), 10)
    except TestFailure as error:
        raise ctx.failure(f"{error}: carried {plain_keys(ctx)}") from None


def scenario_party_item_moves(ctx, finder):
    """The finder gets a key: every player carries its own copy, plain, and every game's chat tells it. The other
    player drops its own: only it has none. It picks it up again: one each, nobody a second. It stores it in a chest
    and takes it out: only its own count moves."""
    keeper = other(finder)
    chest = SMALL_CHEST
    before = ctx.container_items("", chest)
    held = {item: ctx.item_count(keeper, 0x14, item) or 0 for item in before}
    lying = {game: set(loose_keys(ctx, game)) for game in ("", "client")}
    everyone = lambda n: {f"{name(g)} {who}": n for g in ("", "client") for who in ("player", "copy")}
    keeper_has = lambda n: {**everyone(1), f"{name(keeper)} player": n, f"{name(finder)} copy": n}
    try:
        if any(plain_keys(ctx).values()):
            raise ctx.failure(f"a player carries the key to begin with: {plain_keys(ctx)}")
        ctx.player_command(finder, {"cmd": "give_item", "item": KEY})
        keys_are(ctx, everyone(1), f"the {name(finder)}'s player found it")
        for game in ("", "client"):
            ctx.wait_for(f"[{name(game)}] its chat tells the party got the key",
                         lambda game=game: any("Key to Breezehome for the party" in line for line in ctx.system_chat(game)), 10)

        ctx.player_command(keeper, {"cmd": "drop", "item": KEY, "plain": True})
        keys_are(ctx, keeper_has(0), f"the {name(keeper)}'s player dropped its own")
        dropped = ctx.wait_for(f"[{name(keeper)}] the dropped key lies in its world",
                               lambda: next(iter(set(loose_keys(ctx, keeper)) - lying[keeper]), None), 10)
        ctx.player_command(keeper, {"cmd": "activate", "object": dropped})
        keys_are(ctx, everyone(1), f"the {name(keeper)}'s player picked it up again")
        ctx.hold()
        keys_are(ctx, everyone(1), "nobody got a second")

        ctx.player_command(keeper, {"cmd": "store", "item": KEY, "plain": True, "container": chest})
        keys_are(ctx, keeper_has(0), f"the {name(keeper)}'s player stored its own in the chest")
        for game in ("", "client"):
            ctx.wait_for(f"[{name(game)}] the chest holds the key",
                         lambda game=game: (ctx.item_count(game, chest, KEY) or 0) == 1, 10)
        ctx.take_all(keeper, chest)
        keys_are(ctx, everyone(1), f"the {name(keeper)}'s player took it out")
        log(f"carried: {plain_keys(ctx)}")
    finally:
        for game in ("", "client"):
            if (keys := ctx.item_count(game, 0x14, KEY) or 0) > 0:
                ctx.console_on(game, f"player.removeitem {KEY:X} {keys}")
            for ref in set(loose_keys(ctx, game)) - lying[game]:
                ctx.console_on(game, f"{ref:X}.disable")
                ctx.console_on(game, f"{ref:X}.markfordelete")
        if (stored := ctx.item_count("", chest, KEY) or 0) > 0:
            ctx.console_on("", f"{chest:X}.removeitem {KEY:X} {stored}")
        for item, count in before.items():  # what Take All took, back in the chest
            if (taken := (ctx.item_count(keeper, 0x14, item) or 0) - held[item]) > 0:
                ctx.console_on(keeper, f"player.removeitem {item:X} {taken}")
            if (missing := count - (ctx.item_count("", chest, item) or 0)) > 0:
                ctx.console_on("", f"{chest:X}.additem {item:X} {missing}")


def scenario_party_item_moves_host(ctx):
    scenario_party_item_moves(ctx, "")


def scenario_party_item_moves_guest(ctx):
    scenario_party_item_moves(ctx, "client")


# FreeformCidhnaMineA's stage 35 (Fragment_3: Game.GetPlayer().AddItem(Skooma, 1)): a fixed item. A leveled reward
# (HeartwoodMill's) can roll nothing at a low level: its AddItem ran and added nothing (2026-10-30).
REWARD = 0x57A7A  # Skooma
REWARD_QUEST, REWARD_STAGE = 0xDB851, 35
CLAW_QUEST, CLAW_ALIAS, CLAW = 0x39645, 11, 0x39647  # MS13 and its GoldenClaw alias (a quest object)


def holders(ctx):
    return [(f"{name(game)} {who}", game, holder) for game in ("", "client")
            for who, holder in (("player", 0x14), ("copy", ctx.player_copy(game))) if holder is not None]


def stacks_of(ctx, item, match):
    """{"host player": n, ...}: each player's count of the item's stacks with extra data that match (a match of None:
    every stack, plain ones too)."""
    if match is None:
        return {who: ctx.item_count(game, holder, item) or 0 for who, game, holder in holders(ctx)}
    return {who: sum(st["count"] for st in ctx.item_stacks(game, holder) if st["item"] == item and match(st))
            for who, game, holder in holders(ctx)}


def everyone_has(ctx, item, match, count, what):
    try:
        ctx.wait_for(f"every player carries {count} of {what}",
                     lambda: len(now := stacks_of(ctx, item, match)) == 4 and set(now.values()) == {count}, 15)
    except TestFailure as error:
        everything = stacks_of(ctx, item, None)
        raise ctx.failure(f"{error}: matching {stacks_of(ctx, item, match)}, of any kind {everything}") from None


def scenario_party_reward_reaches_everyone(ctx):
    """A quest's own stage fragment gives the player an item (Cidhna Mine's skooma): every player gets its own copy,
    plain, and every game's chat says the party received it."""
    before = stacks_of(ctx, REWARD, None)
    try:
        ctx.console_on("", f"resetquest {REWARD_QUEST:X}")
        ctx.console_on("", f"startquest {REWARD_QUEST:X}")
        ctx.wait_for("[host] the favour's quest runs", lambda: ctx.quest_snapshot("", REWARD_QUEST)["flags"] & 1, 10)
        ctx.reset_quest_fragments()
        ctx.console_on("", f"setstage {REWARD_QUEST:X} {REWARD_STAGE}")
        try:
            ctx.wait_for("every player and copy carries one more skooma",
                         lambda: all(n == before.get(who, 0) + 1 for who, n in stacks_of(ctx, REWARD, None).items()), 15)
        except TestFailure as error:
            raise ctx.failure(f"{error}: skooma {stacks_of(ctx, REWARD, None)} (was {before}); the quest "
                              f"{ctx.quest_snapshot('', REWARD_QUEST)}; its fragments run "
                              f"{ctx.player_command('', {'cmd': 'quest_fragments', 'quest': REWARD_QUEST})}") from None
        tagged = {who: n for who, n in stacks_of(ctx, REWARD, lambda st: st["name"].startswith("[Q] ")).items() if n}
        if tagged:
            raise ctx.failure(f"a copied reward is tagged: {tagged}")
        for game in ("", "client"):
            ctx.wait_for(f"[{name(game)}] its chat says the party received it",
                         lambda game=game: any(line.endswith("The party received Skooma") for line in ctx.system_chat(game)), 10)
    finally:
        for game in ("", "client"):
            if (extra := (ctx.item_count(game, 0x14, REWARD) or 0) - before.get(f"{name(game)} player", 0)) > 0:
                ctx.console_on(game, f"player.removeitem {REWARD:X} {extra}")
        ctx.console_on("", f"resetquest {REWARD_QUEST:X}")
        ctx.console_on("", f"stopquest {REWARD_QUEST:X}")


def scenario_party_quest_item(ctx, finder):
    """The finder picks up the Golden Claw while MS13's GoldenClaw alias holds it (a quest object, so a quest item):
    every player carries one claw, as the engine's quest item on the finder's game, and never more."""
    try:
        if any(stacks_of(ctx, CLAW, None).values()):
            raise ctx.failure("a player carries the Golden Claw to begin with")
        ctx.console_on("", f"resetquest {CLAW_QUEST:X}")
        ctx.console_on("", f"setstage {CLAW_QUEST:X} 10")
        ctx.wait_for("[host] MS13 runs", lambda: ctx.quest_stage("", CLAW_QUEST) == 10, 10)
        # A claw lying before the host's player, held by the quest's alias as the barrow's is.
        before = set(ctx.world_state(""))
        ctx.console_on("", f"player.placeatme {CLAW:X} 1")
        claw = ctx.wait_for("[host] the claw lies in its world", lambda: next(
            (r for r, f in ctx.world_state("").items() if r not in before and f["base"] == CLAW), None), 10)
        ctx.player_command("", {"cmd": "quest_force_alias", "quest": CLAW_QUEST, "alias": CLAW_ALIAS, "ref": claw})
        ctx.wait_for(f"[host] MS13's GoldenClaw alias holds {claw:X}",
                     lambda: ctx.quest_snapshot("", CLAW_QUEST)["aliases"].get(CLAW_ALIAS, (0,))[0] == claw, 5)
        target = claw if finder == "" else ctx.wait_for("[client] the claw lies in its world",
                                                        lambda: next((r for r, f in ctx.world_state("client").items()
                                                                      if f["base"] == CLAW and not f["flags"] & (FORM_DELETED | FORM_DISABLED)), None), 10)
        ctx.player_command(finder, {"cmd": "activate", "object": target})
        everyone_has(ctx, CLAW, None, 1, "the Golden Claw")
        ctx.hold()
        everyone_has(ctx, CLAW, None, 1, "the Golden Claw, still one a moment later")
        log(f"claws: {stacks_of(ctx, CLAW, None)}")
    finally:
        ctx.console_on("", f"resetquest {CLAW_QUEST:X}")
        for game in ("", "client"):
            if (claws := ctx.item_count(game, 0x14, CLAW) or 0) > 0:
                ctx.console_on(game, f"player.removeitem {CLAW:X} {claws}")
            for ref, fields in ctx.world_state(game).items():
                if fields["base"] == CLAW and ref >> 24 == 0xFF and not fields["flags"] & (FORM_DELETED | FORM_DISABLED):
                    ctx.console_on(game, f"{ref:X}.disable")
                    ctx.console_on(game, f"{ref:X}.markfordelete")


def scenario_party_quest_item_host(ctx):
    scenario_party_quest_item(ctx, "")


def scenario_party_quest_item_guest(ctx):
    scenario_party_quest_item(ctx, "client")


BUCKET = 0x747FB  # Bucket02a: a plain misc item
JOURNAL_ALIAS, ALIAS_EXTRA = 16, 136  # MS13's ArvelsJournal alias (not a quest object); ExtraAliasInstanceArray


def alias_places(ctx, item):
    """MS13 runs, its journal alias holding an `item` placed before the host's player: the reference."""
    ctx.console_on("", f"resetquest {CLAW_QUEST:X}")
    ctx.console_on("", f"setstage {CLAW_QUEST:X} 10")
    ctx.wait_for("[host] MS13 runs", lambda: ctx.quest_stage("", CLAW_QUEST) == 10, 10)
    before = set(ctx.world_state(""))
    ctx.console_on("", f"player.placeatme {item:X} 1")
    ref = ctx.wait_for("[host] the item lies in its world", lambda: next(
        (r for r, f in ctx.world_state("").items() if r not in before and f["base"] == item), None), 10)
    ctx.player_command("", {"cmd": "quest_force_alias", "quest": CLAW_QUEST, "alias": JOURNAL_ALIAS, "ref": ref})
    ctx.wait_for(f"[host] MS13's alias holds {ref:X}",
                 lambda: ctx.quest_snapshot("", CLAW_QUEST)["aliases"].get(JOURNAL_ALIAS, (0,))[0] == ref, 5)
    return ref


def alias_cleanup(ctx, item, lying):
    ctx.console_on("", f"resetquest {CLAW_QUEST:X}")
    items_cleanup(ctx, item, lying)


def loose_of(ctx, game, item):
    return [ref for ref, fields in ctx.world_state(game).items()
            if fields["base"] == item and not fields["flags"] & (FORM_DELETED | FORM_DISABLED)]


def carry_count(ctx, item):
    """Each player and copy's count of the item: {"host player": n, "host copy": n, ...}."""
    return {f"{name(game)} {who}": ctx.item_count(game, holder, item) or 0
            for game in ("", "client") for who, holder in (("player", 0x14), ("copy", ctx.player_copy(game))) if holder is not None}


def scenario_alias_item_guest_drops(ctx):
    """The guest picks up, drops and picks up again an item a quest alias holds: the party's each time, the host's
    player holding the real one, alias and all, and the alias's own reference lying in the world between."""
    item = BUCKET
    for game in ("", "client"):
        if ctx.item_count(game, 0x14, item):
            raise ctx.failure(f"[{name(game)}] its player carries the bucket to begin with")
    lying = {game: set(loose_of(ctx, game, item)) for game in ("", "client")}
    try:
        ref = alias_places(ctx, item)
        for lap in ("picks it up", "picks it up again"):
            twin = ctx.wait_for("[client] the item lies in its world",
                                lambda: next(iter(set(loose_of(ctx, "client", item)) - lying["client"]), None), 10)
            ctx.player_command("client", {"cmd": "activate", "object": twin})
            ctx.wait_for(f"every player carries one after the guest {lap}", lambda: set(carry_count(ctx, item).values()) == {1}, 10)
            ctx.expect_stack_extra("", 0x14, item, ALIAS_EXTRA)
            ctx.wait_for("[client] it lies there no more", lambda: not set(loose_of(ctx, "client", item)) - lying["client"], 10)
            if lap == "picks it up":
                ctx.player_command("client", {"cmd": "drop", "item": item})  # its "[Q]" stack, as the inventory's Drop
                ctx.wait_for("nobody carries it", lambda: set(carry_count(ctx, item).values()) == {0}, 10)
                ctx.wait_for(f"[host] the alias's own reference {ref:X} lies in its world",
                             lambda: set(loose_of(ctx, "", item)) - lying[""] == {ref}, 10)
    finally:
        alias_cleanup(ctx, item, lying)


def scenario_arvels_journal_guest_loots(ctx):
    """The guest loots Arvel's body: his journal (MS13's ArvelsJournal alias, not a quest object) is the party's, every
    player carrying "[Q] Arvel's Journal" and the host's player the real one, alias and all (review of PR #118)."""
    ctx.needs_save("LateOutsideHelgen")
    journal = 0x39654
    games = ("", "client")
    for game in games:
        held = ctx.item_count(game, 0x14, journal)
        if held != 0:
            raise ctx.failure(f"[{name(game)}] expected no Arvel's Journal before looting, observed {held!r}")

    def carries_journal(game):
        if ctx.item_count(game, 0x14, journal) != 1:
            return False
        stacks = [(st["count"], st["name"]) for st in ctx.item_stacks(game, 0x14) if st["item"] == journal]
        return stacks == [(1, "[Q] Arvel's Journal")]

    try:
        ctx.console_on("", f"setstage {CLAW_QUEST:X} 30")
        ctx.stage({"npcs": [{"name": "arvel", "ref": 0x39655, "frozen": False}],
                   "players": {"host": {"near": "arvel", "gap": 150}, "guest": {"near": "arvel", "gap": 150, "bearing": 90}}})
        ctx.console_on("", "39655.setghost 0")  # MS13's web package ghosts him (PF_MS13ArvelWebForcegreetPack)
        ctx.kill("arvel")
        ctx.take("client", "arvel")
        ctx.wait_for("both local players carry one [Q] Arvel's Journal",
                     lambda: all(carries_journal(game) for game in games), 10)
        ctx.expect_stack_extra("", 0x14, journal, ALIAS_EXTRA)
    finally:
        ctx.unstage()
        for game in games:
            if (held := ctx.item_count(game, 0x14, journal) or 0) > 0:
                ctx.console_on(game, f"player.removeitem {journal:X} {held}")


def scenario_alias_key_taken(ctx, taker):
    """A key a quest alias holds, taken from a chest: every player carries [Q], the host's player's with the alias."""
    chest, lying = SMALL_CHEST, {game: set(loose_keys(ctx, game)) for game in ("", "client")}
    before, held = ctx.container_items("", chest), {}
    held = {item: ctx.item_count(taker, 0x14, item) or 0 for item in before}
    try:
        ref = alias_places(ctx, KEY)
        ctx.script_call("", "ObjectReference", "AddItem", [{"form": ref}, 1, True], on=chest)
        for game in ("", "client"):
            ctx.wait_for(f"[{name(game)}] the chest holds the key", lambda game=game: (ctx.item_count(game, chest, KEY) or 0) == 1, 10)
        ctx.expect_stack_extra("", chest, KEY, ALIAS_EXTRA)
        ctx.take_all(taker, chest)
        all_carry(ctx, 1, f"the {name(taker)}'s player took it out")
        ctx.hold()
        all_carry(ctx, 1, "still one a moment later")
        ctx.expect_stack_extra("", 0x14, KEY, ALIAS_EXTRA)
    finally:
        alias_cleanup(ctx, KEY, lying)
        if (stored := ctx.item_count("", chest, KEY) or 0) > 0:
            ctx.console_on("", f"{chest:X}.removeitem {KEY:X} {stored}")
        for item, count in before.items():
            if (taken := (ctx.item_count(taker, 0x14, item) or 0) - held[item]) > 0:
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
    ctx.place_before(game, merchant, 110)
    ctx.player_script_call(game, "Actor", "ShowBarterMenu", on=merchant)
    ctx.wait_for(f"[{name(game)}] barter's categories take input",
                 lambda: ctx.menu_var(game, BARTER, BARTER_LISTS + ".currentState") == 1, 10)
    categories = BARTER_LISTS + ".CategoriesList"
    count = int(ctx.menu_var(game, BARTER, categories + ".entryList.length") or 0)
    names = [ctx.menu_var(game, BARTER, f"{categories}.entryList.{i}.text") for i in range(count)]
    log(f"[{name(game)}] barter's categories: {names}")
    index = names.index(category[0]) + names[names.index(category[0]):].index(category[1])
    for _ in range(count + 1):
        if (selected := ctx.menu_var(game, BARTER, categories + ".selectedIndex")) == index:
            break
        ctx.tap_key(game, DOWN_KEY if selected < index else UP_KEY)
        ctx.wait_for(f"[{name(game)}] the category highlight moves", lambda: ctx.menu_var(game, BARTER, categories + ".selectedIndex") != selected, 5)
    ctx.tap_key(game, MENU_RIGHT_KEY)  # D: categories -> items
    ctx.wait_for(f"[{name(game)}] barter's items take input", lambda: ctx.menu_var(game, BARTER, BARTER_LISTS + ".currentState") == 2, 10)
    ctx.select_entry(game, BARTER, BARTER_LISTS + ".ItemsList", wanted)
    card = "_root.Menu_mc.ItemCard_mc.itemInfo"
    ctx.wait_for(f"[{name(game)}] the item card shows {wanted} with its price",
                 lambda: wanted in str(ctx.menu_var(game, BARTER, card + ".name") or "") and (ctx.menu_var(game, BARTER, card + ".value") or 0) > 0, 10)
    log(f"[{name(game)}] before the trade key: {barter_gates(ctx, game)}")
    ctx.tap_key(game, ACTIVATE_KEY)
    if ctx.menu_var(game, BARTER, "_root.Menu_mc.ItemCard_mc.QuantityMenu_mc._visible"):
        ctx.tap_key(game, 0x1C)
    log(f"[{name(game)}] after the trade key: menus {ctx.menus(game)}, lists state "
        f"{ctx.menu_var(game, BARTER, BARTER_LISTS + '.currentState')}, selected "
        f"{ctx.menu_var(game, BARTER, BARTER_LISTS + '.ItemsList.selectedEntry.text')}, quantity menu "
        f"{ctx.menu_var(game, BARTER, '_root.Menu_mc.ItemCard_mc.QuantityMenu_mc._visible')}, HUD {ctx.hud_messages(game)[-3:]}")


def barter_gates(ctx, game):
    """What BarterMenu's item press depends on (ItemMenu's handleInput / onItemSelect): faded in, the list taking input
    and selection, the highlighted entry enabled and the item card showing it."""
    value = lambda path: ctx.menu_var(game, BARTER, path)
    items = BARTER_LISTS + ".ItemsList"
    return {"faded_in": value("_root.Menu_mc.bFadedIn"), "lists_state": value(BARTER_LISTS + ".currentState"),
            "disable_input": value(items + ".disableInput"), "disable_selection": value(items + ".disableSelection"),
            "selected": value(items + ".selectedIndex"), "entry": value(items + ".selectedEntry.text"),
            "entry_enabled": value(items + ".selectedEntry.enabled"), "card": value("_root.Menu_mc.ItemCard_mc.itemInfo.name"),
            "card_shown": value("_root.Menu_mc.ItemCard_mc._visible"), "quantity": value("_root.Menu_mc.ItemCard_mc.QuantityMenu_mc._visible"),
            # BarterMenu.onQuantityMenuSelect: a sale above the merchant's gold asks to confirm a raw deal first.
            "vendor_gold": value("_root.Menu_mc.iVendorGold"), "price": value("_root.Menu_mc.ItemCard_mc.itemInfo.value")}


def player_name(ctx, game):
    return ctx.player_command(game, {"cmd": "form", "form": 0x14}).get("name", "")


def close_barter(ctx, game):
    if BARTER in ctx.menus(game):
        ctx.tap_key(game, TAB_KEY)
        ctx.wait_for(f"[{name(game)}] barter closes", lambda: BARTER not in ctx.menus(game), 5)


def scenario_party_item_sold(ctx, seller, buyer=None):
    """The seller sells the party's sword to a merchant: no player carries it, and the party's purse holds the price.
    The buyer (the other player by default) buys it back from the same merchant: every player carries it again, and the
    host's merchant holds none."""
    buyer = other(seller) if buyer is None else buyer
    tagged = lambda st: st["name"] == SWORD_TAGGED
    npc, _, copy = ctx.spawn_host_npc(BELETHOR, restrained=True)
    gold = ctx.party_gold()
    start_golds = ctx.player_golds()
    try:
        if any(stacks_of(ctx, SWORD, tagged).values()):
            raise ctx.failure(f"a player carries {SWORD_TAGGED} to begin with: {stacks_of(ctx, SWORD, tagged)}")
        ctx.set_party_gold(max(gold, 5000))
        # A merchant spawned here carries a few gold: a sale above it asks for a raw deal first (BarterMenu.as).
        ctx.console_on("", f"{npc:X}.additem f 1000")
        ctx.player_command(seller, {"cmd": "give_item", "item": SWORD, "name": SWORD_TAGGED})
        everyone_has(ctx, SWORD, tagged, 1, SWORD_TAGGED)
        purse = ctx.party_gold()
        barter_trade(ctx, seller, copy if seller else npc, (player_name(ctx, seller), "WEAPONS"), SWORD_TAGGED)
        try:
            everyone_has(ctx, SWORD, tagged, 0, f"{SWORD_TAGGED} (the {name(seller)}'s player sold it)")
        except TestFailure as error:
            raise ctx.failure(f"{error}; the seller's HUD since {ctx.hud_messages(seller)[-6:]}, menus {ctx.menus(seller)}, "
                              f"after the press {barter_gates(ctx, seller)}, the purse {ctx.party_gold()} (was {purse})") from None
        ctx.wait_for("the purse holds the sale's price", lambda: ctx.party_gold() > purse, 10)
        close_barter(ctx, seller)
        barter_trade(ctx, buyer, copy if buyer else npc, ("Belethor", "WEAPONS"), SWORD_TAGGED)
        everyone_has(ctx, SWORD, tagged, 1, f"{SWORD_TAGGED} (the {name(buyer)}'s player bought it back)")
        merchant_has = lambda: sum(st["count"] for st in ctx.item_stacks("", npc) if st["item"] == SWORD)
        ctx.wait_for("[host] the merchant holds no sword after the buy-back", lambda: merchant_has() == 0, 5)
    finally:
        for game in ("", "client"):
            try:
                close_barter(ctx, game)
            except TestFailure as error:
                log(f"cleanup: {error}; menus {ctx.menus(game)}")
                ctx.player_command(game, {"cmd": "menu", "name": BARTER, "show": False})
        for game in ("", "client"):
            if (swords := sum(st["count"] for st in ctx.item_stacks(game, 0x14) if st["item"] == SWORD and tagged(st))) > 0:
                try:
                    ctx.player_command(game, {"cmd": "store", "item": SWORD, "count": swords, "container": 0})
                except TestFailure:
                    ctx.console_on(game, f"player.removeitem {SWORD:X} {swords}")
        ctx.remove_host_npc(npc)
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
    count = lambda: ctx.global_value("", NIGHTSHADE_COUNT)
    lying = {game: set(loose_of(ctx, game, NIGHTSHADE)) for game in ("", "client")}
    try:
        for game in ("", "client"):
            if ctx.item_count(game, 0x14, NIGHTSHADE):
                raise ctx.failure(f"[{name(game)}] its player carries Nightshade to begin with")
        ctx.console_on("", f"setstage {INGUN_QUEST:X} 20")
        ctx.wait_for("[host] Ingun's quest gathers", lambda: ctx.quest_stage("", INGUN_QUEST) == 20, 10)
        ctx.console_on("", f"player.placeatme {NIGHTSHADE:X} 1")
        root = ctx.wait_for("[client] the Nightshade lies in its world",
                            lambda: next(iter(set(loose_of(ctx, "client", NIGHTSHADE)) - lying["client"]), None), 10)
        ctx.player_command("client", {"cmd": "activate", "object": root})
        try:
            ctx.wait_for("[host] the quest counts the guest's Nightshade", lambda: count() == 1, 10)
        except TestFailure as error:
            raise ctx.failure(f"{error}: it reads {count()}; the guest's copy carries "
                              f"{ctx.item_count('', ctx.player_copy(''), NIGHTSHADE)}") from None
        ctx.player_command("client", {"cmd": "drop", "item": NIGHTSHADE, "plain": True})
        ctx.wait_for("[host] the quest counts the guest's drop", lambda: count() == 0, 10)
    finally:
        items_cleanup(ctx, NIGHTSHADE, lying)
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
        if held := ctx.item_count(game, 0x14, IRON_DAGGER) or 0:
            ctx.console_on(game, f"player.removeitem {IRON_DAGGER:X} {held}")
    ctx.console_on("", "set WIEventChance to 100")
    ctx.console_on("", "set WINextRemoveItem to 0")
    ctx.stage({"npcs": [{"name": "bystander", "base": ORGNAR, "frozen": False}]})
    ctx.stage({"players": {"host": {"near": "bystander", "gap": 150}}})
    dagger = ctx.drop_item("host", f"{IRON_DAGGER:X}", "dagger")["host"]
    holds = lambda quest: (dagger, "Item") in ctx.quest_snapshot("", quest)["aliases"].values()
    quest = ctx.wait_for(f"a drop quest's Item alias holds the dagger {dagger:X}",
                         lambda: next((quest for quest in DROP_QUESTS if holds(quest)), None), 10)
    if freeze:
        ctx.freeze("", "bystander")
    return quest


def drop_quest_cleanup(ctx):
    ctx.unstage()
    for quest in DROP_QUESTS:
        ctx.console_on("", f"stopquest {quest:X}")
    ctx.console_on("", "set WIEventChance to 30")
    for game in ("", "client"):
        if held := ctx.item_count(game, 0x14, IRON_DAGGER) or 0:
            ctx.console_on(game, f"player.removeitem {IRON_DAGGER:X} {held}")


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
        ctx.wait_for("the guest and its copy on the host carry the dagger",
                     lambda: ctx.item_count("client", 0x14, IRON_DAGGER) == 1 and ctx.item_count("", ctx.player_copy(""), IRON_DAGGER) == 1,
                     10, explain=lambda: daggers(ctx))
        # A party item's real stack lands on the host's player in the frame its copy's count changes.
        if ctx.item_count("", 0x14, IRON_DAGGER) or ctx.item_count("client", 0x14, IRON_DAGGER) != 1:
            raise ctx.failure(f"the dagger became the party's, not the guest's own: {daggers(ctx)}")
    finally:
        drop_quest_cleanup(ctx)


def scenario_dropped_item_handed_back(ctx):
    """The host drops a dagger beside a bystander, who picks it up and hands it back (WIRemoveItem02's script): the
    host's own again, the guest gets no copy as a story gift."""
    # hand-written: played through the MCP first (2026-12-06)
    try:
        if quest_takes_drop(ctx, freeze=False) != DROP_QUESTS[0]:
            raise ctx.failure("WIRemoveItem05 took the drop, not 02: its bystander keeps the item")
        # The host's change and a gift leave in order: the guest's copy of the host shows the one, the gift came or never will.
        ctx.wait_for("the host's player and the guest's copy of it carry the dagger again",
                     lambda: ctx.item_count("", 0x14, IRON_DAGGER) == 1 and ctx.item_count("client", ctx.player_copy("client"), IRON_DAGGER) == 1,
                     30, explain=lambda: daggers(ctx))
        if ctx.item_count("client", 0x14, IRON_DAGGER):
            raise ctx.failure(f"the guest got a copy of the host's own dagger as a story gift: {daggers(ctx)}")
    finally:
        drop_quest_cleanup(ctx)


def items_cleanup(ctx, item, lying):
    """Each player's carried `item` removed, and the loose ones not `lying` before gone."""
    for game in ("", "client"):
        if (held := ctx.item_count(game, 0x14, item) or 0) > 0:
            ctx.console_on(game, f"player.removeitem {item:X} {held}")
        for ref in set(loose_of(ctx, game, item)) - lying[game]:
            ctx.console_on(game, f"{ref:X}.disable")
            ctx.console_on(game, f"{ref:X}.markfordelete")
