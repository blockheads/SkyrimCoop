"""The party's NPCs through joining, travel and the return to solo play."""
from contextlib import contextmanager
from time import monotonic

from . import pickup, population
from .actors import bodies_loaded
from .travel import through_door, watch_walks
from ..checks import actors as bodies, npcs, population as rules
from ..checks.population import CHICKEN, CREATED_ID, ORGNAR, one
from ..checks.session import field
from ..common import BANNERED_MARE, DO_NOTHING_PACKAGE, INN, INN_DOOR_INSIDE, INN_DOOR_OUTSIDE, LUCAN, OUTDOOR_CELL
from ..errors import Inconclusive, cleanup
from ..evidence import check, observing, until

EMBRY = 0x3550C  # He sits eating at his table, then leans on a wall.
FURNITURE_USERS = {EMBRY: "Embry", 0x1348B: "Frodnar", 0x1348A: "Hod"}
FILMED_FRAMES = 1200  # About 20 s, long enough for each to leave its furniture and take the next.
PLAINS_GUARD = 0xD8C56
MARKET = "WhiterunOrigin"


def riverwood_inn(ctx):
    """Two solo games in the Sleeping Giant Inn."""
    population.fresh(ctx, INN)
    return Visit(ctx)


class Visit:
    def __init__(self, ctx):
        self.ctx = ctx
        self.own_orgnar = self.own_chicken = None
        self.seats = {}
        self.orgnar = self.model = self.target = None
        self.walked, self.leaving = {}, {}
        self.sample = None

    # The inn

    def guest_spawns_a_chicken(self):
        self.ctx.console_on("guest", f"player.placeatme {CHICKEN:08X} 1")
        rows = population.census(self.ctx, "both games have Orgnar and only the guest has a chicken", rules.before_join,
                                 setup=True)
        guest = rows["guest"]["actors"]
        self.own_orgnar, self.own_chicken = one(guest, "form", ORGNAR), one(guest, "base", CHICKEN)["form"]

    def guest_joins(self):
        pickup.connect(self.ctx)
        with observing("player numbers"):
            self.seats = {who: field(self.ctx.player_command(who, {"cmd": "status"}), "player_id", int)
                          for who in pickup.PLAYERS}

    def host_spawns_a_chicken(self):
        self.ctx.console_on("host", f"player.placeatme {CHICKEN:08X} 1")

    def expect_orgnar_and_only_the_hosts_chicken(self):
        rows = population.census(self.ctx, "the inn shows Orgnar and only the host's chicken", rules.inn_problems)
        self.orgnar = one(rows["guest"]["actors"], "form", ORGNAR)
        self.model = inn_model(self.ctx, rows)
        self.target = round(one(rows["host"]["actors"], "form", ORGNAR)["position"][0]) + 96

    def host_moves_orgnar(self):
        self.ctx.console_on("host", f"{ORGNAR:X}.setpos x {self.target}")

    def expect_orgnars_copy_follows(self):
        rows = population.census(self.ctx, f"the same copy follows Orgnar to x={self.target} and plays his animation",
                                 lambda host, guest: rules.inn_problems(host, guest, first=self.orgnar, target=self.target),
                                 first=self.orgnar)
        inn_model(self.ctx, rows, self.model)
        self.sample = population.sample_interval(self.ctx, rows)

    def expect_same_inn_for_15_seconds(self):
        def unchanged(host, guest, seconds):
            return self.players(host, guest) + rules.inn_problems(host, guest, first=self.orgnar, seconds=seconds)

        self.next_15_seconds("both player copies, Orgnar and the chicken stay", unchanged, first=self.orgnar)

    # Through the door and back

    @contextmanager
    def nobody_streaks_on_arrival(self):
        """A standing copy may take one frame to reach its place in the new cell."""
        self.ctx.watch_races()
        try:
            yield
        except BaseException:
            for who in pickup.PLAYERS:
                with cleanup(self.ctx):
                    self.ctx.player_command(who, {"cmd": "jitter", "stop": True})
            raise
        self.ctx.expect_no_copy_races(seconds=4, frames=1)

    def guest_leads_outside(self):
        through_door(self.ctx, "client", "", INN_DOOR_INSIDE, "outside the inn")

    def guest_leads_back_inside(self):
        through_door(self.ctx, "client", "", INN_DOOR_OUTSIDE, "back in the inn")

    def expect_embry_seated(self):
        until(self.ctx, "Embry sits at his table on both games", self.worlds, lambda row: npcs.seated(row, EMBRY), 5)

    def expect_only_the_hosts_npcs_for_15_seconds(self, *, watch_embry=False):
        def town(host, guest, seconds=0):
            return self.players(host, guest) + rules.placed_npcs(host, guest)

        def watch(rows):
            nonlocal watch_embry
            # Embry may still be sitting down when the party comes through the door.
            if watch_embry and (owner := one(rows["host"]["actors"], "form", EMBRY)) and owner["sit"] == npcs.SEATED:
                self.expect_embry_seated()
                watch_embry = False

        start = population.census(self.ctx, "the guest shows each of the host's NPCs once", town, timeout=20)
        self.sample = population.sample_interval(self.ctx, start)
        watch(start)
        self.next_15_seconds("the guest keeps the host's NPCs", town, on_sample=watch)
        if watch_embry:
            raise Inconclusive("[host] Embry was never seen seated during the Riverwood visit")

    def expect_same_names_levels_and_races(self):
        until(self.ctx, "each NPC has the host's name, level and race", self.worlds, npcs.same_npcs, 20)

    # Walking and furniture

    def party_travels_to_riverwood(self):
        """Every NPC and player drawn in the next 12 seconds steps as far as it travels."""
        watch_walks(self.ctx, OUTDOOR_CELL, self.walked)

    def party_returns_to_the_inn(self):
        watch_walks(self.ctx, INN, self.walked)

    def expect_walking_seen_on_both_games(self):
        if unseen := self.ctx.unwatched(self.walked):
            raise Inconclusive(" | ".join(unseen))

    def expect_copies_hold_their_tools(self):
        """At least one NPC holds a prop, such as Alvor's forge hammer."""
        self.ctx.expect_props(least=1, seconds=15)

    def expect_npcs_get_up_without_shaking(self):
        """Both players stand by Embry as the host's game restarts three NPCs' day."""
        ctx = self.ctx
        for who in pickup.PLAYERS:
            ctx.console_on(who, f"player.moveto {EMBRY:X}")
        ctx.player_command("guest", {"cmd": "jitter", "start": True})
        try:
            for npc in FURNITURE_USERS:
                ctx.console_on("host", f"{npc:X}.resetai")
            until(ctx, "the guest watched them leave their furniture", lambda: ctx.player_command("guest", {"cmd": "jitter"}),
                  lambda row: [] if field(row, "frames", int) >= FILMED_FRAMES else [f"{row['frames']} frames"], 60, setup=True)
        except BaseException:
            with cleanup(ctx):
                ctx.player_command("guest", {"cmd": "jitter", "stop": True})
            raise
        film = ctx.player_command("guest", {"cmd": "jitter", "stop": True})
        check(ctx, "the copies leave their furniture without shaking", film.get("actors"),
              lambda rows: npcs.steady_in_furniture(rows, FURNITURE_USERS, FILMED_FRAMES))

    # The guard on the plains

    def party_meets_the_plains_guard(self):
        self.ctx.both_go("Whiterun plains", "cow Tamriel 0 -4")
        until(self.ctx, "the placed guard loads", lambda: self.ctx.actor_on("host", PLAINS_GUARD).get("identity"),
              bodies.has_identity, 10, setup=True)
        self.ctx.console_on("host", f"{PLAINS_GUARD:X}.enable")

    def expect_guard_has_the_hosts_name_and_level(self):
        """The host's game rolled the guard from a leveled list. A placed NPC keeps its form on the guest."""
        bodies_loaded(self.ctx, PLAINS_GUARD, PLAINS_GUARD, "the guard is drawn on both games")
        until(self.ctx, "the guard has the host's name and level", self.worlds,
              lambda row: npcs.same_npc(row, PLAINS_GUARD), 10)

    # Leaving

    def guest_leaves(self):
        """Orgnar's copy is under the mod's do-nothing package when the guest's own game takes him back."""
        ctx = self.ctx
        rows = population.census(ctx, "Orgnar and the host's chicken before the guest leaves", rules.inn_problems)
        with observing("temporary copy handles before leaving"):
            self.leaving = {who: {a["form"]: field(a, "handle", int) for a in row["actors"]
                                  if a["mode"] == "copy" and a["form"] >= CREATED_ID} for who, row in rows.items()}
        self.idle_copy(ORGNAR, "Orgnar")
        ctx.player_command("guest", {"cmd": "disconnect"})
        until(ctx, "[guest] back in solo play", lambda: population.solo_status(ctx, "guest"), rules.solo_state, 195)

    def expect_guests_own_orgnar_and_chicken(self):
        population.census(self.ctx, "the guest's original Orgnar and chicken are local and rendered again",
                          lambda host, guest: rules.restoration(guest, self.own_orgnar, self.own_chicken, self.leaving["guest"]))

    def expect_orgnar_takes_up_his_day(self):
        self.expect_package(ORGNAR, "Orgnar")

    def expect_no_copies_left(self):
        population.verify_retirement(self.ctx, self.leaving)

    def guest_rejoins_and_leaves_at_once(self):
        """The harness leaves on the frame the host player's copy appears, while its model may still be loading."""
        self.ctx.player_command("guest", {"cmd": "leave_on_copy"})
        self.ctx.start_session(f"join {self.ctx.session_port()}", _game=self.ctx.guest, until="disconnected")

    def expect_first_copy_gone(self):
        population.verify_retirement(self.ctx)

    # Readings

    def players(self, host, guest):
        return rules.players(host, guest, self.seats["host"], self.seats["guest"])

    def worlds(self):
        host, guest = self.ctx.worlds(live=True)
        return dict(host=host, guest=guest)

    def package_type(self, npc):
        return self.ctx.actor_on("guest", npc).get("mod", {}).get("package_type")

    def idle_copy(self, npc, name):
        self.ctx.player_command("guest", {"cmd": "copy_do_nothing", "actor": npc})
        until(self.ctx, f"{name}'s copy holds the do-nothing package", lambda: self.package_type(npc),
              lambda kind: [] if kind == DO_NOTHING_PACKAGE else [f"package type {kind}"], 10, setup=True)

    def expect_package(self, npc, name):
        until(self.ctx, f"released {name} chooses his own package", lambda: self.package_type(npc),
              lambda kind: npcs.chose_package(kind, DO_NOTHING_PACKAGE), 10)

    def next_15_seconds(self, label, problems, first=None, *, on_sample=None):
        for seconds in (5, 10, 15):
            rows = population.census(self.ctx, f"{label}, {seconds} s", lambda host, guest: problems(host, guest, seconds),
                                     after=monotonic() + 5, first=first)
            if first is not None:
                inn_model(self.ctx, rows, self.model)
            self.sample = population.sample_interval(self.ctx, rows, self.sample)
            if on_sample:
                on_sample(rows)
        return rows


class MarketVisit(Visit):
    """The pre-join residents must come from the guest's own crowded market."""

    def start_at_noon(self):
        population.fresh(self.ctx, MARKET)
        for who in pickup.PLAYERS:
            self.ctx.console_on(who, "set gamehour to 12")
        before = population.census(self.ctx, "twenty shared placed NPCs before joining", rules.busy, timeout=20, setup=True)
        start = population.sample_interval(self.ctx, before, solo=True)
        solo = population.census(self.ctx, "five seconds in the busy market solo", rules.busy,
                                 after=monotonic() + 5, setup=True)
        self.sample = population.sample_interval(self.ctx, solo, start, solo=True)
        self.originals = rules.residents(solo["guest"]["actors"])

    def _crowd(self, host, guest, seconds=0):
        return self.players(host, guest) + rules.market(host, guest, self.originals)

    def expect_twenty_adopted_for_15_seconds(self):
        joined = population.census(self.ctx, "the guest adopts twenty market residents", self._crowd, timeout=20)
        self.sample = population.sample_interval(self.ctx, joined, self.sample)
        rows = self.next_15_seconds("the market copies stay", self._crowd)
        self.loads = rows["host"].get("cell_loads")

    def enter_bannered_mare(self):
        self.ctx.both_go(BANNERED_MARE)

    def guest_leads_to(self, cell):
        self.ctx.go_far("client", f"coc {cell}")
        self.ctx.arrives_with_party("")

    def return_to_market(self):
        self.ctx.both_go(MARKET)

    def expect_market_after_return(self):
        rows = population.census(self.ctx, "twenty market copies after the Bannered Mare", self._crowd,
                                 after=monotonic() + 5, timeout=20)
        population.sample_interval(self.ctx, rows, self.sample)
        check(self.ctx, "[host] Bannered Mare cell loads",
              dict(before=self.loads, after=rows["host"].get("cell_loads")), rules.interior)

    def rejoin_at_lucans_shop(self):
        """Leaving restores the guest's solo cell. Put Lucan there before the guest joins."""
        ctx = self.ctx
        ctx.disconnect_client()
        for who in pickup.PLAYERS:
            ctx.go_far(who, f"player.moveto {LUCAN:X}")
        ctx.rejoin_client()
        until(ctx, "Lucan is a guest copy", lambda: ctx.actor_on("guest", LUCAN).get("role"),
              lambda role: [] if role == "copy" else [f"role {role}"], 30, setup=True)

    def leave_lucan_idle(self):
        self.idle_copy(LUCAN, "Lucan")
        self.ctx.disconnect_client()

    def expect_lucan_takes_up_his_day(self):
        self.expect_package(LUCAN, "Lucan")


def inn_model(ctx, rows, first=None):
    # Population's model_changed compares with the solo world. GaitWatch identifies the current model.
    with observing("[guest] Orgnar's model"):
        registration = field(one(rows["guest"]["actors"], "form", ORGNAR), "registration", int)
        gait = ctx.player_command("guest", {"cmd": "gait"})
        row = field(gait, "actors", dict).get(str(ORGNAR))
    return check(ctx, "[guest] Orgnar's model in the joined inn", row,
                 lambda r: rules.inn_model(r, registration, first))["model"]
