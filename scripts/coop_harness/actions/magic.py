"""Power selection, native spell events and effects on the two games."""
from ..checks import magic as spells
from ..checks.combat import expected, frames
from ..common import COMPANIONS_HOUSEKEEPING, STORM_CALL_BOLT, WEREWOLF_BEAST_RACE
from ..errors import Inconclusive, cleanup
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


def selected(ctx, game, power, label, *, setup=True):
    return until(ctx, label, lambda: ctx.local_player(game).get("selected_power"),
                 lambda actual: expected(actual, power, "selected power"), 5, setup=setup)


def event_mark(ctx, game):
    mark = reading(ctx, game, "engine_events", since=0).get("next")
    if type(mark) is not int:
        raise Inconclusive(f"[{game or 'host'}] missing engine event cursor")
    return mark


def events_since(ctx, game, since, kind, *fields):
    reply = reading(ctx, game, "engine_events", since=since)
    events = reply.get("events")
    if not isinstance(events, list) or any(not isinstance(e, dict) or not e.get("kind") for e in events):
        raise Inconclusive("invalid engine event history")
    return dict(since=since, next=reply.get("next"), truncated=reply.get("truncated"),
                events=[{k: e.get(k) for k in ("seq", "kind", *fields)} for e in events if e["kind"] == kind])


def event(ctx, game, since, label, kind, **fields):
    return until(ctx, label, lambda: events_since(ctx, game, since, kind, *fields),
                 lambda row: spells.event_problems(row, kind, fields), 5)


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
    since = event_mark(ctx, game)
    start = frame(ctx, game)
    ctx.press(game, "shout")
    try:
        until(ctx, "the shout button is held through a full three-word charge",
              lambda: frame(ctx, game), lambda now: frames(now, start, 120), 5)
    finally:
        with cleanup(ctx):
            ctx.release(game, "shout")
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

    def copy_race_on_host(ctx):
        """The copy may be recreated. Resolve it and read its race in one observation."""
        row = status(ctx, "")
        copy = ctx.other_player(row.get("actors") or {})
        return ((row.get("world") or {}).get(str(copy), {}).get("identity") or {}).get("race")

    def prepare_beast_form(ctx, instance):
        # QA characters bypass the Companions' original-race setup.
        race = check(ctx, "original human race", ctx.race_of(instance, 0x14),
                     lambda value: spells.race(value, WEREWOLF_BEAST_RACE, changed=True), setup=True)
        ctx.script_var(instance, COMPANIONS_HOUSEKEEPING, "CompanionsHousekeepingScript",
                       "PlayerOriginalRace", {"form": race})
        ctx.script_var(instance, COMPANIONS_HOUSEKEEPING, "CompanionsHousekeepingScript", "PlayerIsWerewolfVirgin", 0)
        return race

    def storm_call(ctx, instance="", bolts=3):
        """After the storm stops, each game must have replayed every bolt launched on the other."""
        words, shout, spell = (0x6029A, 0x6029B, 0x6029C), 0x7097D, 0x1860D
        for word in words:
            ctx.console_on(instance, f"player.teachword {word:X}")
            ctx.console_on(instance, f"player.unlockword {word:X}")
        ctx.console_on(instance, f"player.addshout {shout:X}")
        ctx.console_on(instance, f"player.equipshout {shout:X}")
        ctx.console_on(instance, "player.setav shoutrecoverymult 0")
        selected(ctx, instance, shout, "Storm Call is equipped")
        before = lightning(ctx)

        def since():
            return {key: count - before[key] for key, count in lightning(ctx).items()}

        try:
            three_words(ctx, instance, spell, "the three-word Storm Call is cast")
            strikes = until(ctx, f"[{instance or 'host'}] the storm strikes {bolts} times",
                            since, lambda row: spells.bolts(row, instance, bolts), 30)
        finally:
            for game in ("", "client"):
                with cleanup(ctx):
                    ctx.console_on(game, "set MAGProjectileStormVar to 0")
        return until(ctx, f"each game shows every bolt once (at stop {strikes})", since,
                     lambda row: spells.bolts(row, instance, bolts, stopped=True), 8)
