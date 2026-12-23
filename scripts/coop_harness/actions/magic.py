"""Power selection, native spell events and effects on the two games."""
from .physics import pressing
from ..checks import magic as spells
from ..checks.combat import expected, frames
from ..checks.dialogue import after_frames
from ..common import COMPANIONS_HOUSEKEEPING, STORM_CALL_BOLT, WEREWOLF_BEAST_RACE
from ..errors import Inconclusive
from ..evidence import check, until


def reading(ctx, game, cmd, **args):
    """Read-only RPCs can lack an actor during a race change or cell load."""
    reply = ctx.game(game).rpc({"cmd": cmd, **args})
    if not isinstance(reply, dict) or reply.get("ok") is not True:
        reason = reply.get("error") if isinstance(reply, dict) else "no reply"
        raise Inconclusive(f"[{game or 'host'}] {cmd}: {reason}")
    return reply


def status(ctx, game):
    row = ctx.game(game).read_status(live=True)
    if not isinstance(row, dict):
        raise Inconclusive(f"[{game or 'host'}] missing live status")
    return row


def frame(ctx, game):
    value = (status(ctx, game).get("frames") or {}).get("frames")
    if type(value) is not int:
        raise Inconclusive(f"[{game or 'host'}] missing frame")
    return value


def wait_frames(ctx, game, description, count, seconds):
    """More than `count` of that game's frames go by. A lost reply is read again."""
    start = frame(ctx, game)
    until(ctx, description, lambda: frame(ctx, game), lambda now: after_frames(now, start, count), seconds)


def selected(ctx, game, power, label, *, setup=True):
    return until(ctx, label, lambda: ctx.local_player(game).get("selected_power"),
                 lambda actual: expected(actual, power, "selected power"), 5, setup=setup)


def event(ctx, game, since, label, kind, **fields):
    return until(ctx, label, lambda: events_of(ctx, game, since, kind),
                 lambda events: spells.event_problems(events, kind, fields), 5)


def events_of(ctx, game, since, kind):
    return [e for e in ctx.engine_events(game, since, strict=True)[0] if e["kind"] == kind]


def script_frames(game, prefix):
    reply = game.rpc({"cmd": "script_stacks"}) or {}
    if reply.get("ok") is not True or not isinstance(reply.get("stacks"), list):
        raise Inconclusive("missing VM stacks")
    matching = []
    for stack in reply["stacks"]:
        if not isinstance(stack, dict) or not isinstance(stack.get("frames"), list):
            raise Inconclusive("missing VM stack frames")
        for name in stack["frames"]:
            if not isinstance(name, str):
                raise Inconclusive("invalid VM frame")
            if name.lower().startswith(prefix.lower() + "."):
                matching.append(name)
    return dict(truncated=reply.get("truncated"), frames=matching)


def three_words(ctx, game, spell, description):
    since = ctx.engine_events(game)[1]
    start = frame(ctx, game)
    with pressing(ctx, game, "shout"):
        until(ctx, "the shout button is held through a full three-word charge",
              lambda: frame(ctx, game), lambda now: frames(now, start, 120), 5)
    event(ctx, game, since, description, "spell_cast", caster=0x14, spell=spell)


def counters(ctx, game):
    rows = reading(ctx, game, "counters", reset=False).get("counters")
    if not isinstance(rows, dict) or type((rows.get("session pump us") or {}).get("count")) is not int:
        raise Inconclusive(f"[{game or 'host'}] missing between-frame pump observations")
    return rows


def lightning(ctx):
    counts = {}
    for game in ("", "client"):
        rows = counters(ctx, game)
        for suffix, name in (("", "own"), (" relaunched", "relaunched")):
            key = f"projectile {STORM_CALL_BOLT:X}{suffix}"
            count = (rows.get(key) or {}).get("count")
            if type(count) is not int:
                raise Inconclusive(f"[{game or 'host'}] missing {key} count")
            counts[f"{game or 'host'} {name}"] = count
    return counts


class MagicActions:
    def script_var(ctx, instance, form, script, name, value=None):
        """Read a script variable or auto property, setting it first when a value is given."""
        request = {"cmd": "script_var", "object": form, "script": script, "var": name}
        if value is not None:
            request["value"] = value
        response = ctx.player_command(instance, request)
        if "value" not in response:
            raise Inconclusive(f"[{instance or 'host'}] missing {script}.{name}")
        return response["value"]

    def prepare_beast_form(ctx, instance):
        # QA characters bypass the Companions' original-race setup.
        race = check(ctx, "original human race", ctx.race_of(instance, 0x14),
                     lambda value: spells.race(value, WEREWOLF_BEAST_RACE, changed=True), setup=True)
        ctx.script_var(instance, COMPANIONS_HOUSEKEEPING, "CompanionsHousekeepingScript",
                       "PlayerOriginalRace", {"form": race})
        ctx.script_var(instance, COMPANIONS_HOUSEKEEPING, "CompanionsHousekeepingScript", "PlayerIsWerewolfVirgin", 0)
        return race
