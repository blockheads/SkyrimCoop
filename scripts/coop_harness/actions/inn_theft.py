"""The guest steals in the Sleeping Giant Inn: from the room behind a closed door, and off Orgnar's bar."""
from contextlib import contextmanager

from .crime import setup, targets
from .inventory import chest_list, count_now
from .theft import CONTAINER_MENU, PartyCrime, original_crime, restore, watch
from ..checks import crime as rules
from ..checks.inventory import counts, equals
from ..common import GOLD
from ..errors import cleanup
from ..evidence import check, until

INN = "coc RiverwoodSleepingGiantInn"
ROOM_CHEST, ROOM_DOOR, DOOR_CLOSED = 0x539DD, 0xE3A7A, 3
ORGNAR = "13479"
BOTTLE, BOTTLE_ITEM = 0x33288, 0x64B36
# Orgnar's vendor faction ServicesRiverwoodSleepingGiantInn's merchant chest (VENC). A steal warning confiscates into it
# once his vendor faction is computed, else into Orgnar himself (AIProcess__ProcStealWarning 39673, crime.md).
INN_MERCHANT_CHEST = 0x78C0F
INN_HOLDERS = ("orgnar", "delphine", "chest")
BAR_SCENE = "BCF05"  # Orgnar and Delphine's. It replaces the package a steal warning runs.
COINS = 100
# StealAlarm (37422) warns only when the owner actor it picks sees the thief then (crime.md): a glimpse (level 1,
# 20261221-190201 and -204804) was charged instead; the warned runs read 17 to 34.
CLEAR_SIGHT = 10


@contextmanager
def sleeping_giant(ctx):
    """The party in the inn with a clean record and its crimes reported."""
    record = original_crime(ctx)
    try:
        ctx.name_players()
        ctx.scene(save=None, at=INN, pin=True)
        ctx.report_crimes()
        restore(ctx, {})
        yield
    finally:
        with cleanup(ctx):
            restore(ctx, *record)
        with cleanup(ctx):
            ctx.unstage()


class InnTheft(PartyCrime):
    def __init__(self, ctx):
        super().__init__(ctx, ctx.resolve("orgnar", "host"), ctx.resolve("guest_player", "host"))


@contextmanager
def orgnars_room(ctx):
    """Orgnar's chest holds 100 gold. The guest sneaks beside it behind the closed door, the host stands before him."""
    with sleeping_giant(ctx):
        ctx.name_handle("chest", {"host": ROOM_CHEST, "guest": ROOM_CHEST})
        ctx.own("chest", ORGNAR)
        ctx.console_on("", f"{ROOM_CHEST:X}.additem f {COINS}")
        with setup("placing the players in the inn"):
            ctx.stage({"players": {"guest": {"near": "chest", "gap": 90}, "host": {"near": "orgnar", "gap": 150}}})
        try:
            with setup("the guest crouches"):
                ctx.sneak("client", True)
            yield OrgnarsRoom(ctx)
        finally:
            with cleanup(ctx):
                ctx.sneak("client", False)


class OrgnarsRoom(InnTheft):
    def expect_only_host_seen(self):
        ctx = self.ctx
        check(ctx, "the guest's door is closed", ctx.door_state("", ROOM_DOOR),
              lambda state: equals(state, DOOR_CLOSED, "door state"), setup=True)
        ctx.wait_seen("orgnar", "host_player", 5)
        until(ctx, "Orgnar does not see the guest", lambda: ctx.witness("orgnar", "guest_player"),
              rules.unnoticed, 5, setup=True)

    def guest_empties_chest(self):
        ctx = self.ctx
        check(ctx, "the party has not stolen today", self._stole_today(),
              lambda stole: equals(stole, False, "stole today"), setup=True)
        bag = count_now(ctx, "client", 0x14, GOLD)
        with self._open_chest():
            until(ctx, "the guest sees the gold in the chest", lambda: self._gold("client", "guest"),
                  lambda n: rules.at_least(n, COINS, "chest gold"), 5, setup=True)
            # Orgnar's passive reading of both players, just before Take All: the host seen, the guest not.
            check(ctx, "Orgnar sees the host and not the guest as the guest takes",
                  dict(host=ctx.witness("orgnar", "host_player"), guest=ctx.witness("orgnar", "guest_player")),
                  rules.only_host_seen, setup=True)
            ctx.take_from_open_container("client")
        until(ctx, "the host's chest is empty and the guest carries the gold",
              lambda: dict(host=self._gold("", "host"), bag=count_now(ctx, "client", 0x14, GOLD) - bag),
              lambda row: counts(row, {"host": 0, "bag": COINS}), 5)
        # A guest's closed chest shows its old list until it opens again (Chest.expect_count).
        with self._open_chest():
            until(ctx, "the guest's chest is empty when it opens again", lambda: dict(guest=self._gold("client", "guest")),
                  lambda row: counts(row, {"guest": 0}), 5)

    @contextmanager
    def _open_chest(self):
        ctx = self.ctx
        try:
            ctx.use("client", "chest")
            chest_list(ctx, "client")  # before its lists show, the menu drops the closing Tab
            yield
        finally:
            with cleanup(ctx):
                ctx.menu("client", CONTAINER_MENU, show=False)

    def _gold(self, game, who):
        return self.ctx.container_items(game, self.ctx.resolve("chest", who)).get(GOLD, 0)

    def _stole_today(self):
        return self.ctx.crime_command("", "actor_state", actor=self.witness).get("stole_today")

    def expect_theft_judged(self):
        """The host's game has looked for witnesses (37422), so what follows is their answer."""
        until(self.ctx, "the host judges the guest's theft", self._stole_today,
              lambda stole: equals(stole, True, "stole today"), 5)

    def expect_nobody_reacts(self, seconds):
        """The playtest's witnesses attacked the host two seconds after the theft."""
        people = {name: self.ctx.resolve(name, "host") for name in ("delphine", "orgnar")}
        watch(self.ctx, "nobody fights over the unseen theft or charges it",
              lambda: dict(targets={name: targets(self.ctx, npc) for name, npc in people.items()},
                           bounty=self.ctx.party_bounty()), rules.calm, seconds)


@contextmanager
def orgnars_bar(ctx, *, warnings_spent):
    """The guest stands at the bar's bottle with the crosshair on it, in Orgnar's sight. The host is across the room."""
    with sleeping_giant(ctx):
        ctx.set_warnings(warnings_spent)
        ctx.name_handle("bottle", {"host": BOTTLE, "guest": BOTTLE})
        with setup("aiming at the bottle on the bar"):
            ctx.stage({"players": {"guest": {"near": "bottle", "gap": 90}, "host": {"near": "bottle", "gap": 700}}})
            ctx.stop_scene(BAR_SCENE)
            ctx.turn_to("client", face=BOTTLE)
            ctx.expect("bottle", "crosshair", game="guest", seconds=5)
        ctx.wait_seen("orgnar", "guest_player", 20, at_least=CLEAR_SIGHT)
        yield OrgnarsBar(ctx, warnings_spent)


class OrgnarsBar(InnTheft):
    def __init__(self, ctx, warnings):
        super().__init__(ctx)
        self.warnings, self.before = warnings, self._bottles()

    def _bottles(self):
        """Each bottle's holder, read where its bag is kept: the guest's, and the inn's own (Orgnar, Delphine and the
        merchant chest)."""
        return {"guest": count_now(self.ctx, "client", 0x14, BOTTLE_ITEM),
                "orgnar": count_now(self.ctx, "", self.witness, BOTTLE_ITEM),
                "delphine": count_now(self.ctx, "", self.ctx.resolve("delphine", "host"), BOTTLE_ITEM),
                "chest": count_now(self.ctx, "", INN_MERCHANT_CHEST, BOTTLE_ITEM)}

    def _expect_bottles(self, description, seconds, *, guest, inn):
        """`inn`: the bottles the inn gained. The bottle is the inn faction's (its cell's owner), so whichever of its
        two people judged the theft takes it: into Orgnar's vendor chest or Orgnar, or into Delphine, as Skyrim picks."""
        wanted = {"guest": self.before["guest"] + guest, "inn": sum(self.before[k] for k in INN_HOLDERS) + inn}

        def problems(row):
            parts = [row[k] for k in INN_HOLDERS]
            return counts({"guest": row["guest"], "inn": None if None in parts else sum(parts)}, wanted)

        until(self.ctx, description, self._bottles, problems, seconds)

    def guest_takes_bottle(self):
        self.ctx.hold_key("client", "e", 0.05)  # A longer press grabs it.
        self._expect_bottles("the guest carries the bottle", 5, guest=1, inn=0)

    def expect_warned(self):
        self.ctx.expect_warnings(self.warnings + 1, 5)

    def expect_no_further_warning(self):
        self.ctx.expect_warnings(self.warnings)

    def expect_bottle_given_back(self):
        """One of the inn's people walks up to the guest and takes the bottle from it."""
        self._expect_bottles("the guest gives the bottle back to the inn", 30, guest=0, inn=1)

    def mark_messages(self):
        return self.ctx.hud_mark()

    def expect_bounty_message_on_both(self, marks):
        self.ctx.expect_bounty_message(marks, 5)

    def expect_orgnar_goes_for_guest(self):
        self.ctx.expect_target("orgnar", "guest_player", 10)

    def expect_host_left_alone(self, seconds):
        def read():
            state = self.ctx.player_snapshot("").get("state") or {}
            return dict(targets(self.ctx, self.witness), dead=state.get("dead"))

        watch(self.ctx, "Orgnar leaves the host alone", read, lambda row: rules.spares(row, 0x14), seconds)
