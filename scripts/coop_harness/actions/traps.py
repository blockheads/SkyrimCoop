"""Traps (docs/re/systems/traps.md): who a trap touched and hurt, in each game."""
import math
import time

from ..checks import Missing, traps
from ..checks.inventory import number, point
from ..comparisons import first_body
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, sample, until
from .physics import GAMES, event_cursors, events_since


def trap_round(ctx, game, at, gap, holder_at, use, pull, walk_on, walk_within, seconds):
    other = "client" if not game else ""
    actions = []
    if walk_on:
        # A dart can land during the approach.
        since = event_cursors(ctx)
        before = check(ctx, "health before walking onto trap", ctx.player_health(game), traps.initial_health, setup=True)
        ctx.reach(game, walk_on, walk_within, False)
        actions.append(ctx.player_health(game))
    else:
        ctx.put_player(game, at, gap)
    if holder_at:
        ctx.put_player(other, holder_at)
    if not walk_on:
        since = event_cursors(ctx)
        before = check(ctx, "health before trap fires", ctx.player_health(game), traps.initial_health, setup=True)
    if use:
        ctx.name_handle("trap_lever", {"host": int(use, 16), "guest": int(use, 16)})
        ctx.use(game, "trap_lever")
    if pull:
        ctx.put_player(other, pull, 120.0)
        ctx.name_handle("trap_lever", {"host": int(pull, 16), "guest": int(pull, 16)})
        ctx.use(other, "trap_lever")

    end = time.monotonic() + seconds
    if use or pull:
        actions.append(ctx.player_health(game))
    watch = []
    while time.monotonic() < end:
        now = ctx.player_health(game)
        if not watch or now != watch[-1]:
            watch.append(now)
        time.sleep(0.03)
    row = dict(before=before, actions=actions, watch=watch, struck={},
               ended=(ctx.actor_place(game, 0x14) or {}).get("position"))
    final = ctx.player_health(game)
    try:
        row["hits"] = traps.damage(row)
        row["samples"] = [before, *actions, min(before, *actions, *watch, number(final, "final health"))]
        for side, label in zip(GAMES, ("host", "guest")):
            events = events_since(ctx, side, since[side])
            row[label] = traps.contacts(events, 12)
            targets = (0x14, ctx.other_player_form(side))
            row["struck"][label] = [f"{target:X} by {cause:X}" for target, cause in traps.hits(events, targets)][:8]
    except (Missing, Inconclusive) as error:
        sample(ctx, "trap round", row, gap=str(error))
        raise Inconclusive(f"trap round: {error}") from error
    return row


def body_views(ctx, game, ids):
    refs = ctx.world_state(game, [int(i, 16) for i in ids])
    result = {}
    for ref in ids:
        body = first_body(refs.get(int(ref, 16)))
        result[ref] = None if body is None else dict(motion=body.get("motion"), position=body.get("position"))
    return result


def horse_health(ctx, game, actor):
    return (ctx.actor_state(game, actor).get("values") or {}).get("health")


class TrapActions:
    def floor_under(ctx, instance, at, above=120.0, below=300.0):
        """The floor under `at` [x, y, z] in that game, as the character controller meets it (a ray down, layer 30):
        its point, or a failure naming what the ray found (nothing, a wall, a ceiling)."""
        x, y, z = at
        start = z + above
        for _ in range(6):  # a surface well above `at` (a beam's top) is passed under: the floor nearest `at`
            for _ in range(10):  # a frame's picks can be spent: the next frame's
                reply = ctx.game(instance).rpc({"cmd": "ray", "from": [x, y, start], "to": [x, y, z - below], "layer": 30}) or {}
                if reply.get("ok"):
                    break
                time.sleep(0.05)
            ray = reply.get("ray") or {}
            if not reply.get("ok") or not ray.get("hit"):
                raise Inconclusive(f"[{instance or 'host'}] no floor within {below:.0f} below {at}: {reply}")
            try:
                floor = point(ray.get("point"), "floor")
                steep = point(ray.get("normal"), "surface normal")[2] < 0.7
            except Missing as error:
                raise Inconclusive(f"floor under {at}: {error}") from error
            if ray.get("layer") == 12 or steep:  # trigger or tripwire
                start = floor[2] - 0.5
            elif floor[2] >= z + 60:
                start = floor[2] - 8
            else:
                return floor
        raise Inconclusive(f"[{instance or 'host'}] no usable floor under {at}: {ray}")

    def put_player(ctx, instance, at, gap=0.0):
        """That game's player at `at`: [x, y, z] on the floor a ray finds under it (fails if none, never a blind setpos),
        or a reference (hex string) it then stands `gap` units from on a floor the plugin checked with rays, facing it.
        Returns once it stands there, not falling."""
        try:
            if isinstance(at, str):
                ctx.player_command(instance, {"cmd": "place", "target": int(at, 16), "distance": gap or 1.0})
                return
            floor = ctx.floor_under(instance, at)
            ctx.player_command(instance, {"cmd": "place", "position": [floor[0], floor[1], floor[2] + 2.0]})
        except GameCrash:
            raise
        except TestFailure as error:
            raise Inconclusive(f"could not stand at {at}: {error}") from error
        time.sleep(0.5)
        where = (ctx.actor_place(instance, 0x14) or {}).get("position")
        check(ctx, f"[{instance or 'host'}] on floor at {at}", dict(where=where, floor=floor), traps.standing, setup=True)

    def trap_rounds(ctx, who, at, away, rounds=4, seconds=6.0, health=1000, holder_at=None, gap=0.0, use=None, pull=None, walk_on=None, walk_within=60.0):
        """Reset off the trigger, then walk on, stand on the plate or use the recorded lever."""
        game = "" if who == "host" else "client"
        other = "client" if not game else ""
        if rounds <= 0 or seconds <= 0:
            raise Inconclusive("trap trial needs a timed round")
        results = []
        ctx.console_on(game, f"player.setav health {health}")
        try:
            ctx.console_on(game, "player.modav healrate -0.7")
            try:
                for n in range(rounds):
                    ctx.put_player(game, away)
                    if holder_at:
                        ctx.put_player(other, [away[0] + 80, away[1], away[2]])
                    time.sleep(3.0)
                    ctx.console_on(game, f"player.restoreav health {health}")
                    time.sleep(0.5)
                    row = trap_round(ctx, game, at, gap, holder_at, use, pull, walk_on, walk_within, seconds)
                    sample(ctx, f"[{who}] trap at {at} round {n + 1}", row)
                    results.append(row)
                ctx.put_player(game, away)
            finally:
                with cleanup(ctx):
                    ctx.console_on(game, "player.modav healrate 0.7")
        finally:
            with cleanup(ctx):
                ctx.console_on(game, "player.setav health 100")
        return results

    def expect_trap_hurts(ctx, who, at, away, rounds=4, holder_at=None, gap=0.0, use=None, seconds=6.0, pull=None, health=1000, least=None, walk_on=None, walk_within=60.0):
        """Keep every recorded round, including misses on randomly firing traps."""
        results = ctx.trap_rounds(who, at, away, rounds, seconds=seconds, health=health, holder_at=holder_at,
                                  gap=gap, use=use, pull=pull, walk_on=walk_on, walk_within=walk_within)
        check(ctx, f"[{who}] trap damage at {at}", dict(results=results, rounds=rounds,
                                                      least=rounds if least is None else least), traps.hurt)
        return results

    def body_readings(ctx, ids, motion=None):
        """Host motion and place before a reload."""
        return check(ctx, "host bodies before load", body_views(ctx, "", ids), lambda row: traps.motion_readings(row, motion))

    def expect_bodies_as_host(ctx, ids, seconds=5.0, within=20.0, like=None):
        """Every observation must match, even if a falling rock later snaps back."""
        start = time.monotonic()
        while True:
            row = dict(host=body_views(ctx, "", ids), guest=body_views(ctx, "client", ids),
                       seconds=time.monotonic() - start)
            check(ctx, f"bodies as host at {row['seconds']:.1f}s", row, lambda pair: traps.as_host(pair, within, like))
            if time.monotonic() - start >= seconds:
                return {ref: body["motion"] for ref, body in row["host"].items()}
            time.sleep(0.5)

    def rider_meets_trap(ctx, instance, horse, base="7144D", ahead=400.0, aside=500.0, seconds=4.0):
        """The guest's player, riding `horse`, rides onto a trap (`base`: a bear trap, which fires on OnTriggerEnter) the
        host placed `ahead` units before it (the host's player then `aside` units to the right): the guest's game takes
        exactly one hit with no actor cause on the horse (TESHitEvent) and its health drops, and the host's copy shows it; else fails naming
        each game's trap contacts and hits. Returns the health before and after."""
        if instance not in ("client", "guest"):
            raise ctx.failure(f"rider_meets_trap: the rider is the guest's player (the host's stages the trap), not {instance!r}")
        placement = ctx.player_snapshot("client").get("placement") or {}
        try:
            at = point(placement.get("position"), "rider position")
            heading = point(placement.get("rotation"), "rider rotation")[2]
        except Missing as error:
            raise Inconclusive(str(error)) from error
        # Skyrim's heading: 0 north (+y), clockwise.
        spot = [at[0] + ahead * math.sin(heading), at[1] + ahead * math.cos(heading), at[2]]
        ctx.put_player("", spot)
        trap = ctx.place_object(base)
        ctx.put_player("", [spot[0] + aside * math.cos(heading), spot[1] - aside * math.sin(heading), spot[2]])
        owner, copy = ctx.resolve(horse, "client"), ctx.resolve(horse, "")

        before = check(ctx, "horse health before ride", horse_health(ctx, "client", owner), traps.initial_health, setup=True)
        since = event_cursors(ctx)
        ctx.hold_key("client", "w", seconds)

        def read_hit():
            guest = events_since(ctx, "client", since["client"])
            row = dict(before=before, health=horse_health(ctx, "client", owner), trap=trap,
                       causes=traps.causes(guest, owner))
            if row["causes"] and row["causes"] != [0]:
                check(ctx, "horse hit count and cause", row, traps.horse_hit)
            host = events_since(ctx, "", since[""])
            row["contacts"] = {"host": traps.contacts(host, 6, names=True),
                               "guest": traps.contacts(guest, 6, names=True)}
            return row

        hurt = until(ctx, "[guest] the trap hurts the horse", read_hit, traps.horse_hurt, 5)
        after = hurt["health"]
        until(ctx, "[host] its copy of the horse shows the hit",
              lambda: dict(copy=horse_health(ctx, "", copy), owner=after), traps.horse_copy, 5)
        # A second hit can land while the copy catches up.
        try:
            final = read_hit()
        except Missing as error:
            raise Inconclusive(str(error)) from error
        check(ctx, "horse took one hit through copy agreement", final, traps.horse_hit)
        return {"before": before, "after": after}

    def other_player_form(ctx, instance):
        """That game's copy of the other player (0: none)."""
        try:
            return ctx.other_player(ctx.actors_on(instance)) or 0
        except GameCrash:
            raise
        except TestFailure:
            return 0
