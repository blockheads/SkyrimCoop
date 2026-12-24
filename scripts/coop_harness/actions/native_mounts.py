"""One placed horse and both players. Every wait reads the two games together."""
import math
from contextlib import ExitStack, contextmanager
from time import monotonic

from .input import aim_angles, key
from .mounts import FLANK_GAP, body, forward, look_along, world
from ..checks import mounted_join as joining, rides
from ..checks.inventory import equals
from ..checks.mounts import (
    PLAYERS, approach_problems, contact_problems, guest_can_turn, identities, release_problems, replacements,
    screen_problems, seat_problems, stop_problems, strides, walk_clear_problems,
)
from ..checks.population import one, players
from ..checks.session import field
from ..checks.terrain import STOP_SECONDS
from ..common import CREATED_ID, OUTDOOR_CELL
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, observing, until
from ..objects import AnimTrace
from . import pickup, population
from .mount_trace import RideCapture, save_riders, watch_ride

HORSE = 0x109E3D
PLAINS = "WhiterunWatchtowerExterior"  # Tamriel (0, -4). Its marker is about 310 units from two cell borders.
PLAINS_HEADING = 210  # Level for 1,100 units, the length of one ride. The stop is then 870 units from a border.
ROAD_HEADING = 80  # Riverwood's default heading runs into trees, then a bank where even a solo horse bobs.
BANK_HEADING = 58.73
PAST_THE_ROCK = 50  # its heading. Straight on, a horse that stands 10 units lower wedges against the next rock
LEAST_RIDE = 300
LANDED_SECONDS = 0.3

# docs/design/duo-investigations.md compares these films by name.
GETS_ON = {("host", "driver"): "M1-driver", ("guest", "passenger"): "M2-passenger",
           ("guest", "driver"): "M5-driver", ("host", "passenger"): "M6-passenger"}
GETS_OFF = {("guest", "passenger"): "M3-passenger", ("host", "driver"): "M4-driver", ("guest", "driver"): "M7-both"}
DRIVES = {"host": "W1-host", "guest": "W2-guest"}


def plains_horse(ctx):
    """A free horse on the Whiterun plains, with both players in the session."""
    return checked(Ride(ctx, spawn(ctx, PLAINS, PLAINS_HEADING)))


def riverbank_horse(ctx):
    """A free horse facing the rock and the riverbank at Riverwood. It can keep bobbing where it stops."""
    return checked(Ride(ctx, spawn(ctx, OUTDOOR_CELL, BANK_HEADING), bank=True))


def spawn(ctx, cell, heading):
    population.fresh(ctx, cell)
    connect(ctx)
    return shared_horse(ctx, place_horse(ctx, heading))


@contextmanager
def checked(ride):
    """A measured jump fails the run at the end. It also outlives a later step that cannot finish."""
    try:
        yield ride
    except GameCrash:
        raise
    except Exception as error:
        if not ride.failures:
            raise
        raise ride.ctx.failure(" | ".join([*ride.failures, *ride.missing, str(error)])) from error
    if ride.failures:
        raise ride.ctx.failure(" | ".join(ride.failures + ride.missing))
    if ride.missing:
        raise Inconclusive(" | ".join(ride.missing))


class Ride:
    """The horse's session subject and the last two-game reading that agreed."""

    def __init__(self, ctx, subject, *, bank=False, solo=None):
        self.ctx, self.subject, self.bank, self.solo = ctx, subject, bank, solo
        self.initial = self.last = self.agreed = self.recording = None
        self.start = self.stopped = self.bearing = self.across = None
        self.leaving = ()
        self.failures, self.missing = [], []

    # Getting on

    @contextmanager
    def getting_on(self, who):
        """Put the player at the saddle and trace the climb, or the instant seat behind a driver."""
        role = "passenger" if self.aboard() else "driver"
        if role == "driver":
            self.watch_from_flank(other(who), swap=who == "guest")
        approach(self.ctx, self.subject, who)
        self.expect(f"both games see the {who} beside the saddle", lambda rows: approach_problems(rows, who))
        with watch_ride(self, GETS_ON[who, role], who, boarding=role):
            yield

    def press_activate(self, who):
        self.recording.pressed = key(self.ctx, who, "e", 0.12)

    def expect_free(self):
        self.expect("both games see a free horse", seat_problems)

    def expect_driver(self, who):
        self.expect(f"the {who} alone holds the saddle and steering on both games",
                    lambda rows: self.seats(rows, who))

    def expect_passenger(self, who):
        self.expect(f"the {who} sits with the same driver on both games",
                    lambda rows: self.seats(rows, other(who), passenger=True))

    def expect_games_agree(self, driver):
        """The driver's game moves the horse. The host keeps its registration."""
        until(self.ctx, f"both games follow the {driver}'s ride", lambda: self.movement(driver),
              lambda rows: rides.followed_everywhere(rows, driver), 10)
        check(self.ctx, "rider and horse agree with their copies", self.ctx.check_desync(),
              lambda issues: rides.while_riding(issues, self.subject, driver))

    # Riding

    @contextmanager
    def driving(self, driver):
        """Trace both riders on both games until the horse stands. The bank compares the horse over its rocks."""
        self.start = self.agreed
        trace = watch_ride(self, DRIVES[driver], driver=driver) if self.bank else self.trace_riders(DRIVES[driver])
        with trace:
            yield

    def drive(self, driver):
        """Hold W once while the other player watches the horse stride."""
        self.together(lambda: key(self.ctx, driver, "w", 2.5), lambda: self.expect_strides(driver, 5))

    def face_border(self, driver):
        """Turn the horse along the shortest clear way into another cell."""
        here = self.agreed[driver]["horse"]
        for reach, direction in rides.border_routes(here["position"]):
            try:
                self.across = max(reach, 2 * LEAST_RIDE)
                self.bearing = self.ctx.clear_way(driver, [direction], self.across)
                break
            except GameCrash:
                raise
            except TestFailure:
                continue
        else:
            raise Inconclusive("no clear mounted route across the cell border")
        self.face(driver, self.bearing)

    def face(self, driver, bearing):
        """Turn at once, and wait until the other game shows it: a film of the ride must not catch the riders swinging
        round with their horse."""
        for ref in (f"{self.agreed[driver]['horse']['form']:08X}", "player"):
            self.ctx.console_on(driver, f"{ref}.setangle z {bearing}")
        look_along(self.ctx, driver, bearing)
        self.expect(f"both games show the horse along {bearing}", steady(lambda rows: rides.horses_along(rows, bearing), STOP_SECONDS))

    def drive_across_border(self, driver):
        """Forward into another cell, with the other player watching."""
        self.together(lambda: forward(self.ctx, driver, self.bearing, self.across, 30),
                      lambda: self.expect_strides(driver, 15))

    def together(self, act, watch):
        """ctx.together reports every lane as a failure. Keep a lane's crash or missing evidence."""
        errors = []

        def lane(run):
            def guarded():
                try:
                    run()
                except TestFailure as error:
                    errors.append(error)
            return guarded

        self.ctx.together([lane(act), lane(watch)], sync="start")
        if errors:
            raise max(errors, key=lambda error: (isinstance(error, GameCrash), error.verdict == "FAIL"))

    def expect_strides(self, driver, seconds):
        who, samples = other(driver), []
        label = f"[{who}] the horse takes visible strides during the {driver}'s ride"

        def moving():
            with observing(label):
                row = read(self.ctx, who, self.subject)
                wrong = screen_problems(who, row, PLAYERS[driver], True, adopted=bool(self.solo))
                wrong += rides.seats_replaced(self.start, {who: row})
                horse = row["horse"]
                if len(horse.get("feet", {})) >= 2 and horse["played"]:
                    samples.append(horse)
            if wrong:
                raise self.ctx.failure(" | ".join(wrong))
            return dict(samples=len(samples), strides=strides(samples))

        until(self.ctx, label, moving, lambda row: equals(row["strides"], True, f"{row['samples']} samples, strides"),
              seconds)

    def expect_stopped(self, driver):
        def still_aboard(rows):
            # The bank's trace compares height over the whole ride.
            return (self.seats(rows, driver, passenger=True, horizontal=self.bank)
                    + rides.horses_ridden(self.start, rows, LEAST_RIDE))

        def moved(first, rows):
            return rides.horse_moved(first, rows, horizontal=self.bank)

        self.stopped = self.expect(f"the {driver} drives both riders {LEAST_RIDE} units and stops on both games",
                                   steady(still_aboard, STOP_SECONDS, moved))

    def expect_border_crossed(self):
        check(self.ctx, "both games have the horse in another cell", self.stopped,
              lambda rows: rides.horses_crossed(self.start, rows))

    def expect_same_horse(self):
        self.ctx.name_handle("horse", {who: row["horse"]["form"] for who, row in self.agreed.items()})
        self.ctx.expect("horse", "agree")

    # Getting off

    @contextmanager
    def getting_off(self, who):
        """Trace everyone who leaves. A passenger goes with its driver."""
        driver = self.agreed[who]["horse"]["steering"]
        others = [player for player in self.aboard() if player != who]
        self.leaving = (who, *others) if driver else (who,)
        if driver and not others:
            self.watch_from_flank(other(who), swap=True)
        until(self.ctx, f"[{who}] clear crosshair before dismount", lambda: self.look(who), rides.ready_to_exit, 4)
        with watch_ride(self, GETS_OFF[who, "driver" if driver else "passenger"], *self.leaving):
            yield

    def expect_passenger_off(self, who):
        rows = self.expect_landed(f"the {who} is off and the driver keeps its seat and steering", (who,),
                                  lambda rows: self.seats(rows, other(who)))
        self.note_contact(rows, who)

    def turn_to_saddle(self, who):
        """The former driver turns as soon as it stands. Its passenger can still be landing."""
        rows = self.expect(f"the {who} stands beside the horse it drove",
                           lambda rows: [] if guest_can_turn(rows[who]) else [f"{who} still getting off",
                                                                             *release_problems(rows)],
                           never=self.horse_jumped)
        # The camera is still travelling from behind the horse. Aim from the driver's feet.
        row = rows[who]
        yaw, _ = aim_angles(row["riders"][PLAYERS[who]]["position"], row["horse"]["position"], 0)
        self.ctx.console_on(who, f"player.setangle z {yaw:.3f}")

    def expect_everyone_off(self):
        rows = self.expect_landed("both games show two standing players and a free horse", self.leaving,
                                  release_problems, never=self.horse_jumped)
        for passenger in self.leaving[1:]:
            self.note_contact(rows, passenger)

    def expect_horse_animates(self):
        free = self.agreed
        self.expect("the free horse's graph advances again on the guest", lambda rows: release_problems(rows, free))

    def expect_returned_to_host(self):
        until(self.ctx, "the free horse is the host's on both games", lambda: self.movement(self.leaving[0]),
              rides.returned_to_host, 10)

    def look_at_host(self):
        guest = self.agreed["guest"]
        look_at(self.ctx, "guest", guest["eye"], guest["riders"][PLAYERS["host"]]["position"], 70)
        self.ctx.held_a_frame("guest")

    def walk_clear(self, who):
        """The guest steps right. The host backs away past the horse's tail."""
        key(self.ctx, who, *(("d", 0.75) if who == "guest" else ("s", 1.5)))

    def expect_clear(self, who):
        before = self.agreed
        self.expect(f"the {who} is clear of the horse and both capsules are solid again",
                    lambda rows: walk_clear_problems(before, rows, who))

    def expect_both_clear(self):
        clear = self.agreed
        self.expect_landed("both players stand clear with normal collision", tuple(PLAYERS),
                           lambda rows: release_problems(rows, clear) + contact_problems(rows, "host", clear=True))

    # Reading both games

    def expect(self, label, problems, seconds=15, *, never=lambda rows: []):
        """Wait for agreement. A replaced actor or seat, or anything `never` finds, fails at once."""
        def seen():
            with observing(label):
                self.last = {who: self.look(who) for who in PLAYERS}
                wrong = self.replaced(self.last) + never(self.last)
            if self.recording:
                self.recording.drain_if_due()
            if wrong:
                raise self.ctx.failure(f"{label}: " + " | ".join(wrong))
            return self.last

        def judged(rows):
            with observing(label):
                return problems(rows)

        self.agreed = until(self.ctx, label, seen, judged, seconds)
        if self.initial is None:
            self.initial = identities(self.agreed)
        return self.agreed

    def expect_landed(self, label, departing, problems, **kwargs):
        """Standing in the graph can precede the drop. Watch through the first steps with collision back on."""
        def grounded(rows):
            return problems(rows) + [f"[{who}] still off the ground" for who in departing
                                     if not rows[who]["riders"].get(PLAYERS[who], {}).get("grounded")]

        return self.expect(label, steady(grounded, LANDED_SECONDS), **kwargs)

    def replaced(self, rows):
        problems = replacements(self.initial, rows) if self.initial else []
        if self.agreed:
            problems += rides.seats_replaced(self.agreed, rows)
        horse = rows["host"]["horse"]
        if self.solo and horse["handle"]:
            problems += joining.original(horse, self.solo)
        return problems

    def look(self, who):
        return read(self.ctx, who, self.subject)

    def aboard(self):
        return [who for who, number in PLAYERS.items() if self.agreed[who]["riders"][number]["interaction"]]

    def seats(self, rows, driver, passenger=False, **kwargs):
        return seat_problems(rows, PLAYERS[driver], passenger, adopted=bool(self.solo), **kwargs)

    def horse_jumped(self, rows):
        return stop_problems(self.stopped, rows)

    def note_contact(self, rows, passenger):
        self.failures += [f"{passenger} landing: {issue}" for issue in contact_problems(rows, passenger)]

    def movement(self, rider):
        """Which game animates the horse, and who rides it, from each game's own actors."""
        rows = {}
        for who, row in self.agreed.items():
            view, form = world(self.ctx, who), row["horse"]["form"]
            with observing(f"[{who}] horse graph"):
                graphs = self.ctx.graph_stream(self.ctx.game(who), {})["actors"]
                writer = next((field(graph, "role", str) for graph in graphs
                               if graph["session_id"] == self.subject and graph["form"] == form), "absent")
            rows[who] = dict(horse=body(view, form), rider=body(view, row["riders"][PLAYERS[rider]]["form"]),
                             writer=writer)
        return rows

    @contextmanager
    def trace_riders(self, section):
        ctx = self.ctx
        forms = {who: [0x14, row["riders"][PLAYERS[other(who)]]["form"]] for who, row in self.agreed.items()}
        capture = RideCapture(ctx)
        animation = AnimTrace(ctx, "riders", {ctx.game(who).name: dict(zip(ids, ("player", "copy"))) for who, ids in forms.items()})
        try:
            with animation, ExitStack() as stack:
                for who, ids in forms.items():
                    capture.start(stack, who, ids)
                self.recording = capture
                yield
        finally:
            self.recording = None
            with cleanup(ctx):
                save_riders(self, section, forms, capture, animation)

    def watch_from_flank(self, who, *, swap):
        # Both drivers climb on the left.
        row = self.agreed[who]
        if row["riders"][PLAYERS[who]]["interaction"]:
            raise self.ctx.failure(f"[{who}] still mounted before observation")
        horse = row["horse"]
        # Stand a little behind the horse at Riverwood's road sign so the post stays out of the shot.
        angle = 115 if swap and not self.bank else 90
        self.ctx.place_before(who, horse["form"], 350, bearing=(math.degrees(horse["yaw"]) - angle) % 360)
        aim_at_horse(self.ctx, self.subject, who, 130)


def solo_horse(ctx):
    """A horse beside the host at Riverwood, before any session exists."""
    population.fresh(ctx, OUTDOOR_CELL)
    created = place_horse(ctx)

    def placed():
        with observing("solo horse"):
            horse = created(ctx.player_command("host", {"cmd": "population"})["actors"])
            fade = field(host_actor(ctx, horse["form"]), "mod", dict).get("fade_state") if horse else None
            return dict(horse=horse, fade_state=fade)

    horse = until(ctx, "the solo horse finishes fading in", placed, joining.ready, 15, setup=True)["horse"]
    return SoloHorse(ctx, horse, created)


def host_actor(ctx, form):
    return field(ctx.player_command("host", {"cmd": "actor", "actor": form}), "actor", dict)


class SoloHorse:
    """Mount status needs a session. Read the host's own actors until it starts one."""

    def __init__(self, ctx, horse, created):
        self.ctx, self.horse, self.created = ctx, horse, created

    def board(self):
        flank(self.ctx, "host", self.horse)
        self.ctx.held_a_frame("host")
        self.ctx.activate_ref("host", self.horse["form"], "horse")

    def expect_seated(self):
        ctx, form = self.ctx, self.horse["form"]

        def seat():
            with observing("solo seat"):
                player, mount = host_actor(ctx, 0x14), host_actor(ctx, form)
                place = field(player, "placement", dict)
                row = dict(form=form, sit=field(player, "state", dict).get("sit_sleep"), riding=place.get("riding"),
                           changing=place.get("getting_on_off"), ridden=field(mount, "placement", dict).get("ridden"))
                if not joining.link_problems(row):
                    row.update(ctx.graph_bools("host", "bIsRiding", "bIsSynced"))
                    row["horse_synced"] = ctx.graph_bools("host", "bIsSynced", actor=form).get("bIsSynced")
                return row

        until(ctx, "the host is seated before any session, both entry clips finished", seat, joining.seated, 15,
              setup=True)

    def guest_joins(self):
        """The host starts a session from the saddle and the guest joins it."""
        connect(self.ctx)
        return checked(Ride(self.ctx, shared_horse(self.ctx, self.created), solo=self.horse))


def other(who):
    return "guest" if who == "host" else "host"


def steady(problems, seconds, moved=lambda first, rows: False):
    """Agreement has to last. Any problem or movement starts the wait again."""
    first = since = None

    def lasting(rows):
        nonlocal first, since
        if found := problems(rows):
            first = None
            return found
        if first is None or moved(first, rows):
            first, since = rows, monotonic()
        return [] if monotonic() - since >= seconds else [f"not steady for {seconds}s yet"]

    return lasting


def connect(ctx):
    pickup.connect(ctx)
    with observing("guest transfer"):
        transfer = field(ctx.player_command("guest", {"cmd": "status"}), "session", dict).get("transfer")
    check(ctx, "guest installed the host's world", transfer, lambda value: equals(value, True, "transfer"))
    population.census(ctx, "both player copies are animating before the ride",
                      lambda h, g: players(h, g, 1, 2), timeout=20)


def place_horse(ctx, heading=ROAD_HEADING):
    """Spawn a horse facing the same way as the host. Returns how to find it among the host's actors."""
    with observing("horses before placement"):
        before = ctx.player_command("host", {"cmd": "population"})["actors"]
        existing = {row["form"] for row in before if row["base"] == HORSE}
    ctx.console_on("host", f"player.setangle z {heading}")
    ctx.held_a_frame("host")
    ctx.console_on("host", f"player.placeatme {HORSE:X} 1")

    def created(host):
        return one([row for row in host if row["form"] >= CREATED_ID and row["form"] not in existing],
                              "base", HORSE)

    return created


def shared_horse(ctx, created):
    rows = population.census(ctx, "one new horse with a moving graph on the guest",
                             lambda h, g: joining.shared(h, g, created(h)), timeout=20)
    return created(rows["host"]["actors"])["subject"]


def read(ctx, who, subject):
    with observing(f"[{who}] mount status"):
        return ctx.player_command(who, {"cmd": "mount_status", "subject": subject})


def flank(ctx, who, horse, partner=None):
    x, y, _ = horse["position"]
    bearing = math.degrees(horse["yaw"]) + (90 if who == "host" else -90)
    angle = math.radians(bearing)
    near = x + FLANK_GAP * math.sin(angle), y + FLANK_GAP * math.cos(angle)
    # Dismount can leave the previous driver on the next player's usual approach.
    if partner and not partner["interaction"] and math.dist(near, partner["position"][:2]) < 100:
        bearing += 180
    # From rocks 116 units or more above the horse, a player lost the Ride prompt or did not reach the saddle.
    ctx.place_before(who, horse["form"], FLANK_GAP, bearing=bearing % 360, rise=100)


def approach(ctx, subject, who):
    """Stand the unmounted player at the horse's side. A shot below the saddle avoids selecting the driver."""
    number = PLAYERS[who]

    def here():
        return read(ctx, who, subject)

    before = here()
    if before["riders"][number]["interaction"]:
        raise ctx.failure(f"[{who}] still linked before staging: {before}")
    flank(ctx, who, before["horse"], before["riders"][PLAYERS[other(who)]])
    until(ctx, f"[{who}] beside the horse in first person", here, lambda row: rides.beside(row, number, FLANK_GAP), 5,
          setup=True)
    aim_at_horse(ctx, subject, who, 75)
    until(ctx, f"[{who}] crosshair offers Ride on this horse", here, rides.offers_ride, 5)


def aim_at_horse(ctx, subject, who, height):
    # The camera can keep lowering after a dismount even when the player is on the ground.
    now = read(ctx, who, subject)

    def settling():
        nonlocal now
        ctx.held_a_frame(who)
        before, now = now, read(ctx, who, subject)
        return dict(before=before, now=now)

    row = until(ctx, f"[{who}] camera settles beside the horse", settling, rides.camera_still, 5, setup=True)["now"]
    look_at(ctx, who, row["eye"], row["horse"]["position"], height)


def look_at(ctx, who, eye, position, height):
    yaw, pitch = aim_angles(eye, position, height)
    ctx.console_on(who, f"player.setangle z {yaw:.3f}")
    ctx.console_on(who, f"player.setangle x {pitch:.3f}")
