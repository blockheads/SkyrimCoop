"""Shared world changes, loose objects and ragdolls."""
import math
import time

from ..actions.inventory import chest_list
from ..actions.physics import GAMES, compare_worlds, describe_fields, place_before, player_position, record_bodies, ref_row
from ..checks import Missing, bodies, chest
from ..checks.inventory import equals, integer, point, ready
from ..common import (
    BASE_PICKED,
    CREATED_ID,
    FIREBALL,
    FORM_DISABLED,
    HOME_CELL,
    INN,
    LYDIA,
    SINKHOLE,
    TAKE_ALL_KEY,
    WOLF,
    WORLD_CHANGES,
)
from ..comparisons import first_body, near
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, sample, until
from ..objects import AnimTrace, RagdollTrace
from ..utilities import log


def scenario_guest_bump_moves_host(ctx):
    """Walk the guest into a ladle. Its own physics decides where the ladle comes to rest."""
    refs, guest_refs = ctx.world_state(""), ctx.world_state("client")
    target = ctx.pick_reference(refs, "MISC", 0, ctx.resting_clutter_on_both(refs, guest_refs))
    starts = ctx.where_now([target])
    try:
        start = ctx.stage_on_floor_before("client", target)
        place_before(ctx, "client", target, 120)
        bump(ctx, target, start)
        ctx.guest_own_lies_as_host(target, start, "is pushed")
    finally:
        with cleanup(ctx):
            ctx.put_back(starts)


def bump(ctx, target, start):
    walked_from = ctx.my_position("client")
    closest = None

    def read():
        nonlocal closest
        copy = ctx.other_player_position("")
        if copy is not None:
            gap = math.dist(copy[:2], start[:2])
            closest = gap if closest is None else min(closest, gap)
        here = ctx.my_position("client")
        return dict(start=start, body=ctx.body_of("", target), closest=closest,
                    walked=math.dist(here[:2], walked_from[:2]) if here and walked_from else None)

    ctx.press("client", "forward")
    try:
        until(ctx, f"[host] the guest pushes {target:X}", read,
              lambda row: bodies.displaced(row["body"], row["start"], 5), 6)
    finally:
        with cleanup(ctx):
            ctx.release("client", "forward")


BUCKET = "000747FB"
NPC_HEAD = 124  # A human's head top above its feet.


def delete_bucket(ctx, ref):
    for line in ("disable", "markfordelete"):
        with cleanup(ctx):
            ctx.console_on("", f"{ref:X}.{line}")


def spawn_shared_bucket(ctx, base=BUCKET, upside_down=False):
    """Move the newly spawned bucket clear of the host's feet. Identify its twin after it rests."""
    before = set(ctx.world_state(""))
    ctx.console_on("", f"player.placeatme {base} 1")

    def new_bucket():
        return next((dict(id=i, position=r["position"]) for i, r in ctx.world_state("").items()
                     if i not in before and r["base"] == int(base, 16) and first_body(r)), None)

    bucket = until(ctx, "[host] bucket is in the world", new_bucket, bodies.located, 5, setup=True)
    ref = bucket["id"]
    try:
        home, stage = ctx.load_home("")["position"], ctx.stage_spot()
        spot = [(home[0] + stage[0]) / 2, (home[1] + stage[1]) / 2, home[2]]
        ctx.place("", f"{ref:X}", spot, ref_row(ctx, "", ref)["position"])
        if upside_down:
            ctx.console_on("", f"{ref:X}.setangle x 180")
        until(ctx, f"[host] bucket rests near {spot}", lambda: ctx.body_of("", ref), bodies.asleep, 15, setup=True)

        def twins():
            at = ref_row(ctx, "", ref)["position"]
            candidates = [dict(id=i, position=r["position"]) for i, r in ctx.world_state("client").items()
                          if r["base"] == int(base, 16) and first_body(r)]
            return dict(at=at, candidates=candidates)

        def matching(row):
            return next((b["id"] for b in row["candidates"] if near(b["position"], row["at"], 10)), None)

        pair = until(ctx, "[guest] shows the host's bucket where it rests", twins,
                     lambda row: [] if matching(row) else [f"no {base} near {row['at']}"], 10)
        return {"": ref, "client": matching(pair)}
    except BaseException:
        delete_bucket(ctx, ref)
        raise


def grab_bucket(ctx, game, target):
    place_before(ctx, game, target, 90)
    ctx.face(game, target)
    ctx.press(game, "activate")
    try:
        until(ctx, f"[{game or 'host'}] grabs the bucket", lambda: ctx.local_player(game).get("grabbed"),
              lambda held: equals(held, target, "grabbed"), 3)
    finally:
        with cleanup(ctx):
            ctx.release(game, "activate")


def release_bucket(ctx, game):
    ctx.tap(game, "activate")
    until(ctx, f"[{game or 'host'}] lets go of the bucket", lambda: ctx.local_player(game).get("grabbed"),
          lambda held: equals(held, 0, "grabbed"), 3)


def empty_hand(ctx, game):
    with cleanup(ctx):
        if ctx.local_player(game).get("grabbed"):
            ctx.tap(game, "activate")


def lift_bucket(ctx, carrier, target, feet, stays):
    # Three degrees at a time on the way up. Lower the inverted one before Lydia steps under it.
    pitch = 20
    while bucket_position(ctx, carrier, target)[2] < feet + NPC_HEAD + 50 and pitch > -60:
        pitch -= 3
        ctx.console_on(carrier, f"player.setangle x {pitch}")
        time.sleep(0.1)
    check(ctx, f"still holding the bucket at pitch {pitch}", ctx.local_player(carrier).get("grabbed"),
          lambda held: equals(held, target, "grabbed"))
    if stays:
        while (pitch < 45 and ctx.local_player(carrier).get("grabbed") == target
               and bucket_position(ctx, carrier, target)[2] - feet > NPC_HEAD + 45):
            pitch += 1
            ctx.console_on(carrier, f"player.setangle x {pitch}")
            time.sleep(0.1)
        time.sleep(0.5)
    return pitch


def bucket_position(ctx, game, target):
    try:
        return bodies.position(ctx.body_of(game, target), f"[{game or 'host'}] bucket {target:X}")
    except Missing as error:
        raise Inconclusive(str(error)) from error


def lydia_at(ctx, game, actor):
    if not game:
        return ctx.host_npc_state(actor).get("position")
    return ctx.actors_on(game).get(str(actor), {}).get("actual")


def move_lydia(ctx, actors, spot, within):
    ctx.player_command("", {"cmd": "move_actor", "actor": actors[""], "position": spot})
    for game, actor in actors.items():
        until(ctx, f"[{game or 'host'}] Lydia stands at {spot}", lambda: lydia_at(ctx, game, actor),
              lambda at: bodies.stood(at, spot, within), 5, setup=True)


def head_reading(ctx, ids, actors, phase):
    frame = {"phase": phase}
    for game, who in zip(GAMES, ("host", "guest")):
        body = ctx.body_of(game, ids[game])
        frame[who] = dict(bucket={k: body.get(k) for k in ("position", "motion", "awake")} if body else None,
                          feet=lydia_at(ctx, game, actors[game]))
    return frame


def lower_bucket(ctx, ids, actors, carrier, pitch, stays, frames):
    if stays:
        time.sleep(0.5)
        frames.append(head_reading(ctx, ids, actors, "held"))
    while not stays and pitch < 45 and ctx.local_player(carrier).get("grabbed") == ids[carrier]:
        pitch += 1
        ctx.console_on(carrier, f"player.setangle x {pitch}")
        time.sleep(0.1)
        frame = head_reading(ctx, ids, actors, "held")
        frames.append(frame)
        try:
            side, height = bodies.on_head(frame["guest" if carrier else "host"])
        except Missing as error:
            raise Inconclusive(str(error)) from error
        if side < 20 and height < NPC_HEAD + 45:
            break
    check(ctx, "held until set on Lydia", ctx.local_player(carrier).get("grabbed"),
          lambda held: equals(held, ids[carrier], "grabbed"))
    return pitch


def watch_bucket(ctx, ids, actors, frames, stays, upside_down, pitch):
    time.sleep(1)
    deadline = time.monotonic() + 30
    while True:
        frame = head_reading(ctx, ids, actors, "fall")
        bucket = frame["host"]["bucket"]
        if bucket and bucket["awake"] is False:
            break
        frames.append(frame)
        if time.monotonic() >= deadline:
            check(ctx, "[host] bucket comes to rest after release", bucket, bodies.asleep)
        time.sleep(0.2)
    if stays:
        time.sleep(1)
        frames.append(head_reading(ctx, ids, actors, "rest"))
    check(ctx, "bucket clears Lydia's head", dict(frames=frames, pitch=pitch),
          lambda row: bodies.head_clearance(row, NPC_HEAD, upside_down, stays))

    def together(pair):
        return bodies.nearby(bodies.position(pair["guest"]["bucket"]), bodies.position(pair["host"]["bucket"]), 2)

    until(ctx, "[guest] bucket lies where the host's rests",
          lambda: head_reading(ctx, ids, actors, "end"), together, 5)


def bucket_on_npc_head(ctx, carrier, base=BUCKET, upside_down=False, stays=False):
    """Lower an upright bucket onto Lydia, or leave the inverted wide bucket on her head."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    actors = {"": npc, "client": copy}
    ids = trace = None
    try:
        ids = spawn_shared_bucket(ctx, base, upside_down)
        grab_bucket(ctx, carrier, ids[carrier])
        feet = player_position(ctx, carrier)[2]
        pitch = lift_bucket(ctx, carrier, ids[carrier], feet, stays)
        held = bucket_position(ctx, carrier, ids[carrier])
        spot = [held[0], held[1], feet]
        move_lydia(ctx, actors, spot, 5 if stays else 20)
        watcher = "" if carrier else "client"
        me = player_position(ctx, carrier)
        bearing = math.degrees(math.atan2(me[0] - spot[0], me[1] - spot[1])) + 90
        place_before(ctx, watcher, actors[watcher], 220, bearing=bearing)

        trace = AnimTrace(ctx, f"bucket-on-head-{carrier or 'host'}", {"": {npc: "lydia"}, "client": {copy: "lydia"}}).__enter__()
        frames = []
        pitch = lower_bucket(ctx, ids, actors, carrier, pitch, stays, frames)
        trace.mark("set on her head")
        release_bucket(ctx, carrier)
        watch_bucket(ctx, ids, actors, frames, stays, upside_down, pitch)
        trace.mark("after letting go")
    finally:
        empty_hand(ctx, carrier)
        with cleanup(ctx):
            ctx.console_on(carrier, "player.setangle x 0")
        if trace:
            with cleanup(ctx):
                trace.__exit__(None, None, None)
        if ids:
            delete_bucket(ctx, ids[""])
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def scenario_guest_bucket_on_npc_head(ctx):
    """S1 (the 2026-10-31 playtest): the client's player puts a bucket on a host NPC's head."""
    bucket_on_npc_head(ctx, "client")

def scenario_host_bucket_on_npc_head(ctx):
    """S2's case and S1's control: the host's player puts a bucket on its own NPC's head."""
    bucket_on_npc_head(ctx, "")

CAPSULE_TOP = 128  # the character controller's capsule over the feet (physics.md, "What stops a held body")
INTO_CAPSULE = 15  # a held bucket's centre this near an NPC's axis, under her capsule's top, is inside her


def controller_of(ctx, game, actor):
    """An actor's character controller readout (harness `controller`), with how far its capsule is from the actor."""
    try:
        read = ctx.player_command(game, {"cmd": "controller", "actor": actor})
        capsule = point(read.get("position"), "capsule")
        at = point(read.get("actor_position"), "actor")
        for key in ("velocity", "step_velocity"):
            point(read.get(key), key)
        for key in ("flags", "state"):
            integer(read.get(key), key)
    except GameCrash:
        raise
    except (Missing, TestFailure) as error:
        raise Inconclusive(f"[{game or 'host'}] controller {actor:X}: {error}") from error
    read["gap"] = math.dist(capsule[:2], at[:2])
    read["rise"] = capsule[2] - at[2]
    return read


def describe_controller(read):
    return (f"flags {read['flags']:08X}, state {read['state']}, capsule {read['gap']:.1f} off her axis and {read['rise']:.0f} up, velocity "
            f"{[round(v) for v in read['velocity']]}, last step {[round(v) for v in read['step_velocity']]}")


def check_controllers(ctx, actors, when):
    for game, actor in actors.items():
        read = controller_of(ctx, game, actor)
        log(f"[{game or 'host'}] Lydia's controller {when}: {describe_controller(read)}")
        sample(ctx, f"[{game or 'host'}] Lydia's controller {when}", read)


def beside_bucket(ctx, carrier, target, actors):
    me, held = player_position(ctx, carrier), bucket_position(ctx, carrier, target)
    reach = math.dist(me[:2], held[:2])
    yaw = math.degrees(math.atan2(held[0] - me[0], held[1] - me[1]))
    side = math.radians(yaw + 50)
    spot = [me[0] + reach * math.sin(side), me[1] + reach * math.cos(side), me[2]]
    move_lydia(ctx, actors, spot, 10)
    return yaw


def action_summary(outcome):
    return {k: v for k, v in outcome.items() if k != "series"} if isinstance(outcome, dict) else None


def swing_into_lydia(ctx, carrier, ids, actors, yaw, press_for):
    target = ids[carrier]
    other = "" if carrier else "client"
    against = [{"name": "off", "distance_xy": [target, actors[carrier]]},
               {"name": "over", "z_between": [target, actors[carrier]]}]
    holding = [{"holding": target}]
    swing = ctx.act(carrier, {"name": "swings the bucket into her", "ready": ["takes_input"],
                              "turn": {"yaw": yaw + (50 if press_for else 79.5), "rate": 30},
                              "until": ["aimed"], "keep": holding, "watch": against, "series": True, "seconds": 10}, expect=None)
    check(ctx, "keeps the bucket through the swing", action_summary(swing), bodies.action_done)
    check_controllers(ctx, actors, "pushed")
    pressed = shown = None
    if press_for:
        outcomes = ctx.act_both({
            carrier: {"name": f"holds the bucket against her for {press_for} s", "ready": ["takes_input"],
                      "until": [{"for": press_for}], "keep": holding, "series": True, "seconds": press_for + 2,
                      "watch": [*against, {"name": "z", "z": target}]},
            other: {"name": "watches its bucket", "until": [{"for": press_for}], "series": True,
                    "seconds": press_for + 2, "watch": [{"name": "z", "z": ids[other]}], "allow_menus": True}}, expect=None)
        check(ctx, "keeps the bucket against Lydia while watched",
              dict(host=action_summary(outcomes.get("")), guest=action_summary(outcomes.get("client"))), bodies.exclusive)
        pressed, shown = outcomes[carrier], outcomes[other]
    measured = bodies.swing_measurements(swing, pressed, shown, CAPSULE_TOP)
    check(ctx, f"[{carrier or 'host'}] bucket stays outside Lydia and in hand", measured,
          lambda row: bodies.outside_capsule(row, INTO_CAPSULE))
    if press_for:
        check_controllers(ctx, actors, "after pressing")


def drags_into_npc(ctx, carrier, press_for=0):
    """Swing a bucket at chest height. For the long hold, first carry it forward and back."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    actors = {"": npc, "client": copy}
    ids = None
    try:
        ids = spawn_shared_bucket(ctx)
        target = ids[carrier]
        place_before(ctx, carrier, target, 90)
        ctx.face(carrier, target)
        ctx.grab(carrier, target)
        ctx.turn_to(carrier, pitch=10, rate=30, keep=[{"holding": target}], name="lifts the bucket to chest height")
        if press_for:
            for button in ("forward", "back"):
                ctx.carry(carrier, target, [button], 1.5)
        yaw = beside_bucket(ctx, carrier, target, actors)
        check_controllers(ctx, actors, "before")
        swing_into_lydia(ctx, carrier, ids, actors, yaw, press_for)
    finally:
        empty_hand(ctx, carrier)
        with cleanup(ctx):
            ctx.console_on(carrier, "player.setangle x 0")
        if ids:
            delete_bucket(ctx, ids[""])
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def scenario_host_drags_into_npc(ctx):
    """The reference: the host's player swings a held bucket into its own NPC; her capsule stops it."""
    drags_into_npc(ctx, "")


def scenario_guest_holds_into_npc(ctx):
    """The client's player carries a bucket about, then holds it against a host NPC for 30 s: her copy's capsule
    keeps it out the whole time."""
    drags_into_npc(ctx, "client", press_for=30)


def scenario_host_holds_into_npc(ctx):
    """guest-holds-into-npc's reference: the host's player holds a bucket against its own NPC for 30 s."""
    drags_into_npc(ctx, "", press_for=30)


def watch_rest(ctx, ids, placer, other, rest):
    watch = []
    start = time.monotonic()
    while time.monotonic() - start < 10:
        body = ctx.body_of(other, ids[other]) or {}
        watch.append(dict(seconds=time.monotonic() - start, position=body.get("position"), awake=body.get("awake")))
        time.sleep(0.1)
    still = ctx.body_of(placer, ids[placer]) or {}
    row = dict(rest=rest, watch=watch, placer=still.get("position"))
    check(ctx, f"[{other or 'host'}] bucket stays put for ten seconds", row, bodies.stayed_put)
    wakes = sum(now["awake"] and not before["awake"] for before, now in zip([{"awake": False}, *watch], watch))
    log(f"bucket woke {wakes} times, placer's moved {math.dist(row['placer'], rest):.1f}")


def sets_down_and_watches(ctx, placer):
    """A late correction cannot hide a fall on the other game."""
    other = "" if placer else "client"
    ids = spawn_shared_bucket(ctx)
    try:
        grab_bucket(ctx, placer, ids[placer])
        time.sleep(1.0)
        release_bucket(ctx, placer)
        body = until(ctx, f"[{placer or 'host'}] bucket rests", lambda: ctx.body_of(placer, ids[placer]),
                     lambda row: bodies.located(row) + bodies.asleep(row), 10)
        rest = body["position"]
        until(ctx, f"[{other or 'host'}] shows it where it rests", lambda: ctx.body_of(other, ids[other]),
              lambda row: [] if math.dist(bodies.position(row), rest) < 5 else [f"expected within 5 of {rest}"], 5)
        watch_rest(ctx, ids, placer, other, rest)
    finally:
        empty_hand(ctx, placer)
        delete_bucket(ctx, ids[""])


def scenario_host_sets_down_item(ctx):
    """The host's player sets a bucket down beside itself: the client shows it resting there, not falling."""
    sets_down_and_watches(ctx, "")


def cannot_take_hold(ctx, holder):
    """`holder`'s player grabs a bucket and holds it up; the other player stands by it, looks at it and holds
    Activate. An object is its mover's alone (2026-11-02 decision): the other's grab is refused, the holder still holds
    it, and both games show it in the holder's hands."""
    taker = "client" if holder == "" else ""
    ids = spawn_shared_bucket(ctx)
    try:
        mine, theirs = ids[holder], ids[taker]
        place_before(ctx, holder, mine, 90)
        ctx.face(holder, mine)
        ctx.grab(holder, mine)
        ctx.turn_to(holder, pitch=-10, rate=30, keep=[{"holding": mine}], name="lifts the bucket")
        # The taker stands beside the bucket, 90 degrees round from the holder, and looks at it.
        place_before(ctx, taker, theirs, 80, bearing=(ctx.bearing_of(holder, mine) + 90) % 360)
        ctx.turn_to(taker, face=theirs, rate=60, name="looks at the held bucket")
        both = ctx.act_both({
            holder: {"name": "keeps holding it", "until": [{"for": 3}], "keep": [{"holding": mine}], "seconds": 4,
                     "allow_menus": True},
            taker: {"name": "tries to grab it", "ready": ["takes_input"], "buttons": ["activate"],
                    "until": [{"for": 3}], "keep": [{"holding": 0}], "seconds": 4}}, expect=None)
        check(ctx, f"{holder or 'host'} alone keeps the bucket", dict(host=both.get(""), guest=both.get("client")),
              bodies.exclusive)
    finally:
        for game in GAMES:
            empty_hand(ctx, game)
        with cleanup(ctx):
            ctx.console_on(holder, "player.setangle x 0")
        delete_bucket(ctx, ids[""])


def scenario_host_cannot_take_guest_hold(ctx):
    """The client's player holds a bucket: the host's player cannot grab it from its hands."""
    cannot_take_hold(ctx, "client")

WIDE_BUCKET = "00012FDF"  # the bucket that stays on a head upside down (000747FB and the iron pot roll off)


def scenario_guest_bucket_trick(ctx):
    """The bucket trick: the client's player sets a wide bucket upside down on a host NPC's head, and it stays there in
    both games."""
    bucket_on_npc_head(ctx, "client", base=WIDE_BUCKET, upside_down=True, stays=True)

def scenario_host_bucket_trick(ctx):
    """The bucket trick's vanilla reference: the host's player sets it on its own NPC's head."""
    bucket_on_npc_head(ctx, "", base=WIDE_BUCKET, upside_down=True, stays=True)

def scenario_ragdoll_lies_as_host(ctx):
    """The wolf dies on both games and the copy follows its owner's fall and rest."""
    npc, _, copy = ctx.spawn_host_npc(WOLF, restrained=True)
    ctx.give_spell("", FIREBALL)
    place_before(ctx, "", npc, 400)
    trace = RagdollTrace(ctx, "ragdoll-lies-as-host", {"": {npc: "the host's wolf"}, "client": {copy: "the guest's copy"}})
    refs = {game: sorted(ids) for game, ids in trace.actors.items()}
    try:
        with record_bodies(ctx, trace.name, refs, trace.samples, filename="ragdoll.json") as (trace.folder, _):
            ctx.draw("")
            kill_wolf(ctx, npc)
            until(ctx, f"[guest] copy {copy:08X} dies", lambda: ctx.actors_on("client").get(str(copy), {}).get("dead"),
                  lambda dead: equals(dead, True, "copy dead"), 15)
            ctx.ragdoll_lies_as_owner("", npc, "client", copy)
    finally:
        with cleanup(ctx):
            ctx.sheathe("")
    check_fall(ctx, trace, npc, copy)


def kill_wolf(ctx, npc):
    def dead():
        return ctx.host_npc_state(npc).get("dead")

    # Up to four fireballs are part of the fight. Only continue after seeing the wolf alive.
    for shot in range(4):
        state = dead()
        if state is True:
            break
        if state is not False:
            raise Inconclusive("cannot see the wolf before the next fireball")
        ctx.cast_spell("", npc, FIREBALL)
        try:
            until(ctx, f"[host] wolf dies after fireball {shot + 1}", dead, ready, 3)
        except (Inconclusive, GameCrash):
            raise
        except TestFailure as error:
            if not str(error).startswith("Timed out after "):
                raise
    until(ctx, "[host] wolf is dead", dead, ready, 1)


def check_fall(ctx, trace, npc, copy, *, knockdown=False):
    pair = ("", npc, "client", copy)
    row = dict(trace=str(trace.folder), changed=[])
    try:
        owner = bodies.fall_frames(trace.samples[""], npc)
        shown = bodies.fall_frames(trace.samples["client"], copy)
    except Missing as error:
        sample(ctx, "ragdoll frames", row, gap=str(error))
        raise Inconclusive(f"{trace.folder}: {error}") from error
    for who, frames in (("owner", owner), ("copy", shown)):
        row[who] = dict(frames=len(frames), bodies=sum(any(f["bodies"]) for f in frames))
        for field in ("world", "subject", "actor_life", "registration"):
            seen = {f[field] for f in frames if field in f}
            if len(seen) > 1:
                row["changed"].append(f"{who} changed {field}: {sorted(seen)}")
    log("ragdoll: " + trace.report())
    row["jitter"] = trace.beyond_owner(*pair)
    if knockdown:
        row.update(motion=trace.compare(*pair), snaps=trace.copy_snaps(*pair),
                   **bodies.skeleton(owner, shown, trace.DELAY_RANGE))
        check(ctx, "fall, facing, visible skeleton and get-up", row,
              lambda r: bodies.trace_problems(r, getup=trace.GETUP_APART, stray=trace.MAX_STRAY))
    else:
        check(ctx, "wolf copy follows its owner's ragdoll", row, bodies.trace_problems)


def push_lydia(ctx, npc, copy, index, offset):
    place_before(ctx, "", npc, 250, bearing=0)
    place_before(ctx, "client", copy, 300, bearing=90)
    try:
        yaw = point(ctx.local_player("").get("rotation"), "host facing")[2] + offset
    except Missing as error:
        raise Inconclusive(str(error)) from error
    ctx.console_on("", f"{npc:X}.setangle z {math.degrees(yaw) % 360:.3f}")
    until(ctx, "copy faces the same way before the push",
          lambda: (ctx.actor_snapshot("client", copy).get("placement") or {}).get("rotation"),
          lambda rotation: bodies.faces(rotation, yaw), 5, setup=True)

    name = f"knockdown-front-and-back-{index}"
    trace = RagdollTrace(ctx, name, {"": {npc: "the host's Lydia"}, "client": {copy: "the copy"}})
    refs = {"": [npc], "client": [copy]}
    with record_bodies(ctx, name, refs, trace.samples, filename="ragdoll.json") as (trace.folder, _):
        animation = AnimTrace(ctx, name, {"": {npc: "lydia"}, "client": {copy: "lydia"}}, video=False)
        animation.__enter__()
        try:
            ctx.knocked_down_together("", npc, "client", copy, lambda: ctx.console_on("", f"player.pushactoraway {npc:X} 5"))
        finally:
            with cleanup(ctx):
                animation.__exit__(None, None, None)
    check_fall(ctx, trace, npc, copy, knockdown=True)


def scenario_knockdown_front_and_back(ctx):
    """Push a living NPC from the front and behind. Follow each fall and get-up."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA)
    try:
        for index, offset in enumerate((math.pi, 0, math.pi), 1):
            push_lydia(ctx, npc, copy, index, offset)
    finally:
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def scenario_world_changes_reach_guest(ctx):
    """Report every change and the world before and after the host puts things back."""
    refs = ctx.world_state("")
    problems = [f"before any change: {line}" for line in compare_worlds(ctx, "before any change")]
    gaps = []
    for name, pick, stage, change, undo in WORLD_CHANGES:
        try:
            fields = ctx.world_change_reaches_guest(name, pick, stage, change, undo, refs)
        except Inconclusive as error:
            gaps.append(f"{name}: {error}")
            continue
        for key, text in fields.items():
            target = gaps if key in ("stage", "test", "gap") else problems
            target.append(f"{name}: {key} {text}")
        sample(ctx, f"world change: {name}", dict(fields=fields), [describe_fields(fields)] if fields else [])
    try:
        misc = ctx.pick_reference(refs, "MISC")
        fields = ctx.created_reaches_guest(refs, refs[misc]["base"])
        if fields:
            problems.append(f"create: {describe_fields(fields)}")
    except Inconclusive as error:
        gaps.append(f"create: {error}")
    try:
        problems += [f"after restoration: {line}" for line in compare_worlds(ctx, "after putting everything back")]
    except Inconclusive as error:
        gaps.append(f"after restoration: {error}")
    if problems or gaps:
        message = "shared world: " + " | ".join(problems + gaps)
        raise ctx.failure(message) if problems else Inconclusive(message)


def reachable_roll(ctx):
    candidates = [r for r in ctx.world_state("").values()
                  if r.get("leveled") and r["has_3d"] and not r["flags"] & FORM_DISABLED and r.get("items")]
    unreachable = []
    for candidate in sorted(candidates, key=lambda r: (-r["leveled"], r["id"])):
        try:
            place_before(ctx, "client", candidate["id"], 100)
        except Inconclusive as error:
            unreachable.append(str(error))
            continue
        return candidate["id"]
    raise Inconclusive(f"no reachable container with a leveled roll in the inn: {unreachable}")


def scenario_guest_loots_hosts_roll(ctx, *, _game=None):
    """Take All from the reachable chest with the most leveled entries."""
    try:
        ctx.both_go(INN)
        ref = reachable_roll(ctx)
        roll = check(ctx, f"[host] {ref:X} leveled roll", ctx.container_items("", ref), bodies.roll, setup=True)
        ctx.activate_on("client", ref)
        chest_list(ctx, "client")
        check(ctx, f"[guest] {ref:X} opened with host roll",
              dict(host=roll, guest=ctx.container_items("client", ref)), chest.agreement)

        def counts():
            return {item: ctx.item_count("client", 0x14, item) for item in roll}

        carried = check(ctx, "[guest] bag before Take All", counts(), bodies.bag_counts)
        ctx.tap_key("client", TAKE_ALL_KEY)
        until(ctx, "[guest] menu closes", lambda: ctx.takes_input("client"), ready, 5)
        until(ctx, "[guest] gains the host roll", lambda: dict(before=carried, after=counts(), roll=roll), bodies.looted, 10)
        until(ctx, f"[host] {ref:X} is empty",
              lambda: dict(host=ctx.container_items("", ref), guest=ctx.container_items("client", ref)),
              lambda row: chest.item_differences(row["host"], {}, "host", "expected"), 10)
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def model(ref):
    if ref is None:
        return None
    return dict(base=ref.get("base"), has_3d=ref.get("has_3d"), hidden=ref.get("hidden"),
                nodes=sorted(ref.get("pose", {})))


def scenario_placed_leveled_items_are_hosts(ctx):
    """Compare the actual chosen bases, visibility and node names in Soljund's Sinkhole."""
    try:
        ctx.both_go(SINKHOLE)
        refs = ctx.world_state("")
        picked = sorted(i for i, r in refs.items() if (r.get("changes") or 0) & BASE_PICKED and i < CREATED_ID)
        if not picked:
            raise Inconclusive(f"[host] nothing in {SINKHOLE} picked its base")

        def read():
            host, guest = (ctx.world_state(game, picked) for game in GAMES)
            return {f"{ref:X}": dict(host=model(host.get(ref)), guest=model(guest.get(ref))) for ref in picked}

        until(ctx, f"[guest] {len(picked)} picked bases as the host's", read, bodies.picked_bases, 5)
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)
