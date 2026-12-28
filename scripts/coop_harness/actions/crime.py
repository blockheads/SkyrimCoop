"""Recorded crime actions and the observations behind them."""
import math
import time
from contextlib import contextmanager

from ..checks import Missing, crime, story
from ..checks.dialogue import field
from ..checks.inventory import equals, point
from ..errors import GameCrash, Inconclusive, TestFailure
from ..evidence import check, require_reading, sample, until
from ..pace import PACE, played
from ..utilities import log
from .expectations import GAMES
from .magic import reading, status

READS = {"read", "known_crime", "owns", "knowledge", "reaction", "detection", "jail_state",
         "actor_state", "stealth_meter", "trespass_state"}


@contextmanager
def setup(description):
    """A blocked approach or missing fixture prevents the player reaching the test."""
    try:
        yield
    except (GameCrash, Inconclusive):
        raise
    except (TestFailure, Missing) as error:
        raise Inconclusive(f"{description}: {error}") from error


def targets(ctx, actor, *, copy=None):
    world = status(ctx, "").get("world")
    if not isinstance(world, dict) or not isinstance(world.get("20"), dict):
        raise Inconclusive("no host world snapshot")
    if str(actor) not in world:
        return {"absent": True}
    ai = (world[str(actor)] or {}).get("ai") or {}
    row = {key: ai.get(key) for key in ("combat_target", "package_target", "running_package")}
    if copy is not None:
        row["copy_ai"] = (world.get(str(copy)) or {}).get("ai")
    return row


def hud(ctx, game):
    with setup(f"[{game or 'host'}] HUD unavailable"):
        return ctx.player_command(game, {"cmd": "hud_messages"})


def warning_count(ctx, count, seconds=0, *, staging=False):
    description = f"the party has spent {count} theft warnings"

    def read():
        return ctx.crime_command("", "read").get("warnings")

    def problems(value):
        return equals(value, count, "theft warnings")

    if seconds:
        value = until(ctx, description, read, problems, seconds, setup=staging)
    else:
        value = check(ctx, description, read(), problems, setup=staging)
    return {"warnings": value}


def scene_call(ctx, scene, function):
    request = {"cmd": "papyrus_call", "class": "Scene", "function": function, "self": int(scene, 16), "args": []}
    call = ctx.player_command("", request).get("id")
    if type(call) is not int or call <= 0:
        raise Inconclusive(f"no Papyrus call id for Scene.{function}")
    reply = until(ctx, f"Scene.{function} on {scene} returns",
                  lambda: reading(ctx, "", "papyrus_result", id=call), story.call_returned, 10, setup=True)
    return reply["value"]


class CrimeActions:
    def crime_command(ctx, instance, action, **values):
        if action in READS:
            return reading(ctx, instance, "crime", action=action, **values)
        return ctx.player_command(instance, {"cmd": "crime", "action": action, **values})

    def eyes(ctx, player="guest_player"):
        """The player's own stealth eye and the copy's, including what each eye shows."""
        eyes = {}
        for who, game in GAMES:
            with setup(f"[{who}] {player} stealth meter"):
                eyes[who] = crime.eye(ctx.crime_command(game, "stealth_meter", actor=ctx.resolve(player, who)))
        return eyes

    def party_bounty(ctx):
        """Each game's bounty rows: {"host": {faction: [violent, nonviolent]}, "guest": {...}}."""
        rows = {}
        for who, game in GAMES:
            with setup(f"[{who}] bounty"):
                rows[who] = crime.ledger(ctx.crime_command(game, "read"))
        return rows

    def report_crimes(ctx):
        """Turn crime reporting on in both games with Game.SetPlayerReportCrime."""
        for who, game in GAMES:
            before = ctx.crime_command(game, "read").get("reporting")
            if type(before) is not bool:
                raise Inconclusive(f"[{who}] unreadable crime reporting flag")
            log(f"[{who}] crime reporting was {before}")
            ctx.script_answer(game, "Game", "SetPlayerReportCrime", [True], player_action=True)
            until(ctx, f"[{who}] crime reporting is on", lambda: ctx.crime_command(game, "read").get("reporting"),
                  lambda value: equals(value, True, "reporting"), 5, setup=True)
        return {"reporting": True}

    def own(ctx, target, owner):
        """Make the NPC base or faction given by the hex form own the handle in both games."""
        for who, game in GAMES:
            ctx.crime_command(game, "set_owner", target=ctx.resolve(target, who), owner=int(owner, 16))
        return {"owner": owner}

    def witness(ctx, npc, of="guest_player"):
        """Read the host witness's last knowledge without requesting another detection pass."""
        return ctx.crime_command("", "knowledge", actor=ctx.resolve(npc, "host"), target=ctx.resolve(of, "host"))

    def witness_mood(ctx, npc):
        """The host NPC's anger, pending crime, faction flags, combat target and candidates."""
        actor = ctx.resolve(npc, "host")
        state = ctx.crime_command("", "actor_state", actor=actor)
        combat = reading(ctx, "", "combat_targets", actor=actor)
        with setup(f"{npc} mood"):
            candidates = [(field(c, "actor"), field(c, "flags"), field(c, "detection"))
                          for c in field(combat, "candidates", list)]
            return {**state, "combat_target": field(targets(ctx, actor), "combat_target"), "candidates": candidates}

    def crime_watch(ctx, npcs, seconds=10.0, every=0.25):
        """One row per change of a witness's alarm, package, target or last sight of each player."""
        start, last, rows, stole = played(), {}, [], False
        while played() - start < seconds:
            for npc in npcs:
                actor = ctx.resolve(npc, "host")
                state = ctx.crime_command("", "actor_state", actor=actor)
                with setup(f"{npc} watch"):
                    stole = field(state, "stole_today", bool)
                    row = {key: field(state, key, bool) for key in ("angry", "pending_crime", "party_criminal")}
                    row["package_type"] = field(state, "package_type")
                    row["target"] = field(targets(ctx, actor), "combat_target")
                    for who, _ in GAMES:
                        known = ctx.witness(npc, who + "_player")
                        # Knowledge without a detection state has no level (39763).
                        field(known, "known", bool)
                        row["sees_" + who] = "level" in known and field(known, "level") > 0
                if row != last.get(npc):
                    last[npc] = row
                    rows.append([round(played() - start, 2), npc, row])
            PACE.watch(ctx.games)
            time.sleep(every)
        return {"rows": rows, "stole_today": stole, "bounty": crime.total(ctx.party_bounty()["host"])}

    def set_warnings(ctx, warnings=0):
        """Set the host's theft warnings and check the immediate readback."""
        ctx.crime_command("", "set_warnings", warnings=warnings)
        return warning_count(ctx, warnings, staging=True)

    def expect_warnings(ctx, count, seconds=0.0):
        """Check now or allow time for a guest's theft to be judged."""
        return warning_count(ctx, count, seconds)

    def stand_by(ctx, npc, target, player, gap, bearings=(0, 45, 315, 90, 270, 135, 225, 180), aside_of=None):
        """Move the witness to the spot the player's rays checked. The copy can stand a little off it."""
        with setup("placing the witness"):
            if player == "client":
                def nearby():
                    places = dict(copy=ctx.place_of("", target), guest=ctx.place_of("client", 0x14))
                    return not crime.witness_position(places) and places

                places = ctx.wait_for("the host's copy of the guest reaches the guest", nearby, 10)
                sample(ctx, "guest placement for the witness", places)
                me = places["guest"]
            else:
                me = point(ctx.place_of(player, 0x14), "host")
            if aside_of is not None:
                at = point(ctx.place_of(player, aside_of), "theft target")
                ahead = math.degrees(math.atan2(at[0] - me[0], at[1] - me[1]))
                bearings = [round(ahead + turn) % 360 for turn in (90, 270, 135, 225, 180)]
            bearing = ctx.clear_way(player, list(bearings), gap)
        spot = [me[0] + gap * math.sin(math.radians(bearing)), me[1] + gap * math.cos(math.radians(bearing))]
        ctx.console_on("", f"{npc:X}.moveto {target:X}")
        ctx.console_on("", f"{npc:X}.setpos x {round(spot[0])}")
        ctx.console_on("", f"{npc:X}.setpos y {round(spot[1])}")
        return bearing

    def wait_seen(ctx, npc, of="guest_player", seconds=30.0, at_least=1):
        """Request detection (37764) until it reaches `at_least`, then return the witness's passive knowledge."""
        actor, target = ctx.resolve(npc, "host"), ctx.resolve(of, "host")
        until(ctx, f"{npc} sees {of}", lambda: ctx.crime_command("", "detection", actor=actor, target=target),
              lambda row: crime.detected(row, at_least=at_least), seconds, setup=True)
        return ctx.witness(npc, of)

    def hud_mark(ctx):
        """Both HUD counts before a theft."""
        with require_reading():
            return {who: story.integer(field(hud(ctx, game), "shown"), f"{who} HUD count") for who, game in GAMES}

    def hud_since(ctx, instance, mark):
        """New HUD lines in this game's history since the mark."""
        try:
            return crime.new_lines(hud(ctx, instance), mark)
        except Missing as error:
            raise Inconclusive(f"[{instance or 'host'}] {error}") from error

    def expect_bounty_message(ctx, mark, seconds=10.0):
        """The same new bounty message must appear on both HUDs after their respective marks."""
        lines = until(ctx, "the host shows a new bounty line", lambda: ctx.hud_since("", mark["host"]),
                      crime.hud_line, seconds)
        line, = crime.bounty_lines(lines)
        until(ctx, f"the guest shows '{line}'", lambda: ctx.hud_since("client", mark["guest"]),
              lambda rows: crime.hud_line(rows, line), seconds)
        return {"line": line}

    def expect_target(ctx, npc, player="guest_player", seconds=10.0):
        """The witness targets the player through combat or its package."""
        ctx.refresh_handles()
        actor, wanted = ctx.resolve(npc, "host"), ctx.resolve(player, "host")
        until(ctx, f"{npc} targets {player}", lambda: targets(ctx, actor),
              lambda row: crime.target(row, wanted, package=True), seconds)
        return {"target": wanted}

    def expect_enemy(ctx, npc, of="host_player", seconds=10.0):
        """Require both the native enemy reaction (37666) and hostility (37537)."""
        ctx.refresh_handles()
        actor, other = ctx.resolve(npc, "host"), ctx.resolve(of, "host")
        return until(ctx, f"{npc} is {of}'s enemy",
                     lambda: ctx.crime_command("", "reaction", actor=actor, target=other), crime.enemy, seconds)

    def stop_scene(ctx, scene):
        """Stop the scene once so it cannot replace the warning's package."""
        scene_call(ctx, scene, "Stop")
        until(ctx, f"scene {scene} stopped", lambda: scene_call(ctx, scene, "IsPlaying"),
              lambda playing: equals(playing, False, "scene playing"), 10, setup=True)
        return {"scene": scene, "playing": False}
