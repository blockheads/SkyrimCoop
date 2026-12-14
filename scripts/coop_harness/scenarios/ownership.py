"""What the party owns (docs/design/party-model.md, "Items"): a room, a house or a horse bought by one player is every
player's. Each scenario has a player buy it the way a player does, then checks the owner on both games and that the
other player uses it as its own: no crime, sleeping in the owned bed, taking from the house's containers, riding."""
from ..actions import dialogue
from ..actions.physics import place_before
from ..actions.inventory import count_now, open_menus, purses, wait_count
from ..checks import chest, inventory, ownership
from ..checks.dialogue import input_problems
from ..checks.inventory import equals, menu_state
from ..common import (
    BANNERED_MARE,
    ESCAPE_KEY,
    HOME_CELL,
    HULDA,
    PLAYER_BASE,
    RENT_ROOM_NO_GOLD_INFO,
    RENT_ROOM_TOPIC,
    TAKE_ALL_KEY,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from .crime import bounty

PLAYER_FACTION = 0xDB1
SLEEP_MENU = "Sleep/Wait Menu"
DRAGONSREACH = "WhiterunDragonsreach"
BREEZEHOME, BREEZEHOME_CELL, BREEZEHOME_KEY = "WhiterunBreezehome", 0x165A8, 0x93B08
BREEZEHOME_DOOR_OUTSIDE = 0x1A6F9  # its front door, on Whiterun's side (locked: requires the key)
PROVENTUS = 0x1A67D  # Whiterun's steward (Proventus Avenicci's reference)
HOUSE_WHITERUN_TOPIC, HOUSE_TAKE_IT_TOPIC = 0xA7B19, 0xA7B18
HOUSE_LINES = (0xA7B31, 0xA7B32)  # the topic's lines (Skyrim.esm INFO records)
HOUSE_PURCHASE = 0xA7B33
WHITERUN_JARLS = (0x1A677, 0x1A6A1)  # Balgruuf, Vignar: HousePurchase's Jarl aliases
HOUSE_PRICE = 5000  # HPWhiterun
SKULVAR = 0x1A69C  # Whiterun's stablemaster (Skulvar Sable-Hilt's reference)
BUY_HORSE_TOPIC, BUY_HORSE_YES_TOPIC = 0x68CBA, 0x68CB6
HORSE_PRICE = 1000  # HorseCost
PLAYER_HORSE_FACTION = 0x68D78


def other(buyer):
    return "" if buyer == "client" else "client"


def name(game):
    return game or "host"


def guest_copy(ctx, npc):
    session = ctx.host_npc_state(npc).get("session_id")
    if type(session) is not int:
        raise Inconclusive(f"no session id for actor {npc:X}")
    return ctx.copy_of("client", session)


def talk(ctx, buyer, npc):
    """Approach the host's NPC or the guest's copy, then open the topic list."""
    target = npc if not buyer else guest_copy(ctx, npc)
    place_before(ctx, buyer, target, 110)
    until(ctx, f"[{name(buyer)}] takes input", lambda: dialogue.input_state(ctx, buyer), input_problems, 10, setup=True)
    dialogue.talk(ctx, buyer, target)
    dialogue.wait_list(ctx, buyer)
    return target


def owner(ctx, game, form):
    return ctx.player_command(game, {"cmd": "form", "form": form}).get("owner")


def wait_owner(ctx, game, form, expected, what):
    until(ctx, f"[{name(game)}] {what} {form:X} is owned by {expected:X}", lambda: owner(ctx, game, form),
          lambda value: equals(value, expected, "owner"), 10)


def owned_on_both(ctx, form, expected, what):
    for game in ("", "client"):
        wait_owner(ctx, game, form, expected, what)


def sleeps_in(ctx, game, bed):
    """Activate the bed and verify the real sleep menu opened before getting up."""
    place_before(ctx, game, bed, 90)
    ctx.activate_on(game, bed)
    try:
        until(ctx, f"[{name(game)}] sleeping in {bed:X} opens the sleep menu", lambda: open_menus(ctx, game),
              lambda menus: menu_state(menus, SLEEP_MENU, True), 10)
    finally:
        with cleanup(ctx):
            if SLEEP_MENU in ctx.menus(game):
                ctx.tap_key(game, ESCAPE_KEY)
                until(ctx, f"[{name(game)}] the sleep menu closes", lambda: open_menus(ctx, game),
                      lambda menus: menu_state(menus, SLEEP_MENU, False), 5)
    until(ctx, f"[{name(game)}] the player gets up", lambda: dialogue.input_state(ctx, game), input_problems, 15)


def no_crime(ctx, before, what):
    check(ctx, f"[host] no bounty for {what}", dict(before=before, after=bounty(ctx)), ownership.bounty)


def rents_room(ctx, buyer):
    """One player rents Hulda's room. The other uses the bed without a crime."""
    user = other(buyer)
    start = purses(ctx, setup=True)
    npc, _, _ = ctx.spawn_host_npc(HULDA, restrained=True)
    bed = bed_owner = None
    try:
        party = max(start[""], 10)
        ctx.set_party_gold(party)
        bed = ctx.script_var("", npc, "RentRoomScript", "Bed")
        if type(bed) is not int or not bed:
            raise Inconclusive("Hulda has no bed to rent")
        bed_owner = owner(ctx, "", bed)
        if type(bed_owner) is not int:
            raise Inconclusive("rental bed's original owner unavailable")
        rent_from_hulda(ctx, buyer, npc)
        purses(ctx, "only the renter paid for the room, once", {buyer: party - 10, user: party})
        wait_owner(ctx, "", bed, PLAYER_BASE, "the rented bed")
        ctx.close_dialogues()
        ctx.both_go(BANNERED_MARE)
        owned_on_both(ctx, bed, PLAYER_BASE, "the rented bed")
        before = bounty(ctx)
        sleeps_in(ctx, user, bed)
        no_crime(ctx, before, f"[{name(user)}] sleeping in the room")
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
        with cleanup(ctx):
            if type(bed_owner) is int and bed_owner != PLAYER_BASE:
                ctx.player_command("", {"cmd": "crime", "action": "set_owner", "target": bed, "owner": bed_owner})
        with cleanup(ctx):
            if ctx.player_cell("") != ctx.load_home("")["cell"]:
                ctx.both_go(HOME_CELL)
        with cleanup(ctx):
            ctx.remove_host_npc(npc)
        with cleanup(ctx):
            ctx.set_golds(start, wait=False)


def rent_from_hulda(ctx, buyer, npc):
    target = talk(ctx, buyer, npc)
    if buyer:
        info = until(ctx, "[host] its list has rent a room", lambda: ctx.info_shown("", RENT_ROOM_TOPIC),
                     lambda value: inventory.gained(value, 0), 30)
        check(ctx, "Hulda offers the paid line", info, lambda value: ownership.rental_line(value, RENT_ROOM_NO_GOLD_INFO))
        ctx.client_shows_hosts_list("with the host's line for rent a room")
    ctx.pick_with_keys(buyer, RENT_ROOM_TOPIC)
    if buyer:
        dialogue.says(ctx, info)
        dialogue.wait_voice(ctx, "client", target, playing=True, seconds=5)
        dialogue.wait_list(ctx, "client")
        ctx.client_shows_hosts_list("after the pick")


def world_refs(ctx, game):
    rows = ctx.player_command(game, {"cmd": "world_state"}).get("references")
    if not isinstance(rows, list):
        raise Inconclusive(f"[{name(game)}] no world references")
    return {r["id"]: r for r in rows}


def buys_house(ctx, buyer):
    """Buy Breezehome from Proventus and have the other player use its key, container and bed."""
    user = other(buyer)
    start = purses(ctx, setup=True)
    keys = {game: count_now(ctx, game, 0x14, BREEZEHOME_KEY) for game in ("", "client")}
    started = not ctx.console_number("", f"getquestrunning {HOUSE_PURCHASE:X}")
    cell_owner = None
    try:
        ctx.both_go(BREEZEHOME)
        cell_owner = owner(ctx, "", BREEZEHOME_CELL)
        if type(cell_owner) is not int:
            raise Inconclusive("Breezehome's original owner unavailable")
        sample(ctx, "Breezehome before purchase", dict(host=cell_owner, guest=owner(ctx, "client", BREEZEHOME_CELL)))
        prepare_steward(ctx, started)
        buy_from_steward(ctx, buyer, start[""])
        enter_breezehome(ctx, user)
        use_breezehome(ctx, user)
        owned_on_both(ctx, BREEZEHOME_CELL, PLAYER_FACTION, "Breezehome")
    finally:
        restore_house(ctx, cell_owner, started, keys, start)


def prepare_steward(ctx, started):
    ctx.both_go(DRAGONSREACH)
    # QASmoke's coc start lacks HousePurchase. Wait for the alias before setting the Jarl's favour.
    if started:
        ctx.console_on("", f"startquest {HOUSE_PURCHASE:X}")
        def whiterun_lines():
            lines = ctx.console_on("", f"sqv {HOUSE_PURCHASE:X}")
            return [line for line in lines if "WhiterunJarl" in line] if lines is not None else None

        until(ctx, "[host] HousePurchase fills its Whiterun Jarl", whiterun_lines, ownership.jarl, 15, setup=True)

    def steward():
        actor = ctx.actor_state("", PROVENTUS)
        return dict(furniture=(actor.get("ai") or {}).get("furniture"),
                    has_3d=(actor.get("placement") or {}).get("has_3d"))

    until(ctx, "[host] Proventus sits", steward, ownership.seated, 30, setup=True)
    for jarl in WHITERUN_JARLS:
        ctx.console_on("", f"{jarl:08X}.setrelationshiprank player 2")


def house_lines(ctx, buyer):
    """Retain both possible line conditions and responses as seen before the pick."""
    character = ctx.other_player(ctx.actors_on("")) if buyer else 0x14
    rows = {}
    for info in HOUSE_LINES:
        conditions = ctx.game("").rpc({"cmd": "info_conditions", "info": info, "speaker": PROVENTUS,
                                       "player": character}) if character else None
        rows[f"{info:X}"] = dict(conditions=conditions, responses={
            name(game): dict(line=ctx.game(game).rpc({"cmd": "info_responses", "info": info}),
                             form=ctx.game(game).rpc({"cmd": "form", "form": info})) for game in ("", "client")})
    sample(ctx, f"{name(buyer)} house dialogue conditions", rows)


def buy_from_steward(ctx, buyer, gold):
    ctx.set_party_gold(gold + HOUSE_PRICE)
    talk(ctx, buyer, PROVENTUS)
    house_lines(ctx, buyer)
    ctx.pick_with_keys(buyer, HOUSE_WHITERUN_TOPIC)
    dialogue.option(ctx, buyer, HOUSE_TAKE_IT_TOPIC, seconds=30)
    ctx.pick_with_keys(buyer, HOUSE_TAKE_IT_TOPIC)
    purses(ctx, "only the buyer paid for the house, once", {buyer: gold, other(buyer): gold + HOUSE_PRICE})
    ctx.close_dialogues()
    wait_owner(ctx, "", BREEZEHOME_CELL, PLAYER_FACTION, "Breezehome")
    for game in ("", "client"):
        wait_count(ctx, f"[{name(game)}] carries the Key to Breezehome", game, 0x14, BREEZEHOME_KEY, 1, 10)


def enter_breezehome(ctx, user):
    ctx.both_go("Breezehome's door", f"player.moveto {BREEZEHOME_DOOR_OUTSIDE:X}")
    outside = ctx.player_cell(user)
    if outside is None:
        raise Inconclusive("front door's exterior cell unavailable")
    ctx.travel(user, lambda: ctx.activate_on(user, BREEZEHOME_DOOR_OUTSIDE), outside)
    ctx.follows(other(user), outside)
    check(ctx, f"[{name(user)}] the front door leads to Breezehome", ctx.player_cell(user),
          lambda cell: equals(cell, BREEZEHOME_CELL, "cell"))
    state = ctx.player_command(user, {"cmd": "crime", "action": "trespass_state", "actor": 0x14})
    check(ctx, f"[{name(user)}] entered the party's house", state,
          lambda row: equals(row.get("trespass"), False, "trespassing"))


def furniture(ctx, user):
    refs = world_refs(ctx, user)
    beds, chests, names = [], [], {}
    for ref, fields in refs.items():
        if fields.get("cell") != BREEZEHOME_CELL:
            continue
        if fields.get("items"):
            chests.append(ref)
        if fields["flags"] & 0x800:  # Decorating upgrades wait disabled.
            continue
        base = fields["base"]
        if base not in names:
            names[base] = ctx.player_command(user, {"cmd": "form", "form": base}).get("name")
        if "bed" in (names[base] or "").lower():
            beds.append(ref)
    return dict(beds=beds, chests=chests, owners={ref: owner(ctx, user, ref) for ref in beds})


def reachable_chest(ctx, user, chests):
    refused = []
    for ref in sorted(chests):
        try:
            place_before(ctx, user, ref, 130)
            return ref
        except Inconclusive as error:
            if "no clear spot" not in str(error):
                raise
            refused.append(f"{ref:X}: {error}")
    raise Inconclusive(f"[{name(user)}] no spot before a Breezehome container: " + " | ".join(refused))


def use_breezehome(ctx, user):
    room = check(ctx, f"[{name(user)}] Breezehome furnishings", furniture(ctx, user), ownership.furnishings, setup=True)
    before = bounty(ctx)
    ref = reachable_chest(ctx, user, room["chests"])
    ctx.activate_on(user, ref)
    until(ctx, f"[{name(user)}] the container menu opens", lambda: open_menus(ctx, user),
          lambda row: menu_state(row, "ContainerMenu", True), 10)
    ctx.tap_key(user, TAKE_ALL_KEY)
    until(ctx, f"[{name(user)}] takes all and the menu closes", lambda: dialogue.input_state(ctx, user), input_problems, 10)
    until(ctx, "both games show the container emptied the same",
          lambda: dict(host=ctx.container_items("", ref), guest=ctx.container_items("client", ref)), chest.agreement, 10)
    no_crime(ctx, before, f"[{name(user)}] taking from the house's container")
    sleeps_in(ctx, user, room["beds"][0])
    no_crime(ctx, before, f"[{name(user)}] sleeping in the house")


def restore_house(ctx, cell_owner, started, keys, start):
    with cleanup(ctx):
        ctx.close_dialogues()
    if type(cell_owner) is int:
        with cleanup(ctx):
            if ctx.player_cell("") != BREEZEHOME_CELL:
                ctx.both_go(BREEZEHOME)
            for game in ("", "client"):
                with cleanup(ctx):
                    ctx.player_command(game, {"cmd": "crime", "action": "set_cell_owner", "owner": cell_owner})
    with cleanup(ctx):
        ctx.both_go(HOME_CELL)
    with cleanup(ctx):
        ctx.script_var("", HOUSE_PURCHASE, "HousePurchaseScript", "WhiterunHouseVar", 0)
    if started:
        with cleanup(ctx):
            ctx.console_on("", f"stopquest {HOUSE_PURCHASE:X}")
    for game, count in keys.items():
        with cleanup(ctx):
            if (have := count_now(ctx, game, 0x14, BREEZEHOME_KEY)) > count:
                ctx.console_on(game, f"player.removeitem {BREEZEHOME_KEY:X} {have - count}")
    with cleanup(ctx):
        ctx.set_golds(start, wait=False)


def ride(ctx, user, ridden):
    """That game's player gets on the horse and off again, with no bounty."""
    before = bounty(ctx)
    place_before(ctx, user, ridden, 130)
    ctx.use(user, ridden)  # a player's Activate: the mount clip plays out (the harness's activate skipped it)
    ctx.wait_seated(user)
    no_crime(ctx, before, f"[{name(user)}] riding the party's horse")
    ctx.ride_out(user, ridden)  # the stable's horse walks into its stall, where no dismount fits (mounts.md)
    ctx.get_off(user)


def buys_horse(ctx):
    """The host buys the Whiterun stable's horse from Skulvar: the horse is the party's (PlayerFaction) on both games;
    the guest's copy shows its name, its crosshair takes it, and the guest rides it with no horse-theft bounty."""
    start = purses(ctx, setup=True)
    horse = horse_owner = None
    try:
        ctx.both_go("Whiterun stables", f"player.moveto {SKULVAR:X}")
        before_refs = world_refs(ctx, "")
        buy_at_stables(ctx, start[""])
        horse = until(ctx, "[host] the bought horse is the party's",
                      lambda: [i for i, r in world_refs(ctx, "").items() if r.get("actor") and r.get("owner") == PLAYER_FACTION],
                      inventory.has_ref, 10)[0]
        horse_owner = before_refs.get(horse, {}).get("owner", 0)
        copy = guest_copy(ctx, horse)
        show_horse(ctx, horse, copy)
        place_before(ctx, "client", copy, 130)
        ctx.expect_crosshair(copy, "client")
        ride(ctx, "client", copy)
        for game, form in (("", horse), ("client", copy)):
            wait_owner(ctx, game, form, PLAYER_FACTION, "the horse")
            check(ctx, f"[{name(game)}] horse {form:X} is in the player horse faction",
                  ctx.faction_rank(game, form, PLAYER_HORSE_FACTION), ownership.horse_rank)
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
        if horse is not None:
            with cleanup(ctx):
                ctx.player_command("", {"cmd": "crime", "action": "set_owner", "target": horse, "owner": horse_owner or 0})
            with cleanup(ctx):
                ctx.console_on("", f"{horse:08X}.removefromfaction {PLAYER_HORSE_FACTION:X}")
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)
        with cleanup(ctx):
            ctx.set_golds(start, wait=False)


def buy_at_stables(ctx, gold):
    ctx.set_party_gold(gold + HORSE_PRICE)
    talk(ctx, "", SKULVAR)
    ctx.pick_with_keys("", BUY_HORSE_TOPIC)
    dialogue.option(ctx, "", BUY_HORSE_YES_TOPIC, seconds=30)
    ctx.pick_with_keys("", BUY_HORSE_YES_TOPIC)
    purses(ctx, "only the buyer paid for the horse, once", {"": gold, "client": gold + HORSE_PRICE})
    ctx.close_dialogues()


def show_horse(ctx, horse, copy):
    def names():
        return {who: ctx.player_command(game, {"cmd": "name_data", "ref": form}).get("name")
                for who, game, form in (("host", "", horse), ("guest", "client", copy))}

    until(ctx, "the guest's copy shows the bought horse's name", names, ownership.horse_names, 10)


def scenario_party_rents_room_host(ctx):
    """The host rents Hulda's room: the guest's game shows the bed owned by the player, and the guest sleeps in it."""
    rents_room(ctx, "")

def scenario_party_rents_room_guest(ctx):
    """The guest rents Hulda's room: both games show the bed owned by the player, and the host sleeps in it."""
    rents_room(ctx, "client")

def scenario_party_buys_house_host(ctx):
    """The host buys Breezehome: the guest's game shows it the party's, and the guest uses it as its own."""
    buys_house(ctx, "")

def scenario_party_buys_house_guest(ctx):
    """The guest buys Breezehome: both games show it the party's, and the host uses it as its own."""
    buys_house(ctx, "client")
