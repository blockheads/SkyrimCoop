"""Horse actions shared by the player verbs and the recorded rides."""
import math
import time

from .actors import host_actors, spawn_session
from .expectations import GAMES, worlds
from .magic import reading, status
from .physics import place_before
from ..checks import actors, rides
from ..checks.inventory import equals, has_ref, number, point
from ..checks.session import field
from ..common import ACTIVATE_KEY, CREATED_ID, HORSE_RACE, PLAYER_FACTION, PLAYER_HORSE_FACTION
from ..errors import Inconclusive, cleanup
from ..evidence import check, observing, sample, until
from .mount_trace import judge_riders, start_riders


FLANK_GAP = 130


def screen(game):
    return "guest" if game in ("guest", "client") else "host"


def world(ctx, game):
    if watch := vars(ctx).get("_rider_watch"):
        watch.drain_if_due()
    snapshot = status(ctx, game).get("world")
    if not isinstance(snapshot, dict) or not isinstance(snapshot.get("20"), dict):
        raise Inconclusive(f"[{screen(game)}] no local player snapshot")
    return snapshot


def player_copy(snapshot):
    return next((int(form) for form, actor in snapshot.items() if form != "20" and actor.get("player") is True), None)


def body(snapshot, form):
    """None means the game answered without that actor. Keep unavailable fields distinct."""
    if str(form) not in snapshot:
        return None
    actor = snapshot[str(form)]
    if not isinstance(actor, dict):
        raise Inconclusive(f"unreadable actor {form}")
    place, mod = actor.get("placement") or {}, actor.get("mod") or {}
    if not all(isinstance(row, dict) for row in (place, mod, actor.get("state") or {}, actor.get("ai") or {})):
        raise Inconclusive(f"malformed actor {form}")
    return dict(form=form, role=actor.get("role"), subject=mod.get("session_id"), life=mod.get("life"),
                riding=place.get("riding"), ridden=place.get("ridden"), changing=place.get("getting_on_off"),
                sit=(actor.get("state") or {}).get("sit_sleep"), cell=place.get("cell"),
                position=place.get("position"), rotation=place.get("rotation"),
                process=mod.get("process_level"), package=(actor.get("ai") or {}).get("running_package"))


def riders(ctx, horse=None):
    with observing("riders"):
        views = worlds(ctx, GAMES)
        rows = {}
        for who, view in views.items():
            row = dict(player=body(view, 0x14), copy=body(view, player_copy(view)))
            if horse is not None:
                ids = ctx.handles().get(horse)
                form = ids.get(who) if ids is not None else ctx.resolve(horse, who)
                row["horse"] = body(view, form)
            rows[who] = row
        return rows


def ridden_horses(view):
    return [int(form) for form, row in view.items() if (row.get("placement") or {}).get("ridden") is True]


def seat(ctx, game):
    view = world(ctx, game)
    row = body(view, 0x14)
    with observing(f"[{screen(game)}] ridden horses"):
        row["synced"] = {f"{form:X}": ctx.graph_bools(game, "bIsSynced", actor=form).get("bIsSynced")
                         for form in ridden_horses(view)}
    return row


def fade(ctx, game, form):
    until(ctx, f"[{screen(game)}] horse {form:X} has faded in",
          lambda: (ctx.actor_state(game, form).get("mod") or {}).get("fade_state"),
          lambda value: equals(value, 0, "fade_state"), 10, setup=True)


def position(ctx, game, *, riding=False):
    player = body(world(ctx, game), 0x14)
    if riding and player["riding"] is not True:
        check(ctx, f"[{screen(game)}] rider stayed aboard", player,
              lambda row: equals(row.get("riding"), True, "riding"))
    with observing(f"[{screen(game)}] player position"):
        return point(player["position"], "player")


def forward(ctx, game, bearing, label, problems, seconds, *, start=None):
    # Mounted Forward follows the camera, even after a setangle on the horse.
    ctx.act(game, {"name": f"looks along {bearing}", "ready": ["takes_input"],
                   "turn": {"yaw": bearing, "rate": 180}, "until": ["aimed"], "seconds": 4})
    if start is None:
        start = position(ctx, game, riding=True)
    ctx.press(game, "forward")
    try:
        until(ctx, label, lambda: dict(start=start, at=position(ctx, game, riding=True)),
              lambda row: problems(row["at"], row["start"]), seconds)
    finally:
        with cleanup(ctx):
            ctx.release(game, "forward")
    return start


def clear_bearing(ctx, game, feet, heading, least):
    """Check both heights across the width of a horse before committing to a direction. The rays follow the slope: level
    ones met a gentle rise."""
    far = least + 250

    def hit(bearing, height, rise):
        angle = math.radians(bearing)

        def at(reach):
            return [feet[0] + math.sin(angle) * reach, feet[1] + math.cos(angle) * reach,
                    feet[2] + height + rise * reach / far]

        ray = reading(ctx, game, "ray", **{"from": at(130), "to": at(far)}).get("ray")
        if field(ray, "hit", bool):
            return f"{bearing}: {field(ray, 'distance', float, int) + 130:.0f}"

    hits = []
    with observing(f"[{screen(game)}] rays from the horse"):
        for turn in range(0, 360, 45):
            bearing = round(heading + turn) % 360
            angle = math.radians(bearing)
            try:
                rise = ctx.floor_under(game, [feet[0] + math.sin(angle) * far, feet[1] + math.cos(angle) * far,
                                              feet[2]])[2] - feet[2]
            except Inconclusive as error:
                hits.append(f"{bearing}: {error}")
                continue
            blocked = [h for side in (-22, 0, 22) for height in (30, 100) if (h := hit(bearing + side, height, rise))]
            if not blocked:
                return bearing
            hits.append(blocked[0])
    raise Inconclusive(f"[{screen(game)}] no way out {least} units clear from the horse, first hits {hits}")


def landing(ctx, npc, ref, goal):
    def here():
        state = ctx.host_npc_state(ref)
        return dict(position=state.get("position"), subject=state.get("session_id"))

    until(ctx, f"[host] {npc} over its spot", here, lambda row: actors.staged(row["position"], goal), 5, setup=True)
    last = None

    def successive():
        nonlocal last
        time.sleep(0.3)  # Measure movement over the same interval as the mounted stop.
        row = here()
        before, last = last, row["position"]
        return dict(before=before, after=last, subject=row["subject"])

    landed = until(ctx, f"[host] {npc} stands on the floor by the horse", successive,
                   lambda row: rides.landed(row, goal[2]), 8, setup=True)
    ctx.freeze("", ref)
    copy = ctx.copy_of("client", check(ctx, f"{npc} session", landed["subject"], actors.assigned, setup=True))

    def places():
        host, guest = world(ctx, ""), world(ctx, "client")
        return dict(host=(body(host, ref) or {}).get("position"), guest=(body(guest, copy) or {}).get("position"))

    # A frozen copy can rest 45 units off. One under the floor is over 100 units off.
    return until(ctx, f"[guest] {npc} where the host has it", places, lambda row: rides.nearby(row, 60),
                 10, setup=True)["host"]


class MountsActions:
    def player_copy(ctx, instance):
        """This game's form of the other player, when present."""
        return player_copy((ctx.game(instance).read_status() or {}).get("world") or {})

    def spawn_horse(ctx, instance="", handle="horse"):
        """Type /spawn horse and name the party's new saddled horse on both games."""
        before = set(host_actors(ctx))
        ctx.say(instance, "/spawn horse")

        def placed_horses():
            return [int(k) for k, v in host_actors(ctx).items() if k not in before and int(k) >= CREATED_ID
                    and (v.get("identity") or {}).get("race") == HORSE_RACE]

        found = until(ctx, "[host] the horse spawns", placed_horses, has_ref, 15, setup=True)
        if len(found) != 1:
            raise Inconclusive(f"[host] expected one new horse, found {found}")
        horse = found[0]
        ctx.staged().append(("npc", horse))

        def ownership():
            with observing("horse purchase status"):
                return dict(owner=ctx.player_command("", {"cmd": "form", "form": horse}).get("owner"),
                            rank=ctx.faction_rank("", horse, PLAYER_HORSE_FACTION))

        until(ctx, f"[host] horse {horse:X} is the party's", ownership,
              lambda row: rides.party_horse(row, PLAYER_FACTION), 10)
        copy = ctx.copy_of("client", spawn_session(ctx, horse))
        for game, form in (("", horse), ("client", copy)):
            fade(ctx, game, form)
        ctx.name_handle(handle, {"host": horse, "guest": copy})
        return handle

    def mount_roundtrip(ctx, riding_game="client", cross_border=False, leave=False, follow=False):
        """Ride the host's horse and return it after a dismount or disconnect."""
        from .horseback import roundtrip
        roundtrip(ctx, riding_game, cross_border=cross_border, leave=leave, follow=follow)

    def seated_on_mount(ctx, game):
        """The seat is ready after the rider and every ridden horse finish the entry pair."""
        with observing("rider seat"):
            return not rides.seated(seat(ctx, game))

    def npc_beside_rider(ctx, instance, npc, horse, right=0.0, ahead=0.0):
        """Land and freeze a target beside a mounted player, then wait for its copy."""
        ref = ctx.resolve(npc, "")
        with observing(f"spot for {npc}"):
            host = world(ctx, "")
            rider = body(host if screen(instance) == "host" else world(ctx, instance), 0x14)
            at = rides.position(rider, "rider")
            heading = point(rider["rotation"], "rider rotation")[2]
            ground = rides.position(body(host, ctx.resolve(horse, "")), "horse")[2]
        goal = [at[0] + ahead * math.sin(heading) + right * math.cos(heading),
                at[1] + ahead * math.cos(heading) - right * math.sin(heading), ground]
        ctx.console_on("", f"{ref:x}.setav aggression 0")
        ctx.freeze("", ref, False)
        ctx.place("", f"{ref:x}", goal, goal)
        return landing(ctx, npc, ref, goal)

    def wait_seated(ctx, instance):
        until(ctx, f"[{screen(instance)}] player seated and horse entry complete",
              lambda: seat(ctx, instance), rides.seated, 10)

    def get_off(ctx, instance):
        """Clear any other activation target, measure the stop, then press Activate once."""
        who = screen(instance)
        ridden = ridden_horses(world(ctx, instance))

        def target():
            return dict(ridden=ridden, crosshair=reading(ctx, instance, "camera").get("crosshair"))

        aim = target()
        with observing("dismount target"):
            blocked = rides.clear_target(aim)
        sample(ctx, f"[{who}] target before dismount", aim, blocked)
        if blocked:
            ctx.turn_to(instance, pitch=-20, rate=180, seconds=3, name="looks up, clear of the crosshair's ref")
            until(ctx, f"[{who}] clear crosshair", target, rides.clear_target, 2, setup=True)

        def movement():
            before = position(ctx, instance)
            time.sleep(0.3)
            return dict(before=before, after=position(ctx, instance))

        until(ctx, f"[{who}] horse stands still", movement, rides.still, 10, setup=True)
        ctx.tap_key(instance, ACTIVATE_KEY)
        ctx.wait_off(instance)

    def ride_out(ctx, instance, horse, least=300):
        """Ride away from the stable wall so Skyrim has room for the dismount."""
        view = world(ctx, instance)
        with observing("horse and rider leaving the stall"):
            rider = body(view, 0x14)
            start = rides.position(rider, "rider")
            heading = math.degrees(point(rider["rotation"], "rotation")[2])
            feet = rides.position(body(view, ctx.resolve(horse, instance)), "horse")
        bearing = clear_bearing(ctx, instance, feet, heading, least)
        forward(ctx, instance, bearing, f"[{screen(instance)}] rides {least} units out along {bearing}",
                lambda at, before: rides.distance_ridden(at, before, least), 10, start=start)

    def wait_off(ctx, instance):
        until(ctx, f"[{screen(instance)}] player standing off the horse",
              lambda: body(world(ctx, instance), 0x14), rides.off, 15)

    def horse_owned_by(ctx, horse, owner):
        who = screen(owner)
        until(ctx, f"horse belongs to the {who}", lambda: riders(ctx, horse), lambda rows: rides.roles(rows, who), 10)

    def passenger_seated(ctx, instance, horse):
        who = screen(instance)
        until(ctx, f"{who} passenger seated on both games", lambda: riders(ctx, horse),
              lambda rows: rides.passenger(rows, who), 10)

    def prompt_text(ctx, instance, target):
        """Read TESNPC::GetActivateText (24716). An empty prompt is a real answer."""
        with observing(f"[{screen(instance)}] prompt for {target}"):
            reply = ctx.player_command(instance, {"cmd": "activate_text", "ref": ctx.resolve(target, instance)})
            return field(reply, "text", str)

    def prompt_offers(ctx, instance, target, word="Ride"):
        until(ctx, f"[{screen(instance)}] prompt for {target} offers {word}", lambda: ctx.prompt_text(instance, target),
              lambda text: rides.prompt(text, word), 5)

    def name_data(ctx, target):
        """Each game's name and ExtraTextDisplayData for the target."""
        return {game or "host": ctx.player_command(game, {"cmd": "name_data", "ref": ctx.resolve(target, game)})
                for game in ("", "client")}

    def expect_prompt_lacks(ctx, instance, target, word="Talk"):
        return check(ctx, f"[{screen(instance)}] prompt for {target} omits {word}",
                     dict(prompt=ctx.prompt_text(instance, target)),
                     lambda row: rides.prompt(row["prompt"], word, offered=False))

    def drives(ctx, instance, horse, seconds=2.5, least=300):
        """Hold W once. A rider lost along the way cannot be replaced by a later seat."""
        before = check(ctx, "before driving", riders(ctx, horse), lambda row: rides.drive_start(row, screen(instance)))
        ctx.hold_key(instance, "w", seconds)

        def moved():
            now = riders(ctx, horse)
            if lost := rides.lost_riders(before, now):
                sample(ctx, "riders stayed aboard", now, lost)
                raise ctx.failure("riders stayed aboard: " + " | ".join(lost))
            return now

        until(ctx, f"[{screen(instance)}] drives {least}+ units on both games", moved,
              lambda now: rides.driven(before, now, least), 5)

    def riders_with_horse(ctx, horse, within=80.0):
        until(ctx, "each riding copy's reference is at its horse", lambda: riders(ctx, horse),
              lambda rows: rides.with_horse(rows, within), 5)

    def watch_riders(ctx):
        """Exclude the staging move, then follow each player and its copy through the transition."""
        rows = until(ctx, "each player's copy caught up before recording", lambda: riders(ctx), rides.copies_ready, 10,
                     setup=True)
        with observing("rider recording"):
            start_riders(ctx, rows)

    def riders_smooth(ctx, step, most=40.0, snap=0.0, forbid=(), pop=0.0):
        """Allow a measured instant seat only during boarding. Check every body and clip on both screens."""
        judge_riders(ctx, step, most, snap, forbid, pop)

    def mount_readout(ctx, actors):
        """Diagnostic state for requested actors, grouped by live screen."""
        views = {who: world(ctx, who) for who in dict.fromkeys(screen(game) for game, _ in actors)}
        return "; ".join(describe(ctx, game, views[screen(game)], ctx.resolve(form, game)) for game, form in actors)

    def ride_once(ctx, instance, horse, gap=130, settle=0.0):
        """Mount with Activate and measure the pose after a dismount at a chosen delay."""
        place_before(ctx, instance, horse, gap)
        ctx.use(instance, horse)
        ctx.wait_seated(instance)
        time.sleep(settle)  # Measure how soon a dismount plays its exit clip.
        ctx.get_off(instance)
        who = screen(instance)
        other = "host" if who == "guest" else "guest"
        with observing("rider's landing pose"):
            own = status(ctx, instance)
            bodies = {f"{instance or 'host'} 14": landing_pose(own["world"]["20"])}
            in_party = field(own.get("session"), "active", bool)
        if in_party:
            view = world(ctx, other)
            form = player_copy(view)
            if not form:
                raise ctx.failure(f"[{other}] rider copy absent after dismount")
            with observing("rider copy's landing pose"):
                bodies[f"{ctx.game(other).name or 'host'} {form:X}"] = landing_pose(view[str(form)])
        sample(ctx, "rider poses after dismount", bodies)
        return bodies

    def bought_horse_ride(ctx, instance, seller="skulvar_sable_hilt", horse="horse"):
        """The host buys the stable's horse, then the chosen player rides it."""
        ctx.set_party_gold(count=ctx.party_gold() + 1000)
        ctx.talk("", seller, ["Can I buy a horse?", "Here's my offer"])
        ctx.leave_dialogue(instance="")
        return ctx.ride_once(instance, horse)

    def mount_timeline(ctx, instance, seconds=4.0, horse=None, press=False):
        """One line per change in the player and horse's native interaction and graph flags."""
        lines, last, start = [], None, time.monotonic()
        if press:
            ctx.tap_key(instance, ACTIVATE_KEY)
        while time.monotonic() - start < seconds:
            with observing("rider timeline"):
                view = world(ctx, instance)
                rider = body(view, 0x14)
                graph = ctx.graph_bools(instance, "bIsSynced", "bIsRiding")
                now = (f"riding={field(rider, 'riding', bool)} getting_on_off={field(rider, 'changing', bool)} "
                       f"sit={field(rider, 'sit', int)} synced={field(graph, 'bIsSynced', bool)} "
                       f"graph_riding={field(graph, 'bIsRiding', bool)}")
                if horse:
                    form = ctx.resolve(horse, instance)
                    mount = body(view, form)
                    flags = ctx.graph_bools(instance, "bIsSynced", actor=form)
                    now += (f" horse {field(mount, 'role', str)} ridden={field(mount, 'ridden', bool)} "
                            f"synced={field(flags, 'bIsSynced', bool)}")
            if now != last:
                lines.append(f"{time.monotonic() - start:4.1f}s {now}")
                last = now
            time.sleep(0.1)
        return lines


def landing_pose(actor):
    pose = field(actor, "pose", dict)
    height = number(pose.get("pelvis"), "pelvis") - number(pose.get("floor_gap"), "floor gap")
    return dict(pelvis=round(height), sit=field(actor.get("state"), "sit_sleep", int),
                riding=field(actor.get("placement"), "riding", bool))


def describe(ctx, game, view, form):
    label = f"[{screen(game)} {form:X}]"
    row = body(view, form)
    if row is None:
        return f"{label} absent"
    place = reading(ctx, game, "actor_place", actor=form)
    return (f"{label} {row['role']} riding={row['riding']} ridden={row['ridden']} getting_on_off={row['changing']} "
            f"sit={row['sit']} process={place.get('process_level')} package={place.get('package')} "
            f"point_clear={place.get('mount_point_clear')} synced={place.get('synced')} "
            f"at {row['position']} rotation={row['rotation']}")
