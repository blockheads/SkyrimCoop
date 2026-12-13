"""Both players drive the same horse, board with E and get off again in Riverwood."""
# hand-written: observe the actual single slot, each native installation and the copy's rendered gait.
import math
from itertools import combinations
from time import monotonic

from . import carry, pickup, population
from ..common import CREATED_ID
from ..utilities import log


HORSE = 0x109E3D
PLAYERS = {"host": "1", "guest": "2"}


def connect(ctx):
    pickup.connect(ctx)
    if ctx.player_command("guest", {"cmd": "status"})["session"].get("transfer") is not True:
        raise ctx.failure("The guest did not install the host's world")
    population.observe(ctx, "both player copies are animating before the ride",
                       lambda h, g: population.player_ready(h, 2) and population.player_ready(g, 1), timeout=20)


def place_horse(ctx):
    before = ctx.player_command("host", {"cmd": "population"})["actors"]
    existing = {row["form"] for row in before if row["base"] == HORSE}
    ctx.console_on("host", f"player.placeatme {HORSE:X} 1")

    def created(host):
        return population.one([row for row in host if row["form"] >= CREATED_ID and row["form"] not in existing],
                              "base", HORSE)

    return created


def shared_horse(ctx, created):
    def matched(host, guest):
        owner = created(host)
        copy = population.representative(host, guest, owner)
        return population.follows(owner, copy) and copy["graph_tick"] > 0

    rows = population.observe(ctx, "one new horse with a moving graph on the guest", matched, timeout=20)
    return created(rows["host"]["actors"])["subject"]


def spawn(ctx):
    population.fresh(ctx, "Riverwood")
    connect(ctx)
    return shared_horse(ctx, place_horse(ctx))


def read(ctx, who, subject):
    return ctx.player_command(who, {"cmd": "mount_status", "subject": subject})


def ready(body):
    return (body["root"] is not None and body["handle"] and body["life"]
            and not (body["dead"] or body["changing"] or body["paired"]))


def riding(row, driver, passenger, *, adopted=False):
    """Check the engine handles independently of the installation reported by the port."""
    horse, riders = row["horse"], row["riders"]
    if not ready(horse) or set(riders) != set(PLAYERS.values()):
        return False
    aboard = set(PLAYERS.values()) if passenger else ({driver} if driver else set())
    if len({horse["handle"], riders["1"]["handle"], riders["2"]["handle"]}) != 3:
        return False
    if (horse["interaction"] != bool(driver) or horse["driver"] != (riders[driver]["handle"] if driver else 0)
            or horse["target"] != (horse["handle"] if driver else 0)
            or horse["steering"] != (str(row["player"]) == driver)
            or row.get("mount_camera") != (str(row["player"]) in aboard)):
        return False
    for number, rider in riders.items():
        if (not ready(rider) or not rider["nodes"] or rider["pending"]
                or rider["slot"] != (riders[driver]["serial"] if driver else 0)):
            return False
        roots = rider["third_controllers"], rider["first_controllers"]
        if max(roots) != int(number in aboard):
            return False
        if number in aboard:
            # A solo installation predates the port. Still require its real root controller, pose and slot.
            original = adopted and number == driver == "1" and row["player"] == 1
            if original:
                if rider.get("adopted") is not True:
                    return False
            elif not (rider["installed"] and rider["graph"] and rider["controller"]):
                return False
            if not (rider["interaction"] and rider["rider"] == rider["handle"] and rider["target"] == horse["handle"]
                    and rider["sit"] == 3 and rider["pose"] and rider["serial"]
                    and math.dist(rider["position"][:2], horse["position"][:2]) < 80
                    and math.dist(rider["root"][:2], horse["root"][:2]) < 80):
                return False
        elif any(rider[key] for key in ("interaction", "sit", "pose", "serial", "graph", "controller", "readers")):
            return False
    return True


def identities(rows):
    def key(body):
        return body["handle"], body["life"]

    return {who: (row["world"], key(row["horse"]), key(row["riders"]["1"]), key(row["riders"]["2"]))
            for who, row in rows.items()}


def agree(rows, driver=None, passenger=False, *, adopted=False):
    host, guest = rows["host"], rows["guest"]
    return (host["world"] == guest["world"] and host["horse"]["life"] == guest["horse"]["life"]
            and all(str(row["player"]) == PLAYERS[who] and riding(row, driver, passenger, adopted=adopted)
                    for who, row in rows.items())
            and all(host["riders"][n]["life"] == guest["riders"][n]["life"] for n in PLAYERS.values())
            and math.dist(host["horse"]["position"], guest["horse"]["position"]) < 10
            and math.dist(host["horse"]["root"], guest["horse"]["root"]) < 12)


def wait(ctx, subject, label, check, timeout=15):
    rows = {}

    def observed():
        for who in PLAYERS:
            rows[who] = read(ctx, who, subject)
        return rows if check(rows) else None

    return ctx.wait_for(label, observed, timeout, explain=lambda: f"last native observations {rows}")


def flank(ctx, who, horse, other=None):
    x, y, _ = horse["position"]
    gap = 130 if who == "host" else -130
    dx, dy = gap * math.cos(horse["yaw"]), -gap * math.sin(horse["yaw"])
    near, far = (x + dx, y + dy), (x - dx, y - dy)
    # Dismount can leave the previous driver on the next player's usual approach.
    occupied = other and not other["interaction"] and math.dist(near, other["position"][:2]) < 100
    x, y = far if occupied else near
    ctx.console_on(who, f"player.setpos x {x:.3f}")
    ctx.console_on(who, f"player.setpos y {y:.3f}")
    return x, y


def mount(ctx, subject, who):
    # Only stage the unmounted player. A flank shot below the saddle avoids selecting the driver.
    def here():
        return read(ctx, who, subject)

    before = here()
    if before["riders"][PLAYERS[who]]["interaction"]:
        raise ctx.failure(f"[{who}] still linked before staging: {before}")
    other = before["riders"]["1" if who == "guest" else "2"]
    x, y = flank(ctx, who, before["horse"], other)
    if not here().get("first_person"):
        carry.key(ctx, who, "f", 0.12)

    def beside():
        row = here()
        return row if (row.get("first_person") and
                       math.dist(row["riders"][PLAYERS[who]]["position"][:2], (x, y)) < 10) else None

    ctx.wait_for(f"[{who}] beside the horse in first person", beside, 5, explain=lambda: str(here()))
    ctx.held_a_frame(who)  # The camera can still report the eye from before setpos.
    row = here()
    yaw, pitch = carry.aim_angles(row["eye"], row["horse"]["position"], 75)
    ctx.console_on(who, f"player.setangle z {yaw:.3f}")
    ctx.console_on(who, f"player.setangle x {pitch:.3f}")

    def offered():
        row = here()
        return row["target"] == row["horse"]["form"] and row["ride_prompt"]

    ctx.wait_for(f"[{who}] crosshair offers Ride on this horse", offered, 5, explain=lambda: str(here()))
    carry.key(ctx, who, "e", 0.12)


def strides(samples):
    """Articulation changes distances between feet even as the whole model translates and turns."""
    if len(samples) < 5:
        return False
    first, last = samples[0], samples[-1]
    if (not first.get("graph") or not first["played"] or len({s["played"] for s in samples}) < 4
            or math.dist(first["root"][:2], last["root"][:2]) < 120):
        return False
    spans = {}
    previous = first
    for horse in samples:
        if (horse["handle"] != first["handle"] or horse["life"] != first["life"]
                or horse.get("graph") != first["graph"] or horse["played"] < previous["played"]
                or math.dist(previous["root"], horse["root"]) >= 200):
            return False
        previous = horse
        feet = horse.get("feet", {})
        for pair in combinations(sorted(feet), 2):
            spans.setdefault(pair, []).append(math.dist(feet[pair[0]], feet[pair[1]]))
    return any(len(trace) >= 5 and max(trace) - min(trace) > 18 for trace in spans.values())


def drive(ctx, subject, driver, start, *, adopted=False):
    other = "guest" if driver == "host" else "host"
    number = PLAYERS[driver]
    samples = []

    def moving():
        row = read(ctx, other, subject)
        if (not riding(row, number, True)
                or any(row["riders"][n]["serial"] != start[other]["riders"][n]["serial"]
                       for n in PLAYERS.values())):
            raise ctx.failure(f"[{other}] lost a rider or controls changed while moving: {row}")
        horse = row["horse"]
        if len(horse.get("feet", {})) >= 2 and horse["played"]:
            samples.append(horse)
        return strides(samples)

    def watch():
        ctx.wait_for(f"[{other}] the horse takes visible strides during {driver}'s ride", moving, 5,
                     explain=lambda: f"{len(samples)} drawn samples, last {read(ctx, other, subject)}")

    ctx.together([lambda: carry.key(ctx, driver, "w", 2.5), watch], sync="start")
    log(f"[{other}] horse gait over {len(samples)} samples, playback {samples[0]['played']} -> {samples[-1]['played']}")
    resting = None

    def stopped(rows):
        nonlocal resting
        positions = [rows[who]["horse"]["position"] for who in PLAYERS]
        if not (agree(rows, number, True, adopted=adopted) and identities(rows) == identities(start)
                and all(math.dist(start[who]["horse"]["position"][:2], point[:2]) >= 300
                        for who, point in zip(PLAYERS, positions))):
            resting = None
        elif not resting or any(math.dist(p, q) >= 2 for p, q in zip(positions, resting[1])):
            resting = monotonic(), positions
        else:
            return monotonic() - resting[0] >= 0.3

    end = wait(ctx, subject, f"{driver} drives both riders 300 units and stops on both games", stopped)
    for who in PLAYERS:
        if any(end[who]["riders"][n]["serial"] != start[who]["riders"][n]["serial"] for n in PLAYERS.values()):
            raise ctx.failure(f"[{who}] a rider's link changed during the drive")
    return end


def off(ctx, subject, who):
    def clear():
        row = read(ctx, who, subject)
        return row["target"] in (0, row["horse"]["form"]) and row.get("mount_camera")

    ctx.wait_for(f"[{who}] clear crosshair before dismount", clear, 4, explain=lambda: str(read(ctx, who, subject)))
    carry.key(ctx, who, "e", 0.12)


def mounted_join(ctx):
    """A solo Riverwood rider starts hosting. The arriving guest boards and rides along."""
    population.fresh(ctx, "Riverwood")
    created = place_horse(ctx)

    # Before hosting there is no mount port view or shared subject.
    def actor(ref):
        return ctx.player_command("host", {"cmd": "actor", "actor": ref})["actor"]

    def rendered():
        row = created(ctx.player_command("host", {"cmd": "population"})["actors"])
        if population.rendered(row, "local") and actor(row["form"])["mod"]["fade_state"] == 0:
            return row

    horse = ctx.wait_for("the solo horse finishes fading in", rendered, 15)
    form = horse["form"]
    last = {}

    def seated():
        player = actor(0x14)
        last.clear()
        last.update(sit=player["state"]["sit_sleep"], riding=player["placement"]["riding"],
                    changing=player["placement"]["getting_on_off"], ridden=actor(form)["placement"]["ridden"])
        if last["sit"] != 3 or not last["riding"] or last["changing"] or not last["ridden"]:
            return False
        last.update(ctx.graph_bools("host", "bIsRiding", "bIsSynced"))
        last["horse_synced"] = ctx.graph_bools("host", "bIsSynced", actor=form)["bIsSynced"]
        return last["bIsRiding"] and not last["bIsSynced"] and not last["horse_synced"]

    flank(ctx, "host", horse)
    ctx.held_a_frame("host")
    ctx.activate_ref("host", form, "horse")
    ctx.wait_for("host seated before starting a session, both entry clips finished", seated, 15,
                 explain=lambda: f"horse {form:X}, last solo readings {last}")
    log(f"[host] solo seat on {form:X} handle {horse['handle']}, {last}")
    connect(ctx)
    subject = shared_horse(ctx, created)
    solo = wait(ctx, subject, "guest sees the host's adopted seat",
                lambda rows: agree(rows, "1", adopted=True))
    if any(solo["host"]["horse"][key] != horse[key] for key in ("form", "handle")):
        raise ctx.failure("Hosting replaced the solo horse")
    log(f"[host] adopted seat {solo['host']['riders']['1']['serial']} on horse subject {subject}")
    mount(ctx, subject, "guest")
    both = wait(ctx, subject, "guest boards the adopted ride",
                lambda rows: agree(rows, "1", True, adopted=True))
    if identities(both) != identities(solo) or any(
            both[who]["riders"]["1"]["serial"] != solo[who]["riders"]["1"]["serial"] for who in PLAYERS):
        raise ctx.failure("Boarding replaced the host's ride")
    drive(ctx, subject, "host", both, adopted=True)


def run(ctx):
    """Ride together, restore the driver's slot on passenger exit, then swap drivers and leave as a pair."""
    subject = spawn(ctx)
    initial = wait(ctx, subject, "both games see a free horse", agree)
    for driver, passenger in (("host", "guest"), ("guest", "host")):
        number = PLAYERS[driver]
        mount(ctx, subject, driver)
        solo = wait(ctx, subject, f"{driver} controls the horse and the entry pair has ended",
                    lambda rows: agree(rows, number))
        mount(ctx, subject, passenger)
        both = wait(ctx, subject, f"{passenger} joins the same driver with two complete seats on both games",
                    lambda rows: agree(rows, number, True))
        end = drive(ctx, subject, driver, both)
        if driver == "host":
            off(ctx, subject, passenger)
            end = wait(ctx, subject, "guest exit restores the original driver's slot and steering",
                       lambda rows: agree(rows, number))
        for who in PLAYERS:
            if solo[who]["riders"][number]["serial"] != end[who]["riders"][number]["serial"]:
                raise ctx.failure(f"[{who}] passenger activity replaced the driver's native interaction")
        off(ctx, subject, driver)
        free = wait(ctx, subject, f"{driver} exits and both seats retire",
                    lambda rows: agree(rows) and rows["guest"]["horse"]["played"] > 0)
        if identities(free) != identities(initial):
            raise ctx.failure("Horse or player replaced during the ride")
        baseline = free["guest"]["horse"]
        wait(ctx, subject, "the free horse's graph advances again on the guest",
             lambda rows: agree(rows) and identities(rows) == identities(initial)
             and rows["guest"]["horse"].get("graph") == baseline["graph"]
             and rows["guest"]["horse"]["played"] > baseline["played"])
