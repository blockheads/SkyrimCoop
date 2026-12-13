"""The guest uses Dawnguard's powers on the clear floor of QASmoke. The host watches."""
import json
import math
import subprocess

from . import arrival, native_pairs, native_save, pickup, population
from ..common import HOME_CELL, SKYRIM_VERSION, WINDOWS
from ..utilities import log


# Stock Dawnguard.esm in slot 02. StartTracking equips this garment separately from the race skin.
CHANGE, REVERT = 0x0200283B, 0x0200CD5C
LORD, GARMENT = 0x0200283A, 0x02011A84
QUEST, LEVITATION = 0x020071D0, 0x02015FC8
OBSERVER, STAGE = (400, 2048, 6978), (700, 2048, 6978)
GROUND, HOVER = "Ground_State_Cam", "LevitationBase_State"


def guest_copy(host, seat):
    # A race switch can replace the actor. Resolve the guest's current binding every time.
    subject = (1 << 32) | seat
    forms = [int(form) for form, row in host["world"].items()
             if form != "20" and row["role"] == "copy" and row["player"] and row["mod"]["session_id"] == subject]
    return forms[0] if len(forms) == 1 else None


def body(game, form):
    row = game["world"][str(form)]
    place = row["placement"]
    return dict(form=form, race=row["identity"]["race"], worn=row["equipment"],
                position=place["position"], cell=place["cell"], visible=place["has_3d"] and not place["disabled"])


def visual_finished(game):
    # The visual can still run its delayed SetRace fallback after the animation event.
    # Only a complete stack table can establish that the wait has ended.
    reply = game.rpc({"cmd": "script_stacks"}) or {}
    return (reply.get("ok") and not reply["truncated"]
            and not any(frame.lower().startswith("dlc1vampiretransformvisual.")
                        for stack in reply["stacks"] for frame in stack["frames"]))


def pose(game, form):
    # VampireLord.hkx drives this machine through Levitate_Start. isLevitating alone can
    # be set even on a grounded model. Read the active clone and the actual drawn foot.
    graph = game.rpc({"cmd": "graph_machines", "actor": form, "name": "H2HBehavior"}) or {}
    skeleton = game.rpc({"cmd": "skeleton", "actor": form}) or {}
    states = {m["state"] for m in graph.get("machines", []) if m["name"] == "H2HBehavior" and m["active"]}
    heights = {node["name"]: node["world"][2] for node in skeleton.get("nodes", []) if node["drawn"]}
    return dict(states=sorted(states), foot=heights.get("NPC L Foot [Lft ]"), pelvis=heights.get("NPC Pelvis [Pelv]"))


def matches(rows, original, state=None, ground=None):
    if "copy" not in rows or not rows["copy"]["view"].get("on_screen"):
        return False
    if rows["host"]["stage"] is not None or rows["host"]["levitation"] != 0:
        return False
    if (rows["guest"]["stage"] != (10 if state else None)
            or rows["guest"]["levitation"] != {None: 0, GROUND: 1, HOVER: 2}[state]):
        return False
    for who in ("host", "guest", "copy"):
        actor = rows[who]
        lord = who != "host" and state is not None
        race = LORD if lord else original["host" if who == "host" else "guest"]
        spot = OBSERVER if who == "host" else STAGE
        if (not actor["visible"] or actor["cell"] != native_pairs.HALL or math.dist(actor["position"][:2], spot[:2]) > 24
                or actor["race"] != race or (GARMENT in actor["worn"]) != lord):
            return False
        if not lord:
            continue
        if actor.get("states") != [state] or actor.get("foot") is None:
            return False
        if state == HOVER:
            # Compare the same foot relative to each actor, allowing one unit for idle movement.
            before = ground[who]
            lift = (actor["foot"] - actor["position"][2]) - (before["foot"] - before["position"][2])
            if lift <= 1:
                return False
    return True


def observe(ctx, folder, label, world, original, state=None, ground=None):
    last = {}

    def sample():
        games = {who: ctx.player_command(who, {"cmd": "status"}) for who in pickup.PLAYERS}
        last.clear()
        if native_save.shared_world(games) != world:
            last["sessions"] = {who: game["session"] for who, game in games.items()}
            return False
        for who, game in games.items():
            actor = last[who] = body(game, 0x14)
            quest = ctx.player_command(who, {"cmd": "quest", "quest": QUEST})
            actor["stage"] = quest["current_stage"] if quest["flags"] & 1 else None
            actor["levitation"] = ctx.global_value(who, LEVITATION)
        form = guest_copy(games["host"], games["guest"]["player_id"])
        if form:
            last["copy"] = body(games["host"], form)
            camera = ctx.host.rpc({"cmd": "camera", "target": form}) or {}
            last["copy"]["view"] = camera.get("target", {})
            if state:
                for who, game in (("guest", ctx.guest), ("copy", ctx.host)):
                    if last[who]["race"] == LORD:
                        last[who].update(pose(game, last[who]["form"]))
        return matches(last, original, state, ground)

    try:
        ctx.wait_for(f"{label} on the guest and its host copy", sample, 30, explain=lambda: str(last))
    finally:
        (folder / f"{label}.json").write_text(json.dumps(last, indent=2))
        if not WINDOWS and not ctx.shown(_game=ctx.host):
            subprocess.run(["import", "-display", ctx.host.display, "-window", "root",
                            str(folder / f"{label}-host.png")], check=True, timeout=10)
    return last


def use_power(ctx, spell):
    ctx.console_on("guest", f"player.equipspell {spell:X} voice")
    ctx.wait_for(f"[guest] power {spell:08X} selected",
                 lambda: ctx.local_player("guest").get("selected_power") == spell, 5)
    ctx.tap("guest", "shout")


def run(ctx):
    """Start two fresh QASmoke games. The guest transforms, hovers and reverts while the host watches."""
    if SKYRIM_VERSION != "1.7.104.0":
        raise ctx.failure("guest-vampire-lord requires Steam 1.7.104")
    population.fresh(ctx, HOME_CELL)
    for who in pickup.PLAYERS:
        ctx.wait_for(f"[{who}] Dawnguard startup",
                     lambda who=who: arrival.initialized(ctx.player_command(who, {"cmd": "character"})), 30)
    pickup.connect(ctx)
    world = native_save.wait_world(ctx)
    arrival.healthy(ctx)
    people = {who: ctx.player_command(who, {"cmd": "character"}) for who in pickup.PLAYERS}
    original = {who: person["race"] for who, person in people.items()}
    if LORD in original.values() or {CHANGE, REVERT}.intersection(people["guest"]["spells"]):
        raise ctx.failure("expected fresh characters without Vampire Lord powers")
    if ctx.camera("host")["state"] in (8, 9):
        ctx.key_on("host", "f")
    ctx.wait_for("[host] first-person view", lambda: ctx.camera("host")["state"] == 0, 5)
    native_pairs.place(ctx, "host", "player", OBSERVER, 90)
    native_pairs.place(ctx, "guest", "player", STAGE, 270)
    ctx.console_on("host", "player.setangle x 0")
    folder = ctx.new_run_dir("vampire-lord")
    log(f"Vampire Lord evidence in {folder}. Compare the garment and foot clearance in the host views.")
    observe(ctx, folder, "before", world, original)

    ctx.console_on("guest", f"player.addspell {CHANGE:X}")
    try:
        use_power(ctx, CHANGE)
        ctx.wait_for("[guest] StartTracking and the transformation visual finish",
                     lambda: ctx.quest_stage("guest", QUEST) == 10 and visual_finished(ctx.guest), 30,
                     explain=lambda: f"guest stage {ctx.quest_stage('guest', QUEST)}, "
                                     f"races {[ctx.race_of(who, 0x14) for who in pickup.PLAYERS]}")
        try:
            ground = observe(ctx, folder, "grounded", world, original, GROUND)
            ctx.tap("guest", "sneak")
            observe(ctx, folder, "hover", world, original, HOVER, ground)
        finally:
            # Revert Form must have been granted by StartTracking.
            use_power(ctx, REVERT)
            observe(ctx, folder, "human", world, original)
    finally:
        ctx.console_on("guest", f"player.removespell {CHANGE:X}")
