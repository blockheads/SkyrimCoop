"""Horses the party rides: a placed one that travels or crosses a border, and a /spawn one shared on the plains.

The host keeps each horse's NPC registration. The driver's game moves it."""
import math
from contextlib import contextmanager

from .actors import discard_spawn, spawn_actor, spawn_session
from .mounts import FLANK_GAP, body, fade, forward, player_copy, position, screen, world
from .physics import place_before
from .travel import starting_cell
from ..checks import rides
from ..checks.inventory import equals, point
from ..checks.session import field
from ..common import ACTIVATE_KEY, HOME_CELL, HORSE, INN_DOOR_OUTSIDE, INSTANCE, OUTDOOR_CELL
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, observing, until

RIVERWOOD = (OUTDOOR_CELL,)
PLAINS = ("Whiterun plains", "cow Tamriel 0 -4")
ARRIVAL_GAP = 500  # Actor::FastTravel 40445 puts the horse beside its rider's destination


@contextmanager
def horse_for(ctx, rider, *, at=PLAINS):
    """A free horse beside the host for one player to ride. Afterwards it is gone and the party is home."""
    ctx.both_go(*at)
    ride = RoundTrip(ctx, INSTANCE[rider])
    try:
        yield ride
    finally:
        ride.restore()


def roundtrip(ctx, riding_game="client", *, cross_border=False, leave=False, follow=False):
    """One whole ride for the interactive mount_roundtrip verb."""
    with horse_for(ctx, screen(riding_game), at=PLAINS if cross_border or follow else RIVERWOOD) as ride:
        ride.board()
        if follow:
            ride.host_fast_travels()
            ride.expect_horse_beside_rider()
        if cross_border:
            ride.cross_border()
        if leave:
            ride.disconnect()
        else:
            ride.dismount()


@contextmanager
def party_horse(ctx):
    """One saddled horse from /spawn on the Whiterun plains. Both riders are off before it is removed."""
    try:
        ctx.scene(at=PLAINS[1], pin=False)
        ctx.spawn_horse()
        yield PartyHorse(ctx)
    finally:
        for who in ("guest", "host"):  # a deleted horse lets go of one rider only (41535)
            with cleanup(ctx):
                if body(world(ctx, INSTANCE[who]), 0x14)["riding"]:
                    ctx.get_off(INSTANCE[who])
        with cleanup(ctx):
            ctx.unstage()


class PartyHorse:
    """The horse is the handle "horse" on both games."""

    def __init__(self, ctx):
        self.ctx = ctx

    def board(self, who):
        """Activate it once from the player's own flank. Both games seat the player."""
        ctx, game = self.ctx, INSTANCE[who]
        with observing(f"[{who}] horse's heading"):
            yaw = math.degrees(point(self.seen_by(who)["rotation"], "horse rotation")[2])
        place_before(ctx, game, "horse", FLANK_GAP, bearing=(yaw + (90 if who == "host" else -90)) % 360)
        ctx.use(game, "horse")
        ctx.wait_seated(game)
        ctx.passenger_seated(game, "horse")

    def seen_by(self, who):
        game = INSTANCE[who]
        return body(world(self.ctx, game), self.ctx.resolve("horse", game))

    def turn(self, who, bearing):
        """Face the horse and its rider along a bearing in the rider's game."""
        for ref in (f"{self.ctx.resolve('horse', INSTANCE[who]):08X}", "player"):
            self.ctx.console_on(INSTANCE[who], f"{ref}.setangle z {bearing}")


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
        self.left = False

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
        shown = sum((actor.get("mod") or {}).get("session_id") == self.subject for actor in view.values())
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
        row = dict(horse=horse, shown=shown, rider=body(view, 0x14 if rider == self.driver else copy))
        if writer and horse:
            with observing(f"[{who}] horse graph"):
                graphs = self.ctx.graph_stream(self.ctx.game(who), {})["actors"]
                row["writer"] = next((field(graph, "role", str) for graph in graphs
                                      if graph["session_id"] == self.subject and graph["form"] == form), "absent")
        return row

    def host_fast_travels(self):
        """The host's map trip to Riverwood's inn takes the whole party."""
        ctx = self.ctx
        guest_from = starting_cell(ctx, "client")
        self.travelled = True
        ctx.travel("", lambda: ctx.console_on("", f"fasttravel {INN_DOOR_OUTSIDE:X}"), starting_cell(ctx, ""))
        ctx.follows("client", guest_from)
        ctx.players_together("after the host's fast travel")

    def expect_horse_beside_rider(self):
        """Skyrim can put the rider on foot for the trip. Both games have to agree, with one horse next to it."""
        until(self.ctx, f"both games show the {self.driver} with its horse at the destination",
              lambda: {who: self.mount(who, writer=False) for who in rides.SCREENS},
              lambda rows: rides.arrived(rows, ARRIVAL_GAP), 15)
        until(self.ctx, "rider and horse agree with their copies after the trip", self.ctx.check_desync,
              lambda issues: rides.while_riding(issues, self.subject, self.driver), 10)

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
        start = forward(ctx, game, bearing, "the mounted player rides across an exterior cell border",
                        rides.crossed, 30)

        def locations():
            horse = self.mount(self.observer, writer=False)["horse"]
            return dict(horse=horse, rider=position(ctx, game), start=start)

        stopped = until(ctx, "observer's horse follows the rider across the border", locations, rides.followed, 10)
        check(ctx, "rode at least 100 units", stopped,
              lambda row: rides.distance_ridden(row["rider"], row["start"], 100))

    def disconnect(self):
        self.left = True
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

    def restore(self):
        ctx, game = self.ctx, self.game
        departed = False
        with cleanup(ctx):
            # A departing guest can already be back at the main menu.
            if self.left:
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
