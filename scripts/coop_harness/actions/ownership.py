"""What one player buys is the party's (docs/design/party-model.md, "Items"): a room, a house and a horse.

A player buys each the way a player does, from the seller's list. The other player then uses it as its own."""
from contextlib import contextmanager

from .actors import host_npc
from . import dialogue, expectations
from .inventory import bags, count_now, wait_menu
from .mounts import body, world
from .world import menu_hours
from ..checks import chest, inventory, items, ownership
from ..checks.dialogue import input_problems
from ..checks.inventory import equals
from ..checks.world import slider
from ..common import (
    BANNERED_MARE, ESCAPE_KEY, HOME_CELL, HULDA, INSTANCE, PLAYER_BASE, PLAYER_FACTION, PLAYER_HORSE_FACTION,
    RENT_ROOM_NO_GOLD_INFO, RENT_ROOM_TOPIC, SWEETROLL, TAKE_ALL_KEY,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, observing, until

SLEEP_MENU = "Sleep/Wait Menu"
ROOM_PRICE, HOUSE_PRICE, HORSE_PRICE = 10, 5000, 1000  # Hulda's, HPWhiterun, HorseCost
DRAGONSREACH = "WhiterunDragonsreach"
BREEZEHOME, BREEZEHOME_CELL, BREEZEHOME_KEY = "WhiterunBreezehome", 0x165A8, 0x93B08
BREEZEHOME_DOOR_OUTSIDE = 0x1A6F9  # its locked front door, on Whiterun's side
PROVENTUS = 0x1A67D  # Whiterun's steward
HOUSE_WHITERUN_TOPIC, HOUSE_TAKE_IT_TOPIC = 0xA7B19, 0xA7B18
HOUSE_PURCHASE = 0xA7B33
ALCHEMY_LAB, LAB_SATCHEL = 0xE4EC8, 0x109E0D  # Breezehome's upgrade, hidden until bought, and its ingredients
WHITERUN_JARLS = (0x1A677, 0x1A6A1)  # Balgruuf, Vignar: HousePurchase's Jarl aliases
SKULVAR = 0x1A69C  # Whiterun's stablemaster
BUY_HORSE_TOPIC, BUY_HORSE_YES_TOPIC = 0x68CBA, 0x68CB6


@contextmanager
def room_to_rent(ctx):
    """Hulda beside the party at home, and her real room at the Bannered Mare unrented."""
    purses = ctx.player_golds()
    with host_npc(ctx, HULDA, restrained=True) as (npc, _, _):
        bed = bed_owner = None
        try:
            bed = ctx.script_var("", npc, "RentRoomScript", "Bed")
            bed_owner = owner(ctx, "host", bed) if type(bed) is int and bed else None
            check(ctx, "Hulda has a room nobody rents", dict(bed=bed, owner=bed_owner),
                  lambda row: ownership.for_sale(row["owner"], PLAYER_BASE), setup=True)
            ctx.set_party_gold(max(purses[""], ROOM_PRICE))
            yield Room(ctx, npc, bed)
        finally:
            with cleanup(ctx):
                ctx.close_dialogues()
            with cleanup(ctx):
                if type(bed_owner) is int and bed_owner != PLAYER_BASE:
                    ctx.crime_command("", "set_owner", target=bed, owner=bed_owner)
            with cleanup(ctx):
                if ctx.player_cell("") != ctx.load_home("")["cell"]:
                    ctx.both_go(HOME_CELL)
            with cleanup(ctx):
                ctx.set_golds(purses, wait=False)


@contextmanager
def breezehome_for_sale(ctx):
    """Whiterun's Jarl lets the Dragonborn buy Breezehome. The party stands before his steward with the money."""
    purses = ctx.player_golds()
    started = not ctx.console_number("", f"getquestrunning {HOUSE_PURCHASE:X}")
    cell_owner = None
    try:
        ctx.both_go(BREEZEHOME)
        owners = {who: owner(ctx, who, BREEZEHOME_CELL) for who in INSTANCE}
        cell_owner = check(ctx, "Breezehome is not the party's yet", owners,
                           lambda row: [p for who in row for p in ownership.for_sale(row[who], PLAYER_FACTION)],
                           setup=True)["host"]
        ctx.both_go(DRAGONSREACH)
        prepare_steward(ctx, started)
        ctx.set_party_gold(purses[""] + HOUSE_PRICE)
        yield House(ctx)
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
        if type(cell_owner) is int:
            with cleanup(ctx):
                if ctx.player_cell("") != BREEZEHOME_CELL:
                    ctx.both_go(BREEZEHOME)
                for game in INSTANCE.values():
                    with cleanup(ctx):
                        ctx.crime_command(game, "set_cell_owner", owner=cell_owner)
                with cleanup(ctx):
                    ctx.console_on("host", f"{ALCHEMY_LAB:X}.disable")
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)
        with cleanup(ctx):
            ctx.script_var("", HOUSE_PURCHASE, "HousePurchaseScript", "WhiterunHouseVar", 0)
        if started:
            with cleanup(ctx):
                ctx.console_on("", f"stopquest {HOUSE_PURCHASE:X}")
        with cleanup(ctx):
            ctx.set_golds(purses, wait=False)


@contextmanager
def whiterun_stables(ctx):
    """The party at Skulvar's stables with the price of his horse."""
    purses = ctx.player_golds()
    stables = None
    try:
        ctx.both_go("Whiterun stables", f"player.moveto {SKULVAR:X}")
        ctx.set_party_gold(purses[""] + HORSE_PRICE)
        stables = Stables(ctx)
        yield stables
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)  # the stall has no room for a dismount (mounts.md). A ridden horse comes along.
        with cleanup(ctx):
            if body(world(ctx, "client"), 0x14)["riding"]:
                ctx.get_off("client")
        if stables and stables.horse is not None:
            with cleanup(ctx):
                stables.give_horse_back()
        with cleanup(ctx):
            ctx.set_golds(purses, wait=False)


class Purchase:
    """One price out of both purses, and no bounty for using what it bought."""
    price = 0

    def __init__(self, ctx):
        self.ctx = ctx
        self.purses = ctx.player_golds()
        self.bounty = ctx.party_bounty()

    def expect_price_split(self):
        self.ctx.wait_golds(f"each player paid half of the {self.price} gold, once",
                            inventory.after_payment(self.purses, self.price))

    def expect_no_bounty(self):
        check(self.ctx, "using it raised no bounty on either game",
              dict(before=self.bounty, after=self.ctx.party_bounty()), ownership.no_new_bounty)

    def expect_owner(self, form, party, what, games=tuple(INSTANCE)):
        until(self.ctx, f"{what} is the party's", lambda: {who: owner(self.ctx, who, form) for who in games},
              lambda row: inventory.counts(row, dict.fromkeys(games, party)), 10)


class Room(Purchase):
    price = ROOM_PRICE

    def __init__(self, ctx, hulda, bed):
        super().__init__(ctx)
        self.hulda, self.bed = hulda, bed

    def host_talks_to_hulda(self):
        talk(self.ctx, "host", self.hulda)

    def expect_room_offered(self):
        """With gold in the purse Hulda offers the room, not her "come back with the coin" line."""
        until(self.ctx, "Hulda offers the paid line", lambda: self.ctx.info_shown("", RENT_ROOM_TOPIC),
              lambda info: ownership.rental_line(info, RENT_ROOM_NO_GOLD_INFO), 30)

    def host_rents(self):
        self.ctx.pick_with_keys("", RENT_ROOM_TOPIC)
        self.expect_owner(self.bed, PLAYER_BASE, "the rented bed", games=("host",))
        self.ctx.close_dialogues()

    def party_goes_to_inn(self):
        self.ctx.both_go(BANNERED_MARE)

    def expect_partys_bed(self):
        self.expect_owner(self.bed, PLAYER_BASE, "the rented bed")

    def guest_sleeps(self):
        sleeps_in(self.ctx, "guest", self.bed)


class House(Purchase):
    price = HOUSE_PRICE

    def __init__(self, ctx):
        super().__init__(ctx)
        self.steward = self.answer = self.room = None

    def guest_talks_to_steward(self):
        self.steward = talk(self.ctx, "guest", PROVENTUS)

    def expect_guest_sees_hosts_list(self):
        dialogue.wait_list(self.ctx, "client")
        self.ctx.client_shows_hosts_list("in the steward's conversation")

    def guest_asks_about_house(self):
        self.answer = until(self.ctx, "[host] its list has the house",
                            lambda: self.ctx.info_shown("", HOUSE_WHITERUN_TOPIC),
                            lambda info: inventory.gained(info, 0), 30)
        self.ctx.pick_with_keys("client", HOUSE_WHITERUN_TOPIC)

    def expect_both_hear_answer(self):
        dialogue.says(self.ctx, self.answer)
        dialogue.wait_voice(self.ctx, "client", self.steward, playing=True, seconds=5)

    def guest_buys(self):
        dialogue.option(self.ctx, "client", HOUSE_TAKE_IT_TOPIC, seconds=30)
        self.ctx.pick_with_keys("client", HOUSE_TAKE_IT_TOPIC)
        self.expect_owner(BREEZEHOME_CELL, PLAYER_FACTION, "Breezehome", games=("host",))
        self.ctx.close_dialogues()

    def expect_key_for_everyone(self):
        until(self.ctx, "each player has one Key to Breezehome", lambda: bags(self.ctx, BREEZEHOME_KEY),
              lambda row: items.held(row, host=1, guest=1), 10)

    def host_unlocks_front_door(self):
        """The locked door takes the key the guest's purchase gave the host. The guest follows."""
        ctx = self.ctx
        ctx.both_go("Breezehome's door", f"player.moveto {BREEZEHOME_DOOR_OUTSIDE:X}")
        outside = ctx.player_cell("")
        if outside is None:
            raise Inconclusive("front door's exterior cell unavailable")
        ctx.travel("", lambda: ctx.activate_on("", BREEZEHOME_DOOR_OUTSIDE), outside)
        ctx.follows("client", outside)
        check(ctx, "[host] the front door leads to Breezehome", ctx.player_cell(""),
              lambda cell: equals(cell, BREEZEHOME_CELL, "cell"))

    def expect_partys_house(self):
        self.expect_owner(BREEZEHOME_CELL, PLAYER_FACTION, "Breezehome")
        expectations.trespass(self.ctx, False, 5)

    def host_empties_container(self):
        ctx = self.ctx
        self.room = check(ctx, "[host] Breezehome furnishings", furniture(ctx), ownership.furnishings, setup=True)
        ref = reachable_chest(ctx, "", self.room["chests"])
        rolls = ctx.container_items("", ref).get(SWEETROLL, 0) + 1
        ctx.console_on("host", f"{ref:X}.additem {SWEETROLL:X} 1")
        # A guest's closed chest refreshes when it next opens, so only the host can show the stock.
        until(ctx, "[host] the container holds the added sweet roll", lambda: ctx.item_count("", ref, SWEETROLL),
              lambda count: equals(count, rolls, "sweet rolls"), 10, setup=True)
        carried = count_now(ctx, "", 0x14, SWEETROLL)
        ctx.activate_on("", ref)
        wait_menu(ctx, "", "ContainerMenu", True, 10, description="[host] the container menu opens")
        ctx.tap_key("", TAKE_ALL_KEY)
        until(ctx, "[host] takes all and the menu closes", lambda: dialogue.input_state(ctx, ""), input_problems, 10)
        until(ctx, "[host] carries the container's sweet rolls", lambda: ctx.item_count("", 0x14, SWEETROLL),
              lambda count: equals(count, carried + rolls, "sweet rolls"), 10)
        until(ctx, "both games show the container empty",
              lambda: {who: ctx.container_items(game, ref) for who, game in INSTANCE.items()},
              lambda row: chest.item_differences(row["host"], {}, "host", "empty") + chest.agreement(row), 10)

    def host_sleeps(self):
        sleeps_in(self.ctx, "host", self.room["beds"][0])

    def expect_new_furniture_filled(self):
        """The steward's script shows a bought upgrade. Its satchel was filled as the house loaded, still hidden."""
        self.ctx.console_on("host", f"{ALCHEMY_LAB:X}.enable")
        until(self.ctx, "both games show the laboratory's ingredients",
              lambda: {who: self.ctx.container_items(game, LAB_SATCHEL) for who, game in INSTANCE.items()},
              lambda row: ([] if row["host"] else ["none on the host"]) + chest.agreement(row), 10)


class Stables(Purchase):
    price = HORSE_PRICE

    def __init__(self, ctx):
        super().__init__(ctx)
        self.owners = {ref: row.get("owner") for ref, row in world_refs(ctx).items() if row.get("actor")}
        self.horse = self.copy = None

    def host_buys_horse(self):
        ctx = self.ctx
        talk(ctx, "host", SKULVAR)
        ctx.pick_with_keys("", BUY_HORSE_TOPIC)
        dialogue.option(ctx, "", BUY_HORSE_YES_TOPIC, seconds=30)
        ctx.pick_with_keys("", BUY_HORSE_YES_TOPIC)

        def sold():
            actors = {ref: row.get("owner") for ref, row in world_refs(ctx).items() if row.get("actor")}
            return [ref for ref, owner in actors.items() if owner == PLAYER_FACTION != self.owners.get(ref)]

        self.horse = until(ctx, "[host] Skulvar's horse changes hands", sold, inventory.has_ref, 10)[0]
        self.copy = guest_copy(ctx, self.horse)
        ctx.name_handle("horse", {"host": self.horse, "guest": self.copy})
        ctx.close_dialogues()

    def expect_partys_horse(self):
        def standing():
            return {who: dict(owner=owner(self.ctx, who, form),
                              rank=self.ctx.faction_rank(INSTANCE[who], form, PLAYER_HORSE_FACTION))
                    for who, form in (("host", self.horse), ("guest", self.copy))}

        until(self.ctx, "both games have the horse as the party's", standing,
              lambda rows: ownership.partys_horse(rows, PLAYER_FACTION), 10)

    def expect_name_on_both_games(self):
        def names():
            return {who: self.ctx.player_command(INSTANCE[who], {"cmd": "name_data", "ref": form}).get("name")
                    for who, form in (("host", self.horse), ("guest", self.copy))}

        until(self.ctx, "the guest's copy shows the bought horse's name", names, ownership.horse_names, 10)

    def guest_aims_at_horse(self):
        """Standing at the horse, the guest's crosshair takes it."""
        self.ctx.place_before("client", self.copy, 130)
        self.ctx.expect_crosshair("horse", "client")

    def guest_gets_on(self):
        """A player's Activate, once. The mount clip plays out."""
        self.ctx.use("client", "horse")
        self.ctx.wait_seated("client")

    def expect_guest_riding(self):
        self.ctx.passenger_seated("client", "horse")

    def give_horse_back(self):
        ctx = self.ctx
        with cleanup(ctx):
            ctx.crime_command("", "set_owner", target=self.horse, owner=self.owners.get(self.horse) or 0)
        with cleanup(ctx):
            ctx.console_on("", f"{self.horse:08X}.removefromfaction {PLAYER_HORSE_FACTION:X}")
        ctx.release_host_npc(self.horse)


def guest_copy(ctx, npc):
    session = ctx.host_npc_state(npc).get("session_id")
    if type(session) is not int:
        raise Inconclusive(f"no session id for actor {npc:X}")
    return ctx.copy_of("client", session)


def talk(ctx, who, npc):
    """Approach the host's NPC or the guest's copy, then open the topic list."""
    game = INSTANCE[who]
    target = npc if who == "host" else guest_copy(ctx, npc)
    ctx.place_before(game, target, 110)
    until(ctx, f"[{who}] takes input", lambda: dialogue.input_state(ctx, game), input_problems, 10, setup=True)
    dialogue.activate(ctx, game, target)
    dialogue.wait_list(ctx, game)
    return target


def owner(ctx, who, form):
    return ctx.player_command(INSTANCE[who], {"cmd": "form", "form": form}).get("owner")


def sleeps_in(ctx, who, bed):
    """Activate the bed and see the real sleep menu open before getting up."""
    game = INSTANCE[who]
    ctx.place_before(game, bed, 90)
    ctx.activate_on(game, bed)
    try:
        wait_menu(ctx, game, SLEEP_MENU, True, 10, description=f"[{who}] sleeping in {bed:X} opens the sleep menu")
        # The menu takes no key before its movie has run.
        until(ctx, f"[{who}] the sleep menu has its slider", lambda: dict(hours=menu_hours(ctx, game)),
              lambda row: slider(row["hours"]), 5)
    finally:
        with cleanup(ctx):
            if SLEEP_MENU in ctx.menus(game):
                ctx.tap_key(game, ESCAPE_KEY)
                wait_menu(ctx, game, SLEEP_MENU, False, 5, description=f"[{who}] the sleep menu closes")
    until(ctx, f"[{who}] the player gets up", lambda: dialogue.input_state(ctx, game), input_problems, 15)


def world_refs(ctx):
    """Every reference of the host's loaded cells, actors too."""
    rows = ctx.player_command("", {"cmd": "world_state"}).get("references")
    if not isinstance(rows, list):
        raise Inconclusive("[host] no world references")
    return {row["id"]: row for row in rows}


def prepare_steward(ctx, started):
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


def furniture(ctx):
    """Breezehome's enabled beds and containers on the host, including empty ones."""
    beds, chests, names = [], [], {}
    for ref, fields in world_refs(ctx).items():
        if fields.get("cell") != BREEZEHOME_CELL:
            continue
        with observing(f"reference {ref:X}"):
            if fields["flags"] & 0x800:  # Decorating upgrades wait disabled, their chests filled.
                continue
            base = fields["base"]
        if fields.get("items") is not None:  # every container's row has them, an empty one's too
            chests.append(ref)
        if base not in names:
            names[base] = ctx.player_command("", {"cmd": "form", "form": base}).get("name")
        if "bed" in (names[base] or "").lower():
            beds.append(ref)
    return dict(beds=beds, chests=chests)


def reachable_chest(ctx, game, chests):
    refused = []
    for ref in sorted(chests):
        try:
            ctx.place_before(game, ref, 130)
            return ref
        except Inconclusive as error:
            if "no clear spot" not in str(error):
                raise
            refused.append(f"{ref:X}: {error}")
    raise Inconclusive(f"[{game or 'host'}] no spot before a Breezehome container: " + " | ".join(refused))
