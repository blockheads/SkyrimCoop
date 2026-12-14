"""The guest operates scripted objects in the host's world."""
from ..actions.physics import place_before
from ..actions.inventory import count_now, wait_count
from ..actions.magic import reading
from ..checks import ownership as objects
from ..checks.actors import guest_copy
from ..checks.inventory import counts, equals
from ..checks.session import field
from ..common import (
    CLAW_RINGS, DOOR_CLOSED, DOOR_OPEN, HALLDIR_STAFF, HOME_CELL, KOLBJORN_CELL, KOLBJORN_PLATE,
    PLATE_SCRIPT, REBELS_CAIRN_CELL, RED_EAGLE_SWORD, SECRET_DOOR, SOLJUND_CELL, SOLJUND_FIRE_DAMAGE,
    SOLJUND_SCRIPT, SOLJUND_TRIGGER, SWORD_BOX, SWORD_IN_STONE,
)
from ..comparisons import pose_difference, reference_differences
from ..errors import cleanup
from ..evidence import check, observing, sample, until

GAMES = ("", "client")
RING_SCRIPT = "HallofStoriesDiskScript"


def script_state(ctx, game, ref, script):
    # An empty state on a bound script is meaningful. An unanswered command is not a state.
    reply = ctx.game(game).rpc({"cmd": "script_state", "object": ref, "script": script}) or {}
    state = reply.get("state")
    return state.lower() if reply.get("ok") and isinstance(state, str) else None


def scenario_plate_counts_client(ctx):
    """Walking over the pressure plate depresses it and releases it again on the host."""
    def plate(game):
        return script_state(ctx, game, KOLBJORN_PLATE, PLATE_SCRIPT)

    try:
        ctx.both_go(KOLBJORN_CELL)
        check(ctx, f"plate {KOLBJORN_PLATE:X} starts up", dict(host=plate(""), guest=plate("client")),
              lambda row: counts(row, dict(host="waiting", guest="waiting")), setup=True)
        place_before(ctx, "client", KOLBJORN_PLATE, 150)
        ctx.press("client", "forward")
        try:
            until(ctx, "[host] plate down under the guest", lambda: plate(""),
                  lambda state: equals(state, "intrigger", "plate"), 10)
            until(ctx, "[host] plate up behind the guest", lambda: plate(""),
                  lambda state: equals(state, "waiting", "plate"), 10)
        finally:
            with cleanup(ctx):
                ctx.release("client", "forward")
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def scenario_sword_box_asks_client(ctx):
    """The host's script takes and returns the guest's sword once and swaps the visible references."""
    check(ctx, "[guest] starts without Red Eagle's sword", ctx.item_count("client", 0x14, RED_EAGLE_SWORD),
          lambda n: equals(n, 0, "swords"), setup=True)
    added = []
    try:
        ctx.both_go(REBELS_CAIRN_CELL)
        copy = ctx.client_on_host()
        check(ctx, "both secret doors start closed and the host has no sword",
              dict(host=ctx.door_state("", SECRET_DOOR), guest=ctx.door_state("client", SECRET_DOOR),
                   swords=ctx.item_count("", 0x14, RED_EAGLE_SWORD)),
              lambda row: objects.starting_door(row, DOOR_CLOSED), setup=True)
        for game in GAMES:
            place_before(ctx, game, SECRET_DOOR, 400)
        with observing("sword box setup"):
            ctx.console_on("client", f"player.additem {RED_EAGLE_SWORD:08X} 1")
            sword_count(ctx, 1, setup=True)
            # Only the outfit is copied. Give each actor the spare staff without equipping it.
            for game, actor, ref in (("client", 0x14, "player"), ("", copy, f"{copy:X}")):
                held = count_now(ctx, game, actor, HALLDIR_STAFF)
                if held == 0:
                    ctx.console_on(game, f"{ref}.additem {HALLDIR_STAFF:X} 1")
                    added.append((game, ref))
                wait_count(ctx, f"[{game or 'host'}] {ref} carries the staff", game, actor, HALLDIR_STAFF,
                           max(1, held), 5, setup=True)
        _, since = ctx.engine_events("")
        before = until(ctx, "guest and copy have matching hands without the staff",
                       lambda: sword_hands(ctx.worlds(live=True)),
                       lambda row: objects.sword_hands(row, copy, HALLDIR_STAFF), 5, setup=True)
        for ref, inserted in ((SWORD_BOX, True), (SWORD_IN_STONE, False)):
            ctx.activate_on("client", ref)
            secret_door(ctx, DOOR_OPEN if inserted else DOOR_CLOSED)
            stone(ctx, inserted)
            sword_count(ctx, 0 if inserted else 1)
            phase = "insertion" if inserted else "return"
            worlds = ctx.worlds(live=True)
            events, end = ctx.engine_events("", since, strict=True)
            check(ctx, f"[host] no staff equip through sword {phase}",
                  dict(since=since, next=end, events=[e for e in events if e["kind"] in ("equip", "unequip")]),
                  lambda row: objects.stayed_unequipped(row["events"], copy, HALLDIR_STAFF))
            check(ctx, f"guest and copy keep their hands after sword {phase}", sword_hands(worlds),
                  lambda row: objects.sword_hands(row, copy, HALLDIR_STAFF, before["owner"]))
            since = end
    finally:
        with cleanup(ctx):
            if swords := count_now(ctx, "client", 0x14, RED_EAGLE_SWORD):
                ctx.console_on("client", f"player.removeitem {RED_EAGLE_SWORD:08X} {swords}")
        for game, ref in added:
            with cleanup(ctx):
                ctx.console_on(game, f"{ref}.removeitem {HALLDIR_STAFF:X} 1")
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def secret_door(ctx, state):
    for game in GAMES:
        until(ctx, f"[{game or 'host'}] secret door {SECRET_DOOR:X} reaches state {state}",
              lambda: ctx.door_state(game, SECRET_DOOR), lambda value: equals(value, state, "door state"), 15)


def stone(ctx, inserted):
    for game in GAMES:
        until(ctx, f"[{game or 'host'}] {'sword in stone' if inserted else 'box restored'}",
              lambda: dict(sword=ctx.ref_enabled(game, SWORD_IN_STONE), box=ctx.ref_enabled(game, SWORD_BOX)),
              lambda row: objects.stone(row, inserted), 5)


def sword_count(ctx, expected, *, setup=False):
    until(ctx, f"guest and host record agree on {expected} Red Eagle swords",
          lambda: dict(guest=ctx.item_count("client", 0x14, RED_EAGLE_SWORD),
                       recorded=reading(ctx, "", "guest_item_count", item=RED_EAGLE_SWORD).get("count")),
          lambda row: counts(row, dict(guest=expected, recorded=expected)), 5, setup=setup)
    check(ctx, "[host] no sword appeared", ctx.item_count("", 0x14, RED_EAGLE_SWORD),
          lambda n: equals(n, 0, "swords"), setup=setup)


def sword_hands(worlds):
    with observing("guest and copy hands"):
        host, guest = worlds
        form, actor = guest_copy(host)
        return dict(form=form, owner=field(guest["20"], "state", dict).get("hands"),
                    copy=field(actor, "state", dict).get("hands") if form else None)


def scenario_statue_fires_at_client(ctx):
    """Only the host's trigger runs. Its statue hits the guest copy and burns the guest player."""
    try:
        ctx.both_go(SOLJUND_CELL)
        copy = ctx.client_on_host()
        _, since = ctx.engine_events("")
        _, guest_since = ctx.engine_events("client")
        place_before(ctx, "client", SOLJUND_TRIGGER, 200)
        ctx.press("client", "forward")
        try:
            until(ctx, "[host] the trigger is polling", lambda: script_state(ctx, "", SOLJUND_TRIGGER, SOLJUND_SCRIPT),
                  lambda state: equals(state, "polling", "trigger"), 10)
        finally:
            with cleanup(ctx):
                ctx.release("client", "forward")
        watch_statue(ctx, since, copy)
        check(ctx, "[guest] its own trigger stayed idle", script_state(ctx, "client", SOLJUND_TRIGGER, SOLJUND_SCRIPT),
              objects.guest_trigger)
        until(ctx, "[guest] the host's fire burns the player",
              lambda: [dict(target=e.get("target"), effect=e.get("effect"))
                       for e in ctx.engine_events("client", guest_since)[0] if e.get("kind") == "magic_effect_apply"],
              lambda row: objects.burns(row, SOLJUND_FIRE_DAMAGE), 5)
    finally:
        for game in GAMES:
            with cleanup(ctx):
                ctx.console_on(game, "player.restoreav health 1000")
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def watch_statue(ctx, since, copy):
    def hits():
        targets = sorted(ctx.fire_hits(since))
        if 0x14 in targets:
            problems = objects.statue_hits(targets, copy)
            sample(ctx, "statue hit the host", targets, problems)
            raise ctx.failure(" | ".join(problems))
        return targets

    until(ctx, "[host] the statue hits only the guest character", hits, lambda row: objects.statue_hits(row, copy), 15)


def scenario_ring_turns_for_client(ctx):
    """Three guest activations turn the host's script and both visible rings."""
    ring = next(iter(CLAW_RINGS))
    try:
        ctx.before_claw_door()
        state = starting_ring(ctx, ring)
        same_pose(ctx, ring, 5, setup=True)
        for _ in range(3):
            state = objects.turned(state)
            ctx.activate_on("client", ring)
            ring_turn(ctx, ring, state)
            same_pose(ctx, ring, 10)
            check(ctx, f"[guest] ring {ring:X} script stayed idle", script_state(ctx, "client", ring, RING_SCRIPT),
                  lambda state: equals(state, "", "guest ring state"))
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def scenario_late_join_gets_ring_pose(ctx):
    """A rejoining guest sees a ring turned while away, without having seen the animation."""
    ring = next(iter(CLAW_RINGS))
    start = None
    try:
        ctx.before_claw_door()
        same_pose(ctx, ring, 5, setup=True)
        start = starting_ring(ctx, ring)
        ctx.disconnect_client()
        ctx.console_on("", f"{ring:X}.activate player")
        ring_turn(ctx, ring, objects.turned(start))
        ctx.rejoin_client()
        same_pose(ctx, ring, 15)
    finally:
        with cleanup(ctx):
            if start is not None:
                restore_ring(ctx, ring, start)
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def starting_ring(ctx, ring):
    return check(ctx, f"[host] starting position of ring {ring:X}", script_state(ctx, "", ring, RING_SCRIPT),
                 objects.ring_start, setup=True)


def ring_turn(ctx, ring, state):
    until(ctx, f"[host] ring {ring:X} turns to {state}", lambda: script_state(ctx, "", ring, RING_SCRIPT),
          lambda value: equals(value, state, "ring state"), 10)


def same_pose(ctx, ring, seconds, *, setup=False):
    until(ctx, f"ring {ring:X} has the same pose and record in both games",
          lambda: dict(host=ctx.world_state("", [ring]).get(ring), guest=ctx.world_state("client", [ring]).get(ring)),
          lambda row: objects.ring_pose(row, reference_differences, pose_difference), seconds, setup=setup)


def restore_ring(ctx, ring, start):
    for _ in range(2):
        before = starting_ring(ctx, ring)
        if before != start:
            ctx.console_on("", f"{ring:X}.activate player")
            until(ctx, f"[host] ring {ring:X} turns on", lambda: script_state(ctx, "", ring, RING_SCRIPT),
                  lambda state: objects.changed(state, before), 10)
