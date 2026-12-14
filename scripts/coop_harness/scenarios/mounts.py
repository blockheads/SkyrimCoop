"""One player rides a horse placed by the host. The host keeps its NPC registration."""
from ..actions.actors import discard_spawn, spawn_actor, spawn_session
from ..actions.mounts import body, fade, forward, player_copy, position, screen, world
from ..checks import rides
from ..checks.inventory import equals
from ..checks.session import field
from ..common import ACTIVATE_KEY, HOME_CELL, HORSE, OUTDOOR_CELL, RIVER_CELL
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, observing, sample, until


def scenario_guest_rides_host_horse(ctx):
    """The guest takes the reins and hands them back on dismount."""
    roundtrip(ctx)


def scenario_host_rides_horse(ctx):
    """The host rides while the guest watches the rider and horse copies."""
    roundtrip(ctx, "")


def scenario_guest_rides_across_border(ctx):
    """The guest rides through a grid boundary and the host sees the horse follow."""
    roundtrip(ctx, cross_border=True)


def scenario_mounted_guest_leaves(ctx):
    """The guest disconnects from the saddle. The host gets the horse back."""
    roundtrip(ctx, leave=True)


def scenario_party_travel_mounted_guest(ctx):
    """The host moves the party while the guest is riding."""
    roundtrip(ctx, follow=True)


def roundtrip(ctx, riding_game="client", *, cross_border=False, leave=False, follow=False):
    if cross_border:
        ctx.both_go("Whiterun plains", "cow Tamriel 0 -4")
    else:
        ctx.both_go(OUTDOOR_CELL)
    ride = RoundTrip(ctx, riding_game)
    try:
        ride.board()
        if follow:
            ride.follow_party()
        if cross_border:
            ride.cross_border()
        if leave:
            ride.disconnect()
        else:
            ride.dismount()
    finally:
        ride.restore(leave)


class RoundTrip:
    """Keep the horse subject across cell changes. Form numbers belong to one game."""

    def __init__(self, ctx, game):
        self.ctx = ctx
        self.game = game
        self.driver = screen(game)
        self.observer = "host" if self.driver == "guest" else "guest"
        self.horse = self.subject = None
        self.pressed = False
        self.travelled = False

    def board(self):
        ctx = self.ctx
        self.rider_copy = player_copy(world(ctx, self.observer))
        if not self.rider_copy:
            raise Inconclusive(f"[{self.observer}] no rider copy before placement")
        self.horse = spawn_actor(ctx, HORSE)
        self.subject = spawn_session(ctx, self.horse)
        self.copy = ctx.copy_of("client", self.subject)
        fade(ctx, "client", self.copy)
        ctx.use(self.game, self.copy if self.driver == "guest" else self.horse)
        until(ctx, f"[{self.driver}] rider takes control of the horse", lambda: self.mount(self.driver),
              lambda row: rides.mounted(row, self.driver, self.driver), 15)
        ctx.wait_seated(self.game)
        until(ctx, f"[{self.observer}] the horse follows the rider's game", lambda: self.mount(self.observer),
              lambda row: rides.mounted(row, self.observer, self.driver), 10)
        check(ctx, "rider and horse agree with their copies", ctx.check_desync(),
              lambda issues: rides.while_riding(issues, self.subject, self.driver))

    def mount(self, who, *, rider=None, writer=True):
        """One status per required game. Read the current writer without consuming graph hashes."""
        view = world(self.ctx, who)
        form = self.horse if who == "host" else self.copy
        if self.travelled and who == "guest":
            form = next((int(key) for key, actor in view.items()
                         if (actor.get("mod") or {}).get("session_id") == self.subject), None)
        horse = body(view, form)
        if horse and (type(horse["subject"]) is not int or horse["subject"] == -1):
            raise Inconclusive(f"[{who}] horse {form:X} has no session identity")
        if horse and horse["subject"] != self.subject:
            check(self.ctx, f"[{who}] horse {form:X} replaced", horse,
                  lambda row: equals(row["subject"], self.subject, "horse subject"))
        rider = rider or who
        if rider != who:
            view = world(self.ctx, rider)
        copy = player_copy(view) if self.travelled else self.rider_copy
        row = dict(horse=horse, rider=body(view, 0x14 if rider == self.driver else copy))
        if writer and horse:
            with observing(f"[{who}] horse graph"):
                graphs = self.ctx.graph_stream(self.ctx.game(who), {})["actors"]
                row["writer"] = next((field(graph, "role", str) for graph in graphs
                                      if graph["session_id"] == self.subject and graph["form"] == form), "absent")
        return row

    def follow_party(self):
        self.ctx.both_go("river", RIVER_CELL)
        self.travelled = True
        arrival = {who: self.mount(who, writer=False) for who in (self.driver, self.observer)}
        sample(self.ctx, "mounted arrival", arrival)
        # Skyrim can put the guest on foot during travel.
        if check(self.ctx, "rider after travel", arrival[self.driver]["rider"], rides.riding)["riding"]:
            until(self.ctx, "the horse arrives in the mounted player's cell",
                  lambda: self.mount(self.driver, writer=False), rides.arrived, 10)

    def cross_border(self):
        ctx, game = self.ctx, self.game
        for reach, direction in rides.border_routes(position(ctx, game)):
            try:
                bearing = ctx.clear_way(game, [direction], reach)
                break
            except GameCrash:
                raise
            except TestFailure:
                continue
        else:
            raise Inconclusive("no clear mounted route across the cell border")
        form = self.copy if self.driver == "guest" else self.horse
        ctx.console_on(game, f"{form:08X}.setangle z {bearing}")
        ctx.console_on(game, f"player.setangle z {bearing}")
        start = forward(ctx, game, bearing, "the mounted player rides across an exterior cell border", rides.crossed, 30)

        def locations():
            horse = self.mount(self.observer, writer=False)["horse"]
            return dict(horse=horse, rider=position(ctx, game), start=start)

        stopped = until(ctx, "observer's horse follows the rider across the border", locations, rides.followed, 10)
        check(ctx, "rode at least 100 units", stopped, lambda row: rides.distance_ridden(row["rider"], row["start"], 100))

    def disconnect(self):
        self.ctx.disconnect_client()
        until(self.ctx, "disconnected rider's horse returns to the host", lambda: self.mount("host"),
              lambda row: rides.handed_back(row, "host"), 10)

    def dismount(self):
        ctx = self.ctx
        player = check(ctx, "before dismount", body(world(ctx, self.game), 0x14), rides.riding)
        if player["riding"]:
            self.pressed = True
            ctx.tap_key(self.game, ACTIVATE_KEY)
        until(ctx, f"{self.driver} got off and the guest horse is a copy again",
              lambda: self.mount("guest", rider=self.driver), lambda row: rides.dismounted(row, "guest"), 15)
        until(ctx, "the host has the free horse and the rider copy is off",
              lambda: self.mount("host", rider=self.observer),
              lambda row: rides.dismounted(row, "host", observer=True), 10)

    def restore(self, leave):
        ctx, game = self.ctx, self.game
        departed = False
        with cleanup(ctx):
            # A departing guest can already be back at the main menu.
            if leave:
                with observing("guest connection"):
                    departed = not field(ctx.game_state("client"), "online", bool)
            if not departed:
                player = check(ctx, "rider before cleanup", body(world(ctx, game), 0x14), rides.riding)
                if player["riding"]:
                    if not self.pressed:
                        ctx.tap_key(game, ACTIVATE_KEY)
                    until(ctx, f"[{self.driver}] player off for cleanup", lambda: body(world(ctx, game), 0x14),
                          lambda row: equals(row.get("riding"), False, "riding"), 15, setup=True)
        if departed:
            with cleanup(ctx):
                ctx.rejoin_client()
        if self.horse is not None:
            # A reused form number is not ours to disable.
            expected = dict(role="own", ridden=False)
            if self.subject is not None:
                expected["subject"] = self.subject
            with cleanup(ctx):
                until(ctx, "[host] horse returned for cleanup", lambda: body(world(ctx, ""), self.horse),
                      lambda row: rides.actor_problems(row, "horse", **expected), 10, setup=True)
                discard_spawn(ctx, self.horse)
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)
            saved = ctx.save_game("", "PartyMountCleanup")
            ctx.wait_for("the horse cleanup can be saved", ctx.saves_written(saved), 15)
