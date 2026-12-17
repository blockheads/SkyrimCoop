"""Crimes staged around the test room's chest: what its witness sees, the party's bounty and the guard's arrest."""
import math
import time
from contextlib import contextmanager
from dataclasses import dataclass, field

from . import dialogue
from .actors import discard_spawn, host_actors, matches_spawn
from .chest import Chest
from .crime import setup, targets
from .expectations import GAMES
from .inventory import count_now, guest_record, open_menus, wait_count, wait_menu
from .magic import reading
from .menus import item_list
from .physics import place_before
from .travel import arrived_party
from ..checks import Missing, actors, arrest, chest, crime as rules, dialogue as talk, menus, travel
from ..checks.inventory import after_payment, balances, counts, equals, number, point
from ..common import ESCAPE_KEY, GOLD, HOME_CELL, ITEM_LISTS, LISTS_SHOWN, SMALL_CHEST, SWEETROLL, TAKE_ALL_KEY
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until

WHITERUN, GUARD, ORGNAR = 0x267EA, 0x267EE, 0x13479
WHITERUN_JAIL = 0x4A376
TOPICS = {"fine": 0x267DB, "jail": 0x267DD, "resist": 0x267DC}
MISTAKE = 0x2A37F
FINE_IN_PLACE = 0x3ADAE
LOCKPICK = 0xA
PRISON_CLOTHES = (0x13105, 0x13106)
CONTAINER_MENU, LOCK_MENU = "ContainerMenu", "Lockpicking Menu"
ROLLS, COINS = 3, 100  # what the owner keeps in the chest
PURSE = 500  # each player can pay its share of any fine here


class PartyCrime:
    """A crime the guest commits: who sees it, the bounty it brings and the fine that ends it."""

    def __init__(self, ctx, witness, guest, spawned=None):
        self.ctx, self.witness, self.guest = ctx, witness, guest
        self.charged, self.hold = {}, WHITERUN
        self.spawned = spawned if spawned is not None else []

    def snapshot_purses(self):
        return self.ctx.player_golds()

    def expect_party_charged(self, *, seconds=10):
        """The host's witnesses put one hold's bounty on the party and both games show it. Returns the fine."""
        def read():
            rows = self.ctx.party_bounty()
            return rows if rules.total(rows["host"]) else dict(rows, seen=sight(self.ctx, self.witness, self.guest))

        rows = until(self.ctx, "both games hold the party's new bounty", read, rules.agreed, seconds)
        check(self.ctx, "one hold charges the crime", rows["host"], rules.one_fine)
        self.charged = rows["host"]
        check(self.ctx, "Whiterun charges the crime", self.charged,
              lambda ledger: rules.at_least(sum(ledger.get(f"{self.hold:X}", ())), 1, "Whiterun bounty"))
        return rules.total(self.charged)

    def expect_no_charge(self):
        watch(self.ctx, "nobody charges the party", self.ctx.party_bounty,
              lambda rows: rules.both(rows, rules.uncharged), 2)

    def guest_pays_fine(self, *, away_from_fight=False):
        """The guest selects the guard's fine. The host runs the topic script."""
        ctx = self.ctx
        home = ctx.player_cell("")
        if away_from_fight:
            ctx.put_player("", ctx.stage_spot())
        guard = spawn_npc(ctx, GUARD, self.spawned)
        copy = npc_copy(ctx, guard)
        if away_from_fight:
            place_before(ctx, "", guard, 120, bearing=20)
        else:
            place_before(ctx, "client", copy, 120, bearing=20)
        ctx.console_on("", f"{guard:X}.setangle z 0")
        # This guard arrived after the crime and received no witness alarm (40076).
        check(ctx, "the guard greets the party", ctx.force_greet("", guard),
              lambda started: equals(started, True, "greeting"), setup=True)
        arrest = Arrest(ctx, guard, copy, self.guest, 0, home)
        choices = arrest.expect_dialogue_on_both()
        arrest.guest_picks("fine")
        if any(topic == TOPICS["fine"] and info == FINE_IN_PLACE for topic, info, _ in choices):
            ctx.expect_conversation_over()
            check(ctx, "the party stays in the room", {who: ctx.player_cell(game) for who, game in GAMES},
                  lambda rows: counts(rows, dict(host=home, guest=home)))
        else:
            arrest.expect_party_released_by_guard()
            ctx.both_go(HOME_CELL)
            self.guest = guest_body(ctx)

    def expect_fine_split(self, purses, fine):
        check(self.ctx, "the fine is large enough to split", fine, lambda n: rules.at_least(n, 2, "fine"), setup=True)
        paid = after_payment(purses, fine)
        self.ctx.wait_golds("each player paid its share of the fine", paid)
        self.ctx.screen_marker("host", "guest")
        check(self.ctx, "the fine was paid only once", self.ctx.carried_gold(), lambda row: balances(row, paid))

    def expect_bounty_cleared(self):
        shared(self.ctx, self.hold, (0, 0))


class WatchedChest(PartyCrime):
    """The test room's chest, its owner's goods and the guest helping itself."""

    def __init__(self, ctx, witness, guest, owner, rolls, spawned=None):
        super().__init__(ctx, witness, guest, spawned)
        self.owner, self.rolls = owner, rolls

    def give_guest_own_roll(self):
        self.ctx.console_on("client", f"player.additem {SWEETROLL:X} 1")
        self.rolls += 1
        self.expect_guest_rolls(stolen=0, setup=True)

    def stock(self):
        """The owner's sweet rolls and gold on the host. Closed chests refresh when opened."""
        ctx = self.ctx
        ctx.console_on("", f"{SMALL_CHEST:X}.additem {SWEETROLL:X} {ROLLS}")
        ctx.console_on("", f"{SMALL_CHEST:X}.additem f {COINS}")
        wait_count(ctx, "the owner's sweet rolls lie in the chest", "", SMALL_CHEST, SWEETROLL, ROLLS, 5, setup=True)
        wait_count(ctx, "the owner's gold lies in the chest", "", SMALL_CHEST, GOLD, COINS, 5, setup=True)

    def return_to_chest(self):
        place_before(self.ctx, "client", SMALL_CHEST, 100)

    def guest_steps_into_view(self):
        """The guest stands at the chest and the witness turns to it."""
        self.return_to_chest()
        face_guest(self.ctx, self.witness)
        detection(self.ctx, "the witness sees the guest at the chest", self.witness, self.guest)

    def guest_takes_all(self):
        ctx = self.ctx
        with setup("aiming at the owned chest"):
            ctx.activate_ref("client", SMALL_CHEST, "chest")
        until(ctx, "the guest's container menu lists the chest", self._list,
              lambda row: rules.chest_ready(row, LISTS_SHOWN), 5)
        until(ctx, "both games show the same chest",
              lambda: {who: ctx.container_items(game, SMALL_CHEST) for who, game in GAMES}, chest.agreement, 10)
        # 51144 combines both inventories. Count the purse only if it has gold.
        purse = count_now(ctx, "client", 0x14, GOLD)
        until(ctx, "the guest's chest menu lists the stocked items",
              lambda: item_list(ctx, "client", CONTAINER_MENU),
              lambda row: (menus.listed_stacks(row, "Sweet Roll", int(self.rolls > 0) + 1)
                           + menus.listed_stacks(row, "Gold", 1 + int(purse > 0))), 10)
        ctx.tap_key("client", TAKE_ALL_KEY)
        # A guard may already have opened its dialogue, so only this menu has to be gone.
        wait_menu(ctx, "client", CONTAINER_MENU, False, 5, description="Take All closes the chest")
        if self.owner != GUARD:
            until(ctx, "the guest has control again", lambda: dialogue.input_state(ctx, "client"),
                  talk.input_problems, 5)
        self.expect_guest_rolls(stolen=ROLLS)

    def _list(self):
        state = self.ctx.menu_var("client", CONTAINER_MENU, ITEM_LISTS + ".currentState")
        return dict(state=state, menus=open_menus(self.ctx, "client"))

    def expect_guest_rolls(self, *, stolen, setup=False):
        """Its own rolls have no owner. Each stolen one still names the owner of the chest."""
        def read():
            return dict(bag=self.ctx.item_count("client", 0x14, SWEETROLL),
                        record=guest_record(self.ctx, SWEETROLL),
                        stacks=[s for s in self.ctx.item_stacks("client") if s["item"] == SWEETROLL])

        until(self.ctx, f"the guest carries its own sweet rolls and {stolen} stolen ones",
              read, lambda row: rules.guest_rolls(row, self.rolls, self.owner, stolen),
              5 if setup or stolen else 10, setup=setup)

    def expect_both_are_criminals(self):
        """The host's witnesses know the theft as either player's."""
        known = {who: self.ctx.crime_command("", "known_crime", actor=body, target=SMALL_CHEST).get("known")
                 for who, body in (("host", 0x14), ("guest", self.guest))}
        check(self.ctx, "the witnesses hold the theft against both players", known,
              lambda row: counts(row, {"host": True, "guest": True}))

    @contextmanager
    def nobody_detecting(self):
        """A clean record, and no NPC detects anyone."""
        restore(self.ctx, {})
        until(self.ctx, "both games have cleared the first charge", self.ctx.party_bounty,
              lambda rows: rules.both(rows, rules.uncharged), 10, setup=True)
        self.ctx.console_on("", "tdetect")
        try:
            yield
        finally:
            with cleanup(self.ctx):
                self.ctx.console_on("", "tdetect")

    @contextmanager
    def guest_at_lock(self):
        """The chest is locked and the guest has the lockpicking menu open. Escape closes it."""
        ctx = self.ctx
        lock = chest_lock(ctx)
        try:
            ctx.lock_on("", SMALL_CHEST, True, 25)
            until(ctx, "the guest's chest is locked", lambda: {"guest": ctx.cell_objects("client").get(SMALL_CHEST)},
                  lambda row: menus.locks(row, True), 10)
            if not count_now(ctx, "client", 0x14, LOCKPICK):
                ctx.console_on("client", "player.additem a 1")
            ctx.activate_on("client", SMALL_CHEST)
            self._lock_menu(True)
            yield
            ctx.tap_key("client", ESCAPE_KEY)
            self._lock_menu(False)
        finally:
            with cleanup(ctx):
                if LOCK_MENU in ctx.menus("client", required=True):
                    ctx.tap_key("client", ESCAPE_KEY)
            with cleanup(ctx):
                ctx.lock_on("", SMALL_CHEST, lock["locked"], lock["lock_level"])

    def expect_unlocked_for_guest(self):
        until(self.ctx, "the guest's chest is unlocked again",
              lambda: {"guest": self.ctx.cell_objects("client").get(SMALL_CHEST)},
              lambda row: menus.locks(row, False), 10, setup=True)

    def _lock_menu(self, opened):
        wait_menu(self.ctx, "client", LOCK_MENU, opened, 5,
                  description=f"the guest's lock menu {'opens' if opened else 'closes'}")

    def guest_tries_lock(self):
        """The menu's own look for witnesses (51981), which Skyrim makes at each broken pick."""
        return self.ctx.crime_command("client", "lock_check")

    def expect_next_try_caught(self):
        check(self.ctx, "the lock menu has the host's answer", self.guest_tries_lock(),
              lambda row: equals(row.get("caught"), True, "caught"))

    def expect_no_second_charge(self):
        watch(self.ctx, "the caught guest is charged once", self.ctx.party_bounty,
              lambda rows: rules.both(rows, lambda now: rules.changes(self.charged, now)), 0.5)


class Arrest(WatchedChest):
    """A Whiterun guard owns the chest, sees the theft and walks up to the guest."""

    def __init__(self, ctx, guard, copy, guest, rolls, home):
        super().__init__(ctx, guard, guest, GUARD, rolls)
        self.copy, self.home, self.prison = copy, home, None

    def host_watches_from(self, distance):
        """The host stands behind the guest's side of the chest, farther from the guard and in its sight."""
        ctx = self.ctx
        place_before(ctx, "", self.witness, distance, bearing=round(face_guest(ctx, self.witness) + 40) % 360)
        detection(ctx, "the guard sees the host too", self.witness, 0x14)

    def expect_dialogue_on_both(self):
        """Both screens show the guard's own choices: pay, go to jail, resist."""
        choices = guard_dialogue(self.ctx, self.witness, self.copy, "for the guard's arrest")
        if [line[0] for line in choices] == [MISTAKE]:
            self.ctx.pick_with_keys("client", MISTAKE)
            dialogue.option(self.ctx, "client", TOPICS["fine"])
            choices = guard_dialogue(self.ctx, self.witness, self.copy, "after the guard recognizes the guest")
        check(self.ctx, "the guard offers the fine, jail and resisting", choices,
              lambda rows: arrest.choices(rows, TOPICS.values()))
        return choices

    def expect_guest_nearest(self):
        places = {**positions(self.ctx), "npc": self.ctx.host_npc_state(self.witness).get("position")}
        check(self.ctx, "the guard stands nearer the guest than the host", places,
              lambda row: rules.nearest(row, "guest"), setup=True)

    def guest_picks(self, choice):
        self.ctx.pick_with_keys("client", TOPICS[choice])

    def expect_party_released_by_guard(self):
        """The fine takes both players out of the test room, without a sentence."""
        follow_host(self.ctx, self.home)
        self.expect_no_sentence()

    def expect_no_sentence(self):
        self._sentence("fine")

    def expect_party_in_jail(self):
        """Whiterun's jail, a sentence on the party, both players in one cell."""
        self.prison = follow_host(self.ctx, self.home)
        self._sentence("jail", cell=WHITERUN_JAIL)
        check(self.ctx, "the party shares the host's jail cell", positions(self.ctx), arrest.jailed)

    def _sentence(self, outcome, cell=None):
        row = dict(destination=self.prison, state=self.ctx.crime_command("", "jail_state"))
        check(self.ctx, "the party is sentenced" if outcome == "jail" else "nobody is sentenced", row,
              lambda seen: arrest.route(seen, outcome, WHITERUN, cell=cell))

    def party_serves_sentence(self):
        self.ctx.console_on("", "serveTime")

    def expect_party_released(self):
        released(self.ctx, self.prison)

    def expect_guard_fights_guest_first(self):
        first = until(self.ctx, "the guard starts fighting", lambda: targets(self.ctx, self.witness), rules.fighting, 15)
        check(self.ctx, "the guard fights the guest first", first,
              lambda row: equals(row.get("combat_target"), self.guest, "first combat target"))

    def expect_guard_against_both(self):
        """The guard is every player's enemy, and both players' own games have them in the fight."""
        until(self.ctx, "the guard is hostile to both players",
              lambda: {who: self.ctx.crime_command("", "reaction", actor=self.witness, target=body).get("hostile")
                       for who, body in (("host", 0x14), ("guest", self.guest))},
              lambda row: counts(row, {"host": True, "guest": True}), 10)
        until(self.ctx, "both players are in the fight",
              lambda: {who: self.ctx.crime_command(game, "stealth_meter", actor=0x14).get("in_combat")
                       for who, game in GAMES},
              lambda row: counts(row, {"host": True, "guest": True}), 10)


@contextmanager
def orgnars_chest(ctx):
    """Orgnar owns the chest and sees the guest but not the host, who is invisible. He has just charged a theft of the
    host's, so a missing charge is never his being blind."""
    with crime_scene(ctx) as scene:
        ctx.crime_command("", "set_owner", target=SMALL_CHEST, owner=ORGNAR)
        witness, guest = isolate_guest(ctx, scene.spawned)
        until(ctx, "both games show Orgnar as the chest's owner",
              lambda: {who: ctx.crime_command(game, "owns", target=SMALL_CHEST).get("owner") for who, game in GAMES},
              lambda row: counts(row, dict(host=ORGNAR, guest=ORGNAR)), 5, setup=True)
        yield WatchedChest(ctx, witness, guest, ORGNAR, scene.rolls, scene.spawned)


@contextmanager
def guards_chest(ctx, *, host_in_sight=False):
    """A Whiterun guard owns the chest and sees the guest. It sees the host only on request."""
    with crime_scene(ctx) as scene:
        # A guard, not a clone of a named NPC: deleting that clone loses the owner of its things (24683).
        ctx.crime_command("", "set_owner", target=SMALL_CHEST, owner=GUARD)
        ctx.console_on("", f"player.setav invisibility {0 if host_in_sight else 1}")
        guard = spawn_npc(ctx, GUARD, scene.spawned)
        copy = npc_copy(ctx, guard)
        place_before(ctx, "client", copy, 120, bearing=20)
        ctx.console_on("", f"{guard:X}.setangle z 0")
        guest = guest_body(ctx)
        detection(ctx, "the guard sees the guest", guard, guest)
        if not host_in_sight:
            detection(ctx, "the guard cannot see the host", guard, 0x14, seen=False)
        until(ctx, "the guest sees whose chest it is",
              lambda: reading(ctx, "client", "form", form=SMALL_CHEST).get("owner"),
              lambda owner: equals(owner, GUARD, "owner"), 10, setup=True)
        yield Arrest(ctx, guard, copy, guest, scene.rolls, scene.home)


@contextmanager
def unhurt_party(ctx):
    """Both players are invulnerable, so a fight lasts long enough to watch."""
    protected = []
    try:
        for _, game in GAMES:
            ctx.console_on(game, "tgm")
            protected.append(game)
        yield
    finally:
        for game in protected:
            with cleanup(ctx):
                ctx.console_on(game, "tgm")


# The staged room and everything it gives back.


@dataclass
class Scene:
    home: int
    rolls: int  # sweet rolls the guest already carried
    spawned: list = field(default_factory=list)


@contextmanager
def crime_scene(ctx):
    """The party at the test room's chest, with gold for a fine and a clean record. Both steal warnings are spent, so
    the first theft an owner sees is charged (37556). Everything goes back afterwards."""
    home, guest = ctx.player_cell(""), ctx.player_cell("client")
    if not home or home != guest:
        raise Inconclusive(f"the party must start together, host cell {home}, guest cell {guest}")
    owner = chest_owner(ctx)
    place_before(ctx, "", SMALL_CHEST, 160)
    record, invisible, golds = original_crime(ctx), invisibility(ctx), ctx.player_golds()
    with setup("original warning count"):
        warnings = talk.field(ctx.crime_command("", "read"), "warnings")
    contents = ctx.container_items("", SMALL_CHEST)
    items = (set(contents) | {SWEETROLL, LOCKPICK, *PRISON_CLOTHES}) - {GOLD}
    bags = {game: carried(ctx, game, items) for _, game in GAMES}
    scene = Scene(home, bags["client"][SWEETROLL])
    try:
        restore(ctx, {})
        ctx.crime_command("", "set_warnings", warnings=2)
        ctx.set_party_gold(PURSE)
        yield scene
    finally:
        with cleanup(ctx):
            ctx.menu("client", CONTAINER_MENU, show=False)
        with cleanup(ctx):
            serve_time(ctx)
        with cleanup(ctx):
            ctx.crime_command("", "reset_alarm")
        with cleanup(ctx):
            if guest := ctx.player_copy(""):
                ctx.crime_command("", "reset_alarm", actor=guest)
        # The spawned NPCs and the chest are in the test room, unloaded while the party is elsewhere.
        with cleanup(ctx):
            if ctx.player_cell("") != home:
                ctx.both_go(HOME_CELL)
        remove_npcs(ctx, scene.spawned)
        with cleanup(ctx):
            # 20198 marks ownership changed even for an identical owner.
            if chest_owner(ctx) != owner:
                ctx.crime_command("", "set_owner", target=SMALL_CHEST, owner=owner)
        with cleanup(ctx):
            ctx.crime_command("", "set_warnings", warnings=warnings)
        with cleanup(ctx):
            restore(ctx, *record)
        with cleanup(ctx):
            ctx.console_on("", f"player.setav invisibility {invisible}")
        restore_items(ctx, "", contents, container=True)
        with cleanup(ctx):
            # Take All can close the menu before the final contents reach the guest.
            if chest.item_differences(contents, ctx.container_items("client", SMALL_CHEST)):
                # Both games animate the lid. Arrest travel leaves both players at the cell entrance.
                place_before(ctx, "host", SMALL_CHEST, 130, bearing=90)
                place_before(ctx, "guest", SMALL_CHEST, 130, bearing=270)
                with Chest(ctx).open("guest"):
                    until(ctx, "both games show the restored chest",
                          lambda: {who: ctx.container_items(game, SMALL_CHEST) for who, game in GAMES},
                          lambda rows: chest.agreement(rows) + chest.item_differences(
                              contents, rows["host"], "original", "host"), 10)
        for game, bag in bags.items():
            restore_items(ctx, game, bag)
        with cleanup(ctx):
            ctx.set_golds(golds, wait=False)


def isolate_guest(ctx, spawned):
    """Orgnar charges a theft of the host's. Then another Orgnar takes his place and sees only the guest."""
    first = spawn_npc(ctx, ORGNAR, spawned)
    place_before(ctx, "", first, 100, bearing=0)
    bearing = face_guest(ctx, first, "")
    # At 20 degrees the players bump. At 45 they stand ~86 units apart, both in sight.
    place_before(ctx, "client", npc_copy(ctx, first), 120, bearing=round(bearing + 45) % 360)
    until(ctx, "the players stand apart, out of bump range", lambda: positions(ctx), rules.apart, 5, setup=True)
    detection(ctx, "Orgnar sees the host", first, 0x14)
    steal_gold(ctx, "")
    wait_charge(ctx, "Orgnar charges the host's theft", WHITERUN)

    # The first witness remembers the host through invisibility. Replace him in the same spot.
    restore(ctx, {})
    ctx.crime_command("", "reset_alarm")
    ctx.console_on("", "player.setav invisibility 1")
    witness = spawn_npc(ctx, ORGNAR, spawned, at=first)
    face_guest(ctx, witness)
    ctx.crime_command("", "reset_alarm", actor=first)
    ctx.console_on("", f"{first:X}.disable")
    until(ctx, "the host makes no noise after a bump", lambda: reading(ctx, "", "sight", actor=witness, target=0x14),
          lambda row: equals(row.get("target_noise"), 0, "host noise"), 8, setup=True)
    detection(ctx, "Orgnar does not see the host", witness, 0x14, seen=False)
    guest = guest_body(ctx)
    detection(ctx, "Orgnar sees the guest", witness, guest)
    return witness, guest


def spawn_npc(ctx, base, spawned, at=None):
    with setup(f"placing NPC {base:X}"):
        before = set(host_actors(ctx))
        origin = f"{at:X}" if at is not None else "player"
        ctx.console_on("", f"{origin}.placeatme {base:X} 1")

        def created():
            actors = ctx.local_player("").get("local_actors")
            if not isinstance(actors, dict):
                return None
            added = [int(key) for key in actors.keys() - before
                     if matches_spawn(ctx, int(key), (actors[key].get("identity") or {}).get("base"), base)]
            if len(added) > 1:
                raise Inconclusive(f"ambiguous spawn of {base:X}: {added}")
            if not added:
                return None
            actor = added[0]
            if actor not in spawned:
                spawned.append(actor)
            # A new local actor can still be awaiting its host registration.
            return None if actors[str(actor)].get("session_id") == -1 else actor

        actor = ctx.wait_for("a local crime-fixture NPC", created, 10)
        if at is not None:
            ctx.console_on("", f"{actor:X}.moveto {at:X}")
        return actor


def remove_npcs(ctx, spawned):
    for actor in spawned:
        with cleanup(ctx):
            ctx.crime_command("", "reset_alarm", actor=actor)
        discard_spawn(ctx, actor)


def carried(ctx, game, items):
    return {item: count_now(ctx, game, 0x14, item) for item in items}


def restore_items(ctx, game, before, *, container=False):
    with cleanup(ctx):
        now = ctx.container_items(game, SMALL_CHEST) if container else carried(ctx, game, before)
        holder = f"{SMALL_CHEST:X}" if container else "player"
        for item in set(now) | set(before):
            diff = before.get(item, 0) - now.get(item, 0)
            if diff:
                action = "additem" if diff > 0 else "removeitem"
                with cleanup(ctx):
                    ctx.console_on(game, f"{holder}.{action} {item:X} {abs(diff)}")


def chest_owner(ctx):
    with setup("test-room chest"):
        world = ctx.player_command("", {"cmd": "world_state", "ids": [SMALL_CHEST]})
        for ref in talk.field(world, "references", list):
            if ref.get("id") == SMALL_CHEST:
                # WorldState omits owner on an unowned reference.
                return talk.field({"owner": ref.get("owner", 0)}, "owner")
        raise Inconclusive("the test-room chest is not loaded")


def chest_lock(ctx):
    with setup("original chest lock"):
        lock = ctx.cell_objects("").get(SMALL_CHEST)
        return {"locked": talk.field(lock, "locked", bool), "lock_level": talk.field(lock, "lock_level")}


def invisibility(ctx):
    with setup("host invisibility"):
        skill = ctx.player_command("", {"cmd": "skill", "actor": 0x14, "index": 54})
        return number(skill.get("level"), "invisibility")


# Crime commands and what each game reads back.


def steal_gold(ctx, player):
    """Skyrim's own theft alarm for the chest's gold (37422), with nothing taken."""
    ctx.crime_command(player, "theft", target=SMALL_CHEST, item=GOLD, count=COINS)


def shared(ctx, faction, amounts):
    until(ctx, f"party bounty {faction:X} is {amounts}", ctx.party_bounty,
          lambda rows: rules.hold_amounts(rows, faction, amounts), 10)


def wait_charge(ctx, description, faction):
    reply = until(ctx, description, lambda: ctx.crime_command("", "read"), lambda row: rules.charged(row, faction), 10)
    return sum(rules.bounties(reply)[faction])


def watch(ctx, description, read, problems, seconds):
    """Hold every reading to the same expectation. What breaks it once cannot be undone by a clean last reading."""
    start = time.monotonic()
    while True:
        row = None
        try:
            row = read()
            found = problems(row)
        except (Missing, Inconclusive) as error:
            sample(ctx, description, row, gap=str(error), seconds=time.monotonic() - start)
            raise Inconclusive(f"{description}: {error}") from error
        elapsed = time.monotonic() - start
        if found or elapsed >= seconds:
            sample(ctx, description, row, found, seconds=elapsed)
            if found:
                raise ctx.failure(f"{description} after {elapsed:.2f}s: " + " | ".join(found))
            return
        time.sleep(min(0.05, seconds - elapsed))


def original_crime(ctx):
    with setup("original crime state"):
        reply = ctx.crime_command("", "read")
        return rules.bounties(reply), rules.enemies(reply)


def restore(ctx, rows, hostile=()):
    with setup("restoring the party's crime state"):
        current = ctx.crime_command("", "read")
        factions = set(rules.bounties(current)) | set(rows)
        for faction in factions:
            violent, nonviolent = rows.get(faction, (0, 0))
            ctx.crime_command("", "set", faction=faction, violent=violent, nonviolent=nonviolent)
        # Setting gold can change the enemy flags.
        for faction in rules.enemies(ctx.crime_command("", "read") if factions else current) ^ set(hostile):
            ctx.crime_command("", "set_enemy", faction=faction, enemy=faction in hostile)


# Who stands where and who sees whom.


def guest_body(ctx):
    copy = ctx.player_copy("")
    if not copy:
        raise Inconclusive("no copy of the guest on the host")
    return copy


def npc_copy(ctx, actor):
    with setup(f"guest copy of {actor:X}"):
        sid = check(ctx, f"registration of {actor:X}", ctx.host_npc_state(actor).get("session_id"),
                    actors.assigned, setup=True)
        return ctx.copy_of("client", sid)


def positions(ctx):
    return {who: ctx.local_player(game).get("position") for who, game in GAMES}


def face_guest(ctx, witness, player="client"):
    """Turn the host's witness toward the actual placement, including any fallback bearing."""
    with setup("facing the witness"):
        guest = point(ctx.local_player(player).get("position"), "player")
        npc = point(ctx.host_npc_state(witness).get("position"), "witness")
        yaw = math.degrees(math.atan2(guest[0] - npc[0], guest[1] - npc[1])) % 360
        ctx.console_on("", f"{witness:X}.setangle z {yaw}")
        return yaw


def sight(ctx, witness, target):
    # Supplementary diagnostics should never turn a measured mismatch into a gap.
    try:
        row = reading(ctx, "", "sight", actor=witness, target=target)
    except Inconclusive as error:
        return {"gap": str(error)}
    return {key: value for key, value in row.items() if key != "rays"}


def detection(ctx, description, witness, target, *, seen=True):
    def read():
        row = ctx.crime_command("", "detection", actor=witness, target=target)
        if target == 0x14 and rules.detected(row, seen):
            return dict(row, sight=sight(ctx, witness, target))
        return row

    until(ctx, description, read, lambda row: rules.detected(row, seen), 10, setup=True)


# An arrest, from the guard's first line to the release.


def guard_dialogue(ctx, guard, copy, description):
    """Both games hold the guard's dialogue with the same choices, and its line has ended."""
    dialogue.wait_open(ctx, "", guard, 20)
    dialogue.wait_open(ctx, "client", copy, 10)
    dialogue.wait_voice(ctx, "", guard, playing=False, seconds=30)
    dialogue.ready(ctx, "")
    return ctx.client_shows_hosts_list(description)


def follow_host(ctx, origin, *, combined=False):
    destination = until(ctx, "the sentence or fine moves the host", lambda: ctx.player_cell(""),
                        lambda cell: travel.changed(cell, origin), 30)
    until(ctx, "the tether brings the whole party", lambda: arrived_party(ctx),
          lambda rows: arrest.together(rows, destination, controls=combined), 30)
    if not combined:
        until(ctx, "both arrivals finish", lambda: arrived_party(ctx), talk.input_both, 15)
    return destination


def released(ctx, prison):
    until(ctx, "the sentence ends and both players leave the jail together",
          lambda: dict(sentence=ctx.crime_command("", "jail_state").get("sentence"), views=arrived_party(ctx)),
          lambda row: arrest.released(row, prison), 45)


def serve_time(ctx):
    """A scenario that stopped in jail must not leave the party there."""
    with setup("checking for a jail sentence"):
        if not talk.field(ctx.crime_command("", "jail_state"), "sentence"):
            return
    prison = ctx.player_cell("")
    ctx.console_on("", "serveTime")
    released(ctx, prison)
