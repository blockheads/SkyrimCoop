"""Native NPC copy identity, fortified pools and equipment."""
import json

from ..actions.actors import bodies_loaded
from ..checks import Missing, actors
from ..common import HOME_CELL
from ..errors import cleanup
from ..evidence import check, until
from ..utilities import log

MAGICKA = 25  # ActorValue kMagicka (ActorPools.h)


def placed_choice(ctx):
    """The placed guard keeps the host's resolved name and level."""
    npc = 0xD8C56
    ctx.both_go("Whiterun plains", "cow Tamriel 0 -4")
    until(ctx, "the placed guard reference loads", lambda: ctx.actor_state("", npc).get("identity"),
          actors.has_identity, 10, setup=True)
    ctx.both_go(HOME_CELL)
    original = check(ctx, "guard's original placement", ctx.actor_place("", npc), actors.original_placement, setup=True)
    ctx.console_on("", f"{npc:X}.enable")
    try:
        copy = ctx.stage_host_npc(npc)
        compare_choice(ctx, npc, copy)
    finally:
        with cleanup(ctx):
            ctx.release_host_npc(npc)
        if original["disabled"]:
            with cleanup(ctx):
                ctx.console_on("", f"{npc:X}.disable")


def compare_choice(ctx, npc, copy):
    bodies_loaded(ctx, npc, copy, "both leveled NPCs finish loading their bodies")
    states = {"guest" if game else "host": {
        "identity": ctx.actor_state(game, actor).get("identity"),
        "templates": ctx.player_command(game, {"cmd": "npc_templates", "actor": actor}),
        "recorded_name": ctx.player_command(game, {"cmd": "form_save", "form": actor, "base": True}),
        "forced_name": ctx.player_command(game, {"cmd": "form_save", "form": actor, "base": True, "flags": 32}),
    } for game, actor in (("", npc), ("client", copy))}
    log("leveled NPC choices: " + json.dumps(states, sort_keys=True))
    # The resolved base can have level 1000 (PC multiplier 1.0) while the face record has 1.
    check(ctx, f"leveled NPC {npc:X}", {who: row["identity"] for who, row in states.items()}, actors.identity)


def fortified_pools(ctx):
    """Onmund's copy must not stack its own outfit enchantment on the owner's magicka."""
    npc, _, copy = ctx.spawn_host_npc("0001C194", restrained=True)
    try:
        bodies_loaded(ctx, npc, copy, "Onmund and his copy finish loading")
        until(ctx, "[host] Onmund's outfit fortifies his magicka", lambda: magicka(ctx, "", npc),
              actors.fortified, 10, setup=True)
        pools = until(ctx, "the copy's permanent and temporary magicka match Onmund's",
                      lambda: dict(host=magicka(ctx, "", npc), guest=magicka(ctx, "client", copy)), actors.magicka, 5)
        log("Onmund's magicka: " + json.dumps(pools, sort_keys=True))
        if problems := ctx.check_desync():
            raise ctx.failure("Onmund's enchanted outfit: " + " | ".join(problems))
    finally:
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def magicka(ctx, game, actor):
    reply = ctx.game(game).rpc({"cmd": "actor_pools", "actor": actor}) or {}
    pools = reply.get("pools")
    if not reply.get("ok") or not isinstance(pools, list):
        raise Missing(f"[{game or 'host'}] no actor pools for {actor:X}")
    found = [pool for pool in pools if isinstance(pool, dict) and pool.get("index") == MAGICKA]
    if len(found) != 1:
        raise Missing(f"[{game or 'host'}] expected one magicka reading, got {len(found)}")
    return found[0]
