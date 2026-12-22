"""Checked actions (docs/design/checked-actions.md): the player acts frame by frame inside the game, which checks
the action's conditions every frame and reports how it ended. The verbs scenarios and the MCP layer play with."""
import bisect
import math
import time

from ..errors import GameCrash, TestFailure, cleanup
from ..utilities import log


def _name(instance):
    return instance or "host"


class PlayActions:
    def act_start(ctx, instance, spec):
        """Starts a checked action in that game (the plugin's `act`); returns its id."""
        return ctx.player_command(instance, {"cmd": "act", **spec})["id"]

    def act_finish(ctx, instance, action_id, timeout):
        """Waits for that game's action to end: its outcome {status, reason, frame, seconds, watched, series?}."""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            state = ctx.player_command(instance, {"cmd": "act_state"})
            if state.get("id") != action_id:
                raise ctx.failure(f"[{_name(instance)}] its action {action_id} was replaced by {state.get('id')}")
            if state.get("phase") == "ended":
                return state["outcome"]
            ctx.check_for_crash()
            time.sleep(0.05)
        ctx.player_command(instance, {"cmd": "act_cancel"})
        raise ctx.failure(f"[{_name(instance)}] its action {action_id} did not end in {timeout:.0f}s")

    def act(ctx, instance, spec, *, expect="done"):
        """One checked action, waited for. Fails the scenario unless it ends as `expect` (None: any), naming the
        frame and the condition that broke. Returns the outcome (its watched values under "watched")."""
        what = spec.get("name", "acts")
        ctx.CURRENT_STEP.update(description=f"[{_name(instance)}] {what}", time=time.time())
        log(f"[{_name(instance)}] {what}...")
        action_id = ctx.act_start(instance, spec)
        outcome = ctx.act_finish(instance, action_id, spec.get("ready_seconds", 5) + spec.get("seconds", 20) + 10)
        if expect and outcome["status"] != expect:
            raise ctx.failure(f"[{_name(instance)}] {what}: {outcome['status']}"
                              + (f", {outcome['reason']}" if outcome.get("reason") else "")
                              + (f" (watched {ctx.describe_watched(outcome)})" if outcome.get("watched") else ""))
        return outcome

    def act_both(ctx, specs, *, expect="done"):
        """Checked actions in several games at once ({instance: spec}), e.g. one game acting while another watches
        what it shows: {instance: outcome}, each with its series stamped by the wall clock (one machine)."""
        started = {instance: ctx.act_start(instance, spec) for instance, spec in specs.items()}
        outcomes = {}
        for instance, action_id in started.items():
            spec = specs[instance]
            outcomes[instance] = ctx.act_finish(instance, action_id, spec.get("ready_seconds", 5) + spec.get("seconds", 20) + 10)
        for instance, outcome in outcomes.items():
            if expect and outcome["status"] != expect:
                raise ctx.failure(f"[{_name(instance)}] {specs[instance].get('name', 'acts')}: {outcome['status']}"
                                  + (f", {outcome['reason']}" if outcome.get("reason") else ""))
        return outcomes

    def describe_watched(ctx, outcome):
        return ", ".join(f"{name} {value['min']:.1f} to {value['max']:.1f}" for name, value in outcome["watched"].items()
                         if value.get("min") is not None)

    def series_at(ctx, outcome, column, wall_ms):
        """A watched value (its column in the series, 0 the first watch) at that wall-clock time, the nearest sample."""
        rows = outcome.get("series") or []
        if not rows:
            return None
        times = [row[0] for row in rows]
        i = min(bisect.bisect_left(times, wall_ms), len(rows) - 1)
        if i and abs(times[i - 1] - wall_ms) < abs(times[i] - wall_ms):
            i -= 1
        return rows[i][1 + column]

    def bearing_of(ctx, instance, target):
        """Which side of `target` that game's player stands on (degrees, 0 north, 90 east), as `place_before` takes it."""
        me, at = ctx.my_position(instance), ctx.body_of(instance, target)["position"]
        return math.degrees(math.atan2(me[0] - at[0], me[1] - at[1])) % 360

    def wait_until_settled(ctx, target, player, still=0.3, timeout=5):
        """Ready to act on `target`: asleep in both games, and `player`'s copy in the other game where its player
        stands, for `still` seconds (a teleport reaches the other game a moment later)."""
        other = "" if player == "client" else "client"
        copy = ctx.wait_on(other, f"shows {_name(player)}'s character", ctx.other_player)
        def settled():
            bodies = [ctx.body_of(game, target) for game in ("", "client")]
            shown = (ctx.actors_on(other).get(str(copy)) or {}).get("actual")
            return (all(b and not b["awake"] for b in bodies) and shown
                    and math.dist(shown[:2], ctx.my_position(player)[:2]) < 5)
        return ctx.wait_for(f"{target:X} is still in both games and {_name(player)}'s copy has arrived",
                            ctx.comes_true_for(settled, still), timeout)

    def comes_true_for(ctx, predicate, seconds):
        """A wait_for predicate: true once `predicate` has held for `seconds`."""
        since = {"at": None}
        def held():
            if not predicate():
                since["at"] = None
                return False
            since["at"] = since["at"] or time.monotonic()
            return time.monotonic() - since["at"] >= seconds
        return held

    # --- Verbs ---

    def turn_to(ctx, instance, *, yaw=None, pitch=None, face=None, rate=60, keep=(), watch=(), seconds=10, name=None):
        """The player turns by mouse to a heading and pitch, or toward a reference, at most `rate` degrees a second,
        until it aims there within half a degree. `face`: a form id, a handle name or a point."""
        if isinstance(face, str):
            face = ctx.resolve(face, instance)
        turn = {"rate": rate}
        for key, value in (("yaw", yaw), ("pitch", pitch), ("face", face)):
            if value is not None:
                turn[key] = value
        return ctx.act(instance, {"name": name or "turns", "ready": ["takes_input"], "turn": turn, "until": ["aimed"],
                                  "keep": list(keep), "watch": list(watch), "seconds": seconds})

    def kill(ctx, target):
        """The host's game kills `target` (a handle or form id) at once, as the console's kill, and waits until the
        other game's copy is dead too: its ragdoll falls where it stood."""
        npc = ctx.resolve(target, "")
        ctx.console_on("", f"{npc:08X}.kill")
        ctx.wait_for(f"[host] {npc:X} dies", lambda: ctx.host_npc_state(npc).get("dead"), 5)
        copy = ctx.resolve(target, "client")
        ctx.wait_on("client", f"its copy {copy:08X} dies", lambda actors: actors.get(str(copy), {}).get("dead"))
        # Its reference stands still through the death clip; the ragdoll falls after it (golden-claw 20261221-185222).
        fell = []

        def ragdoll_slept():
            parts = ctx.ragdoll_of("client", copy)
            awake = any(part.get("awake") for part in parts)
            fell.extend([True] if awake else [])
            return bool(parts) and bool(fell) and not awake
        ctx.wait_for(f"[client] its copy {copy:08X}'s ragdoll falls and sleeps", ragdoll_slept, 15)
        # A body on a slope rolls on for seconds: a player reaches for it where it lies.
        lies = ctx.comes_to_rest(lambda: (ctx.actors_on("client").get(str(copy)) or {}).get("actual"))
        ctx.wait_for(f"[client] its copy {copy:08X}'s body comes to rest", lies, 15)

    def reanimate(ctx, target, spell="16C3F"):
        """The host's player casts a target-actor Reanimate spell (default Dread Zombie, 16C3F) on dead `target` and
        waits until the host's NPC is up and alive (life state 4 at its GetUpEnd, docs/re/systems/reanimate.md)."""
        npc = ctx.resolve(target, "")
        life = lambda: ctx.actor_snapshot("", npc).get("mod", {}).get("runtime", {}).get("life_state")
        resting = lambda: life() == 2 and not (ctx.actor_snapshot("", npc).get("ragdoll") or {}).get("awake")
        # 34750 needs life state 2 (a cast on a body still dying does nothing); its kActionGetUp was refused while the
        # ragdoll still moved (the effect held, the body never got up; duo 2026-12-03).
        ctx.wait_for(f"[host] {npc:X} has finished dying and lies still", ctx.comes_true_for(resting, 0.5), 20)
        ctx.console_on("", f"player.cast {spell} {npc:08X} left")
        ctx.wait_for(f"[host] {npc:X} gets up reanimated", lambda: life() == 4, 15)

    def comes_near(ctx, target, to="player", within=200.0, seconds=15):
        """Waits until the host's `target` has walked up within `within` units of `to` there on its own (a follower
        catching up with its leader)."""
        npc, other = ctx.resolve(target, ""), ctx.resolve(to, "")
        ctx.wait_for(f"[host] {npc:X} comes within {within:.0f} of {other:X}",
                     lambda: math.dist(ctx.place_of("", npc)[:2], ctx.place_of("", other)[:2]) < within, seconds)

    def grab(ctx, instance, target):
        """The player, standing and looking at it, holds Activate until it holds `target` (a grab), then lets go of
        the button: the object stays held. `target`: a form id or a handle name."""
        target = ctx.resolve(target, instance)
        # Skyrim grabs what the crosshair is on (StartGrabObject 40552).
        on = lambda: ctx.player_command(instance, {"cmd": "camera"}).get("crosshair") or 0
        ctx.wait_for(f"[{_name(instance)}] the crosshair on {target:X}", lambda: on() == target, 2,
                     explain=lambda: f"the crosshair is on {f'{on():X}' if on() else 'nothing'}, not {target:X}")
        # 42420 tries a hold once a press; a key-up it never saw leaves its bytes set.
        log(f"[{_name(instance)}] before the grab: activate {ctx.local_player(instance).get('activate')}")
        try:
            return ctx.act(instance, {"name": f"grabs {target:X}", "ready": ["takes_input", "on_ground"], "buttons": ["activate"],
                                      "until": [{"holding": target}], "seconds": 3})
        except GameCrash:
            raise
        except TestFailure:
            with cleanup(ctx):
                if ctx.local_player(instance).get("grabbed"):
                    ctx.tap(instance, "activate")
                    ctx.wait_for(f"[{_name(instance)}] lets go after failed grab",
                                 lambda: ctx.local_player(instance).get("grabbed") == 0, 4)
            raise

    def carry(ctx, instance, held, buttons, seconds, *, keep=(), watch=()):
        """The player walks with `held` for that long (`buttons`: forward, back, strafes), failing on the frame it is
        no longer held. `held`: a form id or a handle name."""
        held = ctx.resolve(held, instance)
        return ctx.act(instance, {"name": f"carries {held:X} ({' '.join(buttons)} {seconds:g} s)", "ready": ["takes_input"],
                                  "buttons": list(buttons), "until": [{"for": seconds}], "seconds": seconds + 2,
                                  "keep": [{"holding": held}, *keep], "watch": list(watch)})
