"""A fight must respond to both players, regardless of who hosts or lands the first hit."""
import json

from ..actions.combat import measured, npc_health
from ..actions.magic import frame, reading, status
from ..checks.combat import expected, frames
from ..common import ROOT, FIREBOLT, SPELL_GAP, WOLF
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from ..objects import GodMode


def late_damage(ctx, first="", hide_host=False):
    second = "" if first else "client"
    records = []
    npc = None
    label = "host-first" if not first else "guest-first-hidden-host" if hide_host else "guest-first"
    try:
        with GodMode(ctx):
            if hide_host:
                ctx.console_on("", "player.setav invisibility 1")
            npc, _, copy = ctx.spawn_host_npc(WOLF, restrained=True)
            stage(ctx, npc, copy)
            guest = ctx.client_on_host()
            targets = {"": 0x14, "client": guest}
            victims = {"": npc, "client": copy}

            def record(step):
                row = fight(ctx, npc, copy, guest)
                records.append(dict(step=step, **row))
                sample(ctx, step, {k: row[k] for k in ("health", "target", "guest_target")})
                return row

            before = measured(record("ready")["health"], "wolf health before first hit")
            firebolt(ctx, npc, first, victims[first], before, "first hit")
            record("first hit")
            target(ctx, npc, targets[first], f"the enemy targets the first attacker ({first or 'host'})", 5)
            if hide_host:
                ctx.console_on("", "player.setav invisibility 0")
            for hit in range(1, 5):
                firebolt(ctx, npc, second, victims[second], npc_health(ctx, npc), f"later hit {hit}")
                record(f"later hit {hit}")
            switch_target(ctx, npc, copy, second, targets[second])
            record("finished")
    finally:
        with cleanup(ctx):
            folder = ROOT / "build/aggro-evidence"
            folder.mkdir(parents=True, exist_ok=True)
            (folder / f"{label}.json").write_text(json.dumps(records, indent=2))
        if npc is not None:
            with cleanup(ctx):
                ctx.remove_host_npc(npc)
        if hide_host:
            with cleanup(ctx):
                ctx.console_on("", "player.setav invisibility 0")


def firebolt(ctx, npc, caster, victim, health, label):
    ctx.cast_spell(caster, victim, FIREBOLT)
    ctx.hit_lands(npc, health, f"{caster or 'host'}'s {label}", 4)


def switch_target(ctx, npc, copy, second, wanted):
    target(ctx, npc, wanted, f"the enemy responds to {second or 'host'} dealing the greater damage", 8)
    until(ctx, "the guest sees the enemy's new target too", lambda: guest_target(ctx, copy, second),
          lambda row: expected(row["actual"], row["wanted"], "guest target"), 5)
    holds_target(ctx, npc, wanted)


def stage(ctx, npc, copy):
    for command in ("setav health 5000", "setav healrate 0", "setav aggression 0", "setav confidence 4", "setav speedmult 30"):
        ctx.console_on("", f"{npc:X}.{command}")
    for game, actor, bearing in (("", npc, 90), ("client", copy, 270)):
        ctx.give_spell(game, FIREBOLT)
        ctx.draw(game)
        ctx.place_before(game, actor, SPELL_GAP, bearing=bearing)
    ctx.console_on("", f"{npc:X}.stopcombat")
    ctx.console_on("", f"{npc:X}.setrestrained 0")


def fight(ctx, npc, copy, guest):
    # Preserve the detailed archive separately from the per-step readings.
    host, shown = status(ctx, ""), status(ctx, "client")
    world = host.get("world") or {}
    wolf = world.get(str(npc)) or {}
    mirror = (shown.get("world") or {}).get(str(copy)) or {}
    return dict(health=(wolf.get("values") or {}).get("health"), target=(wolf.get("ai") or {}).get("combat_target"),
                native_combat=reading(ctx, "", "combat_targets", actor=npc),
                guest_combat=reading(ctx, "client", "combat_targets", actor=copy),
                guest_target=(mirror.get("ai_state") or {}).get("combat_target"), host_npc=wolf,
                host_player=world.get("20"), guest_on_host=world.get(str(guest)))


def target(ctx, npc, wanted, label, seconds):
    until(ctx, label, lambda: (ctx.host_world(npc).get("ai") or {}).get("combat_target"),
          lambda actual: expected(actual, wanted, "host target"), seconds)


def guest_target(ctx, copy, second):
    world = status(ctx, "client").get("world") or {}
    wolf = world.get(str(copy)) or {}
    wanted = 0x14 if second else next((int(k) for k, v in world.items() if k != "20" and v.get("player")), None)
    if not wanted:
        raise Inconclusive("host copy unavailable on guest")
    return dict(actual=(wolf.get("ai_state") or {}).get("combat_target"), wanted=wanted)


def holds_target(ctx, npc, wanted):
    start = frame(ctx, "")

    def read():
        host = status(ctx, "")
        wolf = (host.get("world") or {}).get(str(npc)) or {}
        row = dict(target=(wolf.get("ai") or {}).get("combat_target"), frame=(host.get("frames") or {}).get("frames"))
        if row["target"] is not None and row["target"] != wanted:
            check(ctx, "the enemy flipped away from the higher-damage player", row,
                  lambda state: expected(state["target"], wanted, "host target"))
        return row

    until(ctx, "the new target survives native reevaluation for 300 frames",
          read, lambda row: expected(row["target"], wanted, "host target") + frames(row["frame"], start, 300), 15)
