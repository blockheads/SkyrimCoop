"""Native NPC copy identity, fortified pools and equipment."""
import json

from ..utilities import log
from ..common import HOME_CELL
from ..comparisons import is_close
from ..errors import TestFailure

MAGICKA = 25  # ActorValue kMagicka (ActorPools.h)


def compare_choice(ctx, npc, copy):
    ctx.wait_for("both leveled NPCs finish loading their bodies", lambda: all(
        ctx.actor_state(game, actor).get("mod", {}).get("fade_state") == 0
        for game, actor in (("", npc), ("client", copy))), 10)
    states = {game or "host": {
        "identity": ctx.actor_state(game, actor).get("identity", {}),
        "templates": ctx.player_command(game, {"cmd": "npc_templates", "actor": actor}),
        "recorded_name": ctx.player_command(game, {"cmd": "form_save", "form": actor, "base": True}),
        "forced_name": ctx.player_command(game, {"cmd": "form_save", "form": actor, "base": True, "flags": 32}),
    } for game, actor in (("", npc), ("client", copy))}
    log("leveled NPC choices: " + json.dumps(states, sort_keys=True))
    owner, duplicate = (states[game]["identity"] for game in ("host", "client"))
    if owner.get("name") != duplicate.get("name"):
        raise ctx.failure(f"leveled NPC {npc:X} name: host {owner.get('name')!r}, copy {duplicate.get('name')!r}; "
                          + json.dumps(states, sort_keys=True))
    # Its stats live on the resolved base: a guard's level 1000 (PC level mult 1.0), the face record's 1.
    if owner.get("level") != duplicate.get("level"):
        raise ctx.failure(f"leveled NPC {npc:X} level: host {owner.get('level')}, copy {duplicate.get('level')}; "
                          + json.dumps(states, sort_keys=True))


def placed_choice(ctx):
    """The guard's persistent reference keeps the host's choice when it reaches the party."""
    npc = 0xD8C56
    # Its reference is in the plains' loaded cell; it must be loaded before staging it in QASmoke.
    ctx.both_go("Whiterun plains", "cow Tamriel 0 -4")
    ctx.wait_for("the placed guard reference loads", lambda: ctx.actor_state("", npc).get("identity"), 10)
    ctx.both_go(HOME_CELL)
    original = ctx.actor_place("", npc)
    ctx.console_on("", f"{npc:X}.enable")
    try:
        copy = ctx.stage_host_npc(npc)
        compare_choice(ctx, npc, copy)
    finally:
        ctx.release_host_npc(npc)
        if original["disabled"]:
            ctx.console_on("", f"{npc:X}.disable")


def fortified_pools(ctx):
    """Onmund's enchanted outfit fortifies his magicka on his owner; his copy's permanent and temporary magicka are the
    owner's (the copy's own outfit enchantment does not stack on them)."""
    npc, _, copy = ctx.spawn_host_npc("0001C194", restrained=True)
    try:
        ctx.wait_for("Onmund and his copy finish loading", lambda: all(
            ctx.actor_state(game, actor).get("mod", {}).get("fade_state") == 0
            for game, actor in (("", npc), ("client", copy))), 10)
        def magicka(game, actor):
            pools = ctx.player_command(game, {"cmd": "actor_pools", "actor": actor}).get("pools") or []
            return next((p for p in pools if p.get("index") == MAGICKA), {})

        def apart():
            owner, mine = magicka("", npc), magicka("client", copy)
            return [f"{field}: owner {owner.get(field)}, copy {mine.get(field)}" for field in ("permanent", "temporary")
                    if owner.get(field) is None or not is_close(owner.get(field), mine.get(field), 0.5)]
        ctx.wait_for("[host] Onmund's outfit fortifies his magicka (a temporary modifier)",
                     lambda: (magicka("", npc).get("temporary") or 0) > 0.5, 10)
        try:
            ctx.wait_for("the copy's permanent and temporary magicka are its owner's (its own outfit's adds nothing)",
                         lambda: not apart(), 5)
        except TestFailure:
            raise ctx.failure("Onmund's copy's magicka is not its owner's: " + "; ".join(apart()))
        log("Onmund's magicka: " + json.dumps({"host": magicka("", npc), "client": magicka("client", copy)}, sort_keys=True))
        if problems := ctx.check_desync():
            raise ctx.failure("Onmund's enchanted outfit: " + " | ".join(problems))
    finally:
        ctx.remove_host_npc(npc)


