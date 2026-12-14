"""Both players drive the same horse, board with E and get off again in Riverwood."""
# hand-written: observe the actual single slot, each native installation and the copy's rendered gait.
import json
import math
from contextlib import contextmanager
from time import monotonic

from . import pickup, population
from .mount_trace import watch_drive, watch_ride
from ..actions.input import aim_angles, key
from ..actions.physics import place_before
from ..checks import mounted_join as joining
from ..checks.inventory import equals
from ..checks.population import players
from ..checks.session import field
from ..checks.mounts import (
    PLAYERS, approach_problems, contact_problems, guest_can_turn, identities, release_problems, replacements,
    screen_problems, seat_problems, stop_problems, strides, walk_clear_problems,
)
from ..checks.terrain import STOP_DISTANCE, STOP_SECONDS
from ..common import CREATED_ID
from ..errors import Inconclusive
from ..evidence import check, observing, until
from ..utilities import log

HORSE = 0x109E3D
FLANK_GAP = 130
ROAD_HEADING = 80
BANK_HEADING = 58.73


def run(ctx):
    """Ride together, restore the driver's slot on passenger exit, then swap drivers and leave as a pair."""
    with checked_ride(ctx, spawn(ctx, ROAD_HEADING)) as ride:
        stopped = both_drives(ride)
        driver_gets_off(ride, "guest", stopped)
        clear = walk_clear(ride, "host")
        look_at_host(ctx, clear["guest"])
        ride.landed("both players standing clear with normal collision", ("host", "guest"),
                    lambda rows: release_problems(rows, clear) + contact_problems(rows, "host", clear=True))


def bank(ctx):
    """Follow the original heading over the rock. End at the second stop, which can keep bobbing."""
    with checked_ride(ctx, spawn(ctx, BANK_HEADING), bank=True) as ride:
        both_drives(ride)


def both_drives(ride):
    ride.until("both games see a free horse", seat_problems)
    host = board_driver(ride, "host")
    stopped = ride_together(ride, "host", "guest", host)
    passenger_gets_off(ride, stopped)
    alone = ride.last
    clear = walk_clear(ride, "guest")
    ride.check_link(alone, clear, "1")
    driver_gets_off(ride, "host", stopped)

    guest = board_driver(ride, "guest")
    return ride_together(ride, "guest", "host", guest)


def board_driver(ride, driver):
    watch_from_flank(ride, "guest" if driver == "host" else "host", swap=driver == "guest")
    return board(ride, driver, driver)


def ride_together(ride, driver, passenger, solo, *, adopted=False):
    number = PLAYERS[driver]
    both = board(ride, passenger, driver, adopted=adopted)
    ride.check_link(solo, both, number)
    return drive(ride, driver, both, adopted=adopted)


def board(ride, who, driver, *, adopted=False):
    passenger = who != driver
    if passenger:
        section = "M2-passenger" if driver == "host" else "M6-passenger"
        label = f"{who} joins the same driver on both games"
    else:
        section = "M1-driver" if driver == "host" else "M5-driver"
        label = f"{who} controls the horse and the entry pair has ended"
    log(f"{section}  {who} {'takes the passenger seat' if passenger else 'climbs into the saddle'}.")
    approach(ride.ctx, ride.subject, who)
    ride.until(f"both games see {who} beside the saddle", lambda rows: approach_problems(rows, who))
    with watch_ride(ride, section, who, boarding="passenger" if passenger else "driver") as capture:
        capture.pressed = key(ride.ctx, who, "e", 0.12)
        return ride.until(label, lambda rows: seat_problems(rows, PLAYERS[driver], passenger, adopted=adopted))


def passenger_gets_off(ride, stopped, *, adopted=False):
    log("M3  Watch host view. Guest gets off first. Host keeps steering.")
    ready_to_exit(ride, "guest")
    with watch_ride(ride, "M3-passenger", "guest") as capture:
        capture.pressed = key(ride.ctx, "guest", "e", 0.12)
        alone = ride.landed("guest exit restores the original driver's slot and steering", ("guest",),
                            lambda rows: seat_problems(rows, "1", adopted=adopted))
        ride.check_link(stopped, alone, "1")
        ride.failures.extend(f"M3 {issue}" for issue in contact_problems(alone, "guest"))


def walk_clear(ride, passenger):
    """Check both capsules after a real step away from the horse."""
    before = ride.last
    if passenger == "guest":
        log("M3  Guest steps right while the host keeps the saddle.")
        key(ride.ctx, "guest", "d", 0.75)
        filename = "walk-clear.json"
    else:
        log("M7  Host steps back along the road, past the horse's tail.")
        key(ride.ctx, "host", "s", 1.5)
        filename = "walk-clear-both.json"
    clear = ride.until(f"{passenger} clear of the horse, both capsules solid again",
                       lambda rows: walk_clear_problems(before, rows, passenger))
    for who, row in clear.items():
        moved = math.dist(before[who]["horse"]["position"], row["horse"]["position"])
        log(f"[{who}] horse moved {moved:.1f} units in 3D as the {passenger} walked clear")
    if folder := vars(ride.ctx).get("run_dir"):
        (folder / filename).write_text(json.dumps(dict(before=before, after=clear), indent=2) + "\n")
    return clear


def look_at_host(ctx, guest):
    look_at(ctx, "guest", guest["eye"], guest["riders"][PLAYERS["host"]]["position"], 70)
    ctx.held_a_frame("guest")


def driver_gets_off(ride, driver, stopped):
    if driver == "host":
        section, departing = "M4-driver", ("host",)
        log("M4  Watch guest view. Host gets off alone.")
        watch_from_flank(ride, "guest", swap=True)
    else:
        section, departing = "M7-both", ("guest", "host")
        log("M7  Watch both screens. Guest gets off with the host still aboard.")

    turn = driver == "guest"

    def watch_exit(rows):
        nonlocal turn
        if problems := stop_problems(stopped, rows):
            raise ride.ctx.failure(" | ".join(problems))
        guest = rows["guest"]
        if turn and guest_can_turn(guest):
            # The camera is still travelling from behind the horse. Face it from the driver's feet.
            yaw, _ = aim_angles(guest["riders"][PLAYERS["guest"]]["position"], guest["horse"]["position"], 0)
            log("M7  Guest turns toward the saddle after stepping down.")
            ride.ctx.console_on("guest", f"player.setangle z {yaw:.3f}")
            turn = False
        return release_problems(rows)

    ready_to_exit(ride, driver)
    with watch_ride(ride, section, *departing) as capture:
        capture.pressed = key(ride.ctx, driver, "e", 0.12)
        free = ride.landed(f"{driver} exits, both games show two standing players and a free horse", departing,
                           watch_exit)
        if driver == "guest":
            ride.failures.extend(f"M7 {issue}" for issue in contact_problems(free, "host"))
            log("M7  Guest looks at the host after landing.")
            look_at_host(ride.ctx, free["guest"])
        ride.until("the free horse's graph advances again on the guest", lambda rows: release_problems(rows, free))


@contextmanager
def checked_ride(ctx, subject, *, bank=False):
    """Keep an earlier measured failure if the next section cannot finish."""
    ride = Ride(ctx, subject, bank=bank)
    try:
        yield ride
    except Exception as error:
        if not ride.failures:
            raise
        raise ctx.failure(" | ".join([*ride.failures, *ride.missing, str(error)])) from error
    ride.check_transitions()


class Ride:
    """Hold the subject through both drives. Every wait reads each game once per poll."""

    def __init__(self, ctx, subject, *, bank=False):
        self.ctx = ctx
        self.subject = subject
        self.bank = bank
        self.initial = None
        self.last = None
        self.recording = None
        self.failures = []
        self.missing = []

    def check_transitions(self):
        # A measured jump must fail the run, even if it was safe to keep riding.
        if self.failures:
            raise self.ctx.failure(" | ".join(self.failures + self.missing))
        if self.missing:
            raise Inconclusive(" | ".join(self.missing))

    def until(self, label, check, timeout=15):
        problems = []

        def observed():
            self.last = {who: read(self.ctx, who, self.subject) for who in PLAYERS}
            if self.recording:
                self.recording.drain_if_due()
            if self.initial and (changed := replacements(self.initial, self.last)):
                raise self.ctx.failure(" | ".join(changed))
            problems[:] = check(self.last)
            return None if problems else self.last

        try:
            rows = self.ctx.wait_for(label, observed, timeout, explain=lambda: " | ".join(problems))
        except Exception:
            if self.last:
                try:
                    folder = vars(self.ctx).get("run_dir") or vars(self.ctx).get("review_dir") or self.ctx.new_run_dir("mounts")
                    path = folder / "last.json"
                    path.write_text(json.dumps(self.last, indent=2) + "\n")
                    log(f"Last mount observations: {path}")
                except OSError as error:
                    log(f"Could not save mount observations: {error}")
            raise
        if self.initial is None:
            self.initial = identities(rows)
        return rows

    def check_link(self, before, after, number):
        for who in PLAYERS:
            if before[who]["riders"][number]["serial"] != after[who]["riders"][number]["serial"]:
                raise self.ctx.failure(f"[{who}] rider {number} seat replaced")

    def landed(self, label, departing, check):
        """Standing in the graph can precede the drop. Watch through the first steps with collision back on."""
        since = None

        def settled(rows):
            nonlocal since
            problems = check(rows)
            for player in departing:
                if not rows[player]["riders"].get(PLAYERS[player], {}).get("grounded"):
                    problems.append(f"[{player}] still off the ground")
            if problems:
                since = None
                return problems
            now = monotonic()
            if since is None:
                since = now
            return [] if now - since >= 0.3 else ["waiting for 0.3s on the ground with collision"]

        return self.until(label, settled)


def mounted_join(ctx):
    """A solo Riverwood rider starts hosting. The guest rides along, then each player gets off with E."""
    population.fresh(ctx, "Riverwood")
    created = place_horse(ctx)
    horse = board_solo(ctx, created)
    connect(ctx)
    subject = shared_horse(ctx, created)
    with checked_ride(ctx, subject) as ride:
        def adopted(rows):
            current = rows["host"]["horse"]
            if current.get("handle"):
                check(ctx, "hosting kept the solo horse", current, lambda row: joining.original(row, horse))
            return seat_problems(rows, "1", adopted=True)

        solo = ride.until("guest sees the host's adopted seat", adopted)
        log(f"[host] adopted seat {solo['host']['riders']['1']['serial']} on horse subject {subject}")
        stopped = ride_together(ride, "host", "guest", solo, adopted=True)
        passenger_gets_off(ride, stopped, adopted=True)
        driver_gets_off(ride, "host", stopped)


def board_solo(ctx, created):
    # Before hosting there is no mount port view or shared subject.
    def actor(form):
        return field(ctx.player_command("host", {"cmd": "actor", "actor": form}), "actor", dict)

    def placed():
        with observing("solo horse"):
            horse = created(ctx.player_command("host", {"cmd": "population"})["actors"])
            fade = field(actor(horse["form"]), "mod", dict).get("fade_state") if horse else None
            return dict(horse=horse, fade_state=fade)

    horse = until(ctx, "the solo horse finishes fading in", placed, joining.ready, 15, setup=True)["horse"]
    form = horse["form"]
    flank(ctx, "host", horse)
    ctx.held_a_frame("host")
    ctx.activate_ref("host", form, "horse")

    def seat():
        with observing("solo seat"):
            player, mount = actor(0x14), actor(form)
            place = field(player, "placement", dict)
            row = dict(form=form, sit=field(player, "state", dict).get("sit_sleep"), riding=place.get("riding"),
                       changing=place.get("getting_on_off"), ridden=field(mount, "placement", dict).get("ridden"))
            if not joining.link_problems(row):
                row.update(ctx.graph_bools("host", "bIsRiding", "bIsSynced"))
                row["horse_synced"] = ctx.graph_bools("host", "bIsSynced", actor=form).get("bIsSynced")
            return row

    last = until(ctx, "host seated before starting a session, both entry clips finished", seat, joining.seated,
                 15, setup=True)
    log(f"[host] solo seat on {form:X} handle {horse['handle']}, {last}")
    return horse


def connect(ctx):
    pickup.connect(ctx)
    with observing("guest transfer"):
        transfer = field(ctx.player_command("guest", {"cmd": "status"}), "session", dict).get("transfer")
    check(ctx, "guest installed the host's world", transfer, lambda value: equals(value, True, "transfer"))
    population.census(ctx, "both player copies are animating before the ride",
                      lambda h, g: players(h, g, 1, 2), timeout=20)


def place_horse(ctx, heading=ROAD_HEADING):
    with observing("horses before placement"):
        before = ctx.player_command("host", {"cmd": "population"})["actors"]
        existing = {row["form"] for row in before if row["base"] == HORSE}
    # The default Riverwood heading runs into trees, then a bank where even a solo horse bobs.
    # Set the heading before spawning. Both rides use the same unassisted W press.
    ctx.console_on("host", f"player.setangle z {heading}")
    ctx.held_a_frame("host")
    ctx.console_on("host", f"player.placeatme {HORSE:X} 1")

    def created(host):
        return population.one([row for row in host if row["form"] >= CREATED_ID and row["form"] not in existing],
                              "base", HORSE)

    return created


def shared_horse(ctx, created):
    rows = population.census(ctx, "one new horse with a moving graph on the guest",
                             lambda h, g: joining.shared(h, g, created(h)), timeout=20)
    return created(rows["host"]["actors"])["subject"]


def spawn(ctx, heading):
    population.fresh(ctx, "Riverwood")
    connect(ctx)
    return shared_horse(ctx, place_horse(ctx, heading))


def read(ctx, who, subject):
    return ctx.player_command(who, {"cmd": "mount_status", "subject": subject})


def flank(ctx, who, horse, other=None):
    x, y, _ = horse["position"]
    bearing = math.degrees(horse["yaw"]) + (90 if who == "host" else -90)
    angle = math.radians(bearing)
    near = x + FLANK_GAP * math.sin(angle), y + FLANK_GAP * math.cos(angle)
    # Dismount can leave the previous driver on the next player's usual approach.
    if other and not other["interaction"] and math.dist(near, other["position"][:2]) < 100:
        bearing += 180
    place_before(ctx, who, horse["form"], FLANK_GAP, bearing=bearing % 360)


def watch_from_flank(ride, who, *, swap=False):
    # Both drivers climb on the left.
    row = ride.last[who]
    if row["riders"][PLAYERS[who]]["interaction"]:
        raise ride.ctx.failure(f"[{who}] still mounted before observation")
    horse = row["horse"]
    # Stand a little behind the horse at the road sign so the post stays out of the shot.
    flank_angle = 115 if swap and not ride.bank else 90
    ride.ctx.place_before(who, horse["form"], 350, bearing=(math.degrees(horse["yaw"]) - flank_angle) % 360)
    aim_at_horse(ride.ctx, ride.subject, who, 130)


def aim_at_horse(ctx, subject, who, height):
    # The camera can keep lowering after a dismount even when the player is on the ground.
    eye = read(ctx, who, subject)["eye"]

    def settled():
        nonlocal eye
        ctx.held_a_frame(who)
        row = read(ctx, who, subject)
        previous, eye = eye, row["eye"]
        return row if math.dist(eye, previous) < 1 else None

    row = ctx.wait_for(f"[{who}] camera settles beside the horse", settled, 5)
    look_at(ctx, who, row["eye"], row["horse"]["position"], height)


def look_at(ctx, who, eye, position, height):
    yaw, pitch = aim_angles(eye, position, height)
    ctx.console_on(who, f"player.setangle z {yaw:.3f}")
    ctx.console_on(who, f"player.setangle x {pitch:.3f}")


def approach(ctx, subject, who):
    # Only stage the unmounted player. A flank shot below the saddle avoids selecting the driver.
    def here():
        nonlocal last
        last = read(ctx, who, subject)
        return last

    last = before = read(ctx, who, subject)
    if before["riders"][PLAYERS[who]]["interaction"]:
        raise ctx.failure(f"[{who}] still linked before staging: {before}")
    other = before["riders"]["1" if who == "guest" else "2"]
    flank(ctx, who, before["horse"], other)

    def beside():
        row = here()
        # The checked placement can choose another clear bearing at the same distance.
        gap = math.dist(row["riders"][PLAYERS[who]]["position"][:2], row["horse"]["position"][:2])
        return row.get("first_person") and abs(gap - FLANK_GAP) < 10

    ctx.wait_for(f"[{who}] beside the horse in first person", beside, 5, explain=lambda: str(last))
    aim_at_horse(ctx, subject, who, 75)

    def offered():
        row = here()
        return row["target"] == row["horse"]["form"] and row["ride_prompt"]

    ctx.wait_for(f"[{who}] crosshair offers Ride on this horse", offered, 5, explain=lambda: str(last))


def drive(ride, driver, start, *, adopted=False):
    ctx = ride.ctx
    other = "guest" if driver == "host" else "host"
    number = PLAYERS[driver]
    samples = []

    def moving():
        row = read(ctx, other, ride.subject)
        if problems := screen_problems(other, row, number, True, adopted=adopted):
            raise ctx.failure(" | ".join(problems))
        for rider in PLAYERS.values():
            if row["riders"][rider]["serial"] != start[other]["riders"][rider]["serial"]:
                raise ctx.failure(f"[{other}] rider {rider} seat replaced while moving")
        horse = row["horse"]
        if len(horse.get("feet", {})) >= 2 and horse["played"]:
            samples.append(horse)
        return strides(samples)

    def watch():
        ctx.wait_for(f"[{other}] the horse takes visible strides during {driver}'s ride", moving, 5,
                     explain=lambda: f"{len(samples)} drawn samples with hoof positions and playback")

    resting = None

    def stopped(rows):
        nonlocal resting
        # On the bank we compare height over the full window in bank_motion.
        problems = seat_problems(rows, number, True, adopted=adopted, horizontal=ride.bank)
        positions = {who: row["horse"]["position"] for who, row in rows.items()}
        for who, point in positions.items():
            moved = math.dist(start[who]["horse"]["position"][:2], point[:2])
            if moved < 300:
                problems.append(f"[{who}] horse moved {moved:.1f} units, expected at least 300")
        if problems:
            resting = None
            return problems
        if ride.bank:
            positions = {who: point[:2] for who, point in positions.items()}
        if not resting or any(math.dist(point, resting[1][who]) >= STOP_DISTANCE for who, point in positions.items()):
            resting = monotonic(), positions
        return [] if monotonic() - resting[0] >= STOP_SECONDS else [f"horse has not stopped for {STOP_SECONDS}s"]

    with watch_drive(ride, driver):
        ctx.together([lambda: key(ctx, driver, "w", 2.5), watch], sync="start")
        log(f"[{other}] horse gait over {len(samples)} samples, playback {samples[0]['played']} -> {samples[-1]['played']}")
        end = ride.until(f"{driver} drives both riders 300 units and stops on both games", stopped)
    for rider in PLAYERS.values():
        ride.check_link(start, end, rider)
    return end


def ready_to_exit(ride, who):
    last = {}

    def clear():
        nonlocal last
        last = read(ride.ctx, who, ride.subject)
        return last["target"] in (0, last["horse"]["form"]) and last.get("mount_camera")

    ride.ctx.wait_for(f"[{who}] clear crosshair before dismount", clear, 4,
                      explain=lambda: f"target={last['target']:X}, mount_camera={last.get('mount_camera')}")
