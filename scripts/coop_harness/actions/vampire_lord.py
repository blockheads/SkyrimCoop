"""The guest uses Dawnguard's powers on the clear floor of QASmoke. The host watches."""
import json
import subprocess
from contextlib import contextmanager

from . import arrival, native_pairs, native_save, pickup, population
from .magic import reading, script_frames, selected, status
from ..checks import magic as spells, visits
from ..checks.combat import expected
from ..checks.magic import GARMENT as GARMENT, GROUND, HOVER, LORD, OBSERVER, STAGE
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..common import HOME_CELL, SKYRIM_VERSION, WINDOWS
from ..utilities import log


# Stock Dawnguard.esm in slot 02. StartTracking equips this garment separately from the race skin.
CHANGE, REVERT = 0x0200283B, 0x0200CD5C
QUEST, LEVITATION = 0x020071D0, 0x02015FC8


def guest_copy(host, seat):
    # A race switch can replace the actor. Resolve the guest's current binding every time.
    subject = (1 << 32) | seat
    world = host.get("world")
    if not isinstance(world, dict):
        return None
    forms = [int(form) for form, row in world.items()
             if form != "20" and row.get("role") == "copy" and row.get("player") is True
             and (row.get("mod") or {}).get("session_id") == subject]
    return forms[0] if len(forms) == 1 else None


def body(game, form):
    row = (game.get("world") or {}).get(str(form)) or {}
    place = row.get("placement") or {}
    if type(place.get("has_3d")) is not bool or type(place.get("disabled")) is not bool:
        raise Inconclusive(f"{form:X} placement unavailable")
    return dict(form=form, race=(row.get("identity") or {}).get("race"), worn=row.get("equipment"),
                position=place.get("position"), cell=place.get("cell"), visible=place["has_3d"] and not place["disabled"])


def pose(game, form):
    # Use the active clone and drawn foot. isLevitating can also be set on a grounded model.
    graph = game.rpc({"cmd": "graph_machines", "actor": form, "name": "H2HBehavior"}) or {}
    skeleton = game.rpc({"cmd": "skeleton", "actor": form}) or {}
    if (graph.get("ok") is False or skeleton.get("ok") is False
            or not isinstance(graph.get("machines"), list) or not isinstance(skeleton.get("nodes"), list)):
        raise Inconclusive(f"{form:X} missing H2HBehavior or skeleton")
    try:
        states = {m["state"] for m in graph["machines"] if m["name"] == "H2HBehavior" and m["active"]}
        heights = {n["name"]: n["world"][2] for n in skeleton["nodes"] if n["drawn"]}
        return dict(states=sorted(states), foot=heights.get("NPC L Foot [Lft ]"), pelvis=heights.get("NPC Pelvis [Pelv]"))
    except (KeyError, IndexError, TypeError) as error:
        raise Inconclusive(f"{form:X} incomplete graph or skeleton: {error}") from error


class VampireLord:
    """The guest's change. The host's screen follows its copy."""

    def __init__(self, ctx, world, original):
        self.ctx, self.world, self.original = ctx, world, original
        self.folder = ctx.new_run_dir("vampire-lord")
        self.changed, self.first_hover, self.ground = False, None, None
        log(f"Vampire Lord evidence in {self.folder}. Compare the garment and foot clearance in the host views.")

    def guest_transforms(self):
        self.changed = True
        use_power(self.ctx, CHANGE)
        start_tracking(self.ctx)

    def guest_toggles_hover(self):
        self.ctx.tap("guest", "sneak")

    def guest_reverts(self):
        use_power(self.ctx, REVERT)
        self.changed = False

    def expect_human(self):
        self.observe("human")

    def expect_first_hover(self):
        self.first_hover = self.observe("first-hover", HOVER)

    def expect_standing(self):
        self.ground = self.observe("grounded", GROUND)
        # Both hovers use this same character's standing foot height on each game.
        check(self.ctx, "first hover cleared the floor on both games", self.first_hover,
              lambda rows: spells.vampire(rows, self.original, native_pairs.HALL, HOVER, self.ground))

    def expect_hovering(self):
        self.observe("hover", HOVER, self.ground)

    def observe(self, label, state=None, ground=None, *, setup=False):
        last = {}
        try:
            return until(self.ctx, f"{label} on the guest and its host copy", lambda: self.read(last, state),
                         lambda rows: spells.vampire(rows, self.original, native_pairs.HALL, state, ground), 30, setup=setup)
        finally:
            with cleanup(self.ctx):
                (self.folder / f"{label}.json").write_text(json.dumps(last, indent=2))
            with cleanup(self.ctx):
                if not WINDOWS and not self.ctx.shown(_game=self.ctx.host):
                    subprocess.run(["import", "-display", self.ctx.host.display, "-window", "root",
                                    str(self.folder / f"{label}-host.png")], check=True, timeout=10)

    def read(self, last, state):
        ctx, world = self.ctx, self.world
        last.clear()
        games = {who: status(ctx, who) for who in pickup.PLAYERS}
        last["worlds"] = {who: (game.get("session") or {}).get("world") for who, game in games.items()}
        if any(value and value != world for value in last["worlds"].values()):
            check(ctx, "Vampire Lord world changed", last["worlds"],
                  lambda worlds: [f"{who} world {v}, expected {world}" for who, v in worlds.items() if v and v != world])
        if native_save.shared_world(games) != world:
            raise Inconclusive(f"shared world {world} unavailable")
        for who, game in games.items():
            last[who] = dict(body(game, 0x14), **player_state(ctx, who))
        if form := guest_copy(games["host"], games["guest"]["player_id"]):
            last["copy"] = dict(body(games["host"], form), view=reading(ctx, "host", "camera", target=form).get("target"))
        for who, game in (("guest", ctx.guest), ("copy", ctx.host)):
            if state and last.get(who, {}).get("race") == LORD:
                try:
                    last[who].update(pose(game, last[who]["form"]))
                except Inconclusive as error:
                    last[who]["pose_gap"] = str(error)
        return dict(last)


def player_state(ctx, who):
    """Dawnguard's quest and its levitation mode, from that player's own game."""
    quest = reading(ctx, who, "quest", quest=QUEST)
    if type(quest.get("flags")) is not int or type(quest.get("current_stage")) is not int:
        raise Inconclusive(f"[{who}] missing Vampire Lord quest observation")
    return dict(stage=quest["current_stage"] if quest["flags"] & 1 else None,
                levitation=reading(ctx, who, "global", **{"global": LEVITATION}).get("value"))


def use_power(ctx, spell):
    ctx.console_on("guest", f"player.equipspell {spell:X} voice")
    selected(ctx, "guest", spell, f"[guest] power {spell:08X} selected", setup=spell == CHANGE)
    ctx.tap("guest", "shout")


def start_tracking(ctx):
    def read():
        stage = reading(ctx, "guest", "quest", quest=QUEST).get("current_stage")
        return dict(stage=stage, **script_frames(ctx.guest, "DLC1VampireTransformVisual"))

    until(ctx, "[guest] StartTracking and the transformation visual finish", read, spells.transformation, 30)


def prepare_stage(ctx):
    if SKYRIM_VERSION != "1.7.104.0":
        raise Inconclusive("guest-vampire-lord requires Steam 1.7.104")
    population.fresh(ctx, HOME_CELL)

    def grants(who):
        person = reading(ctx, who, "character")
        return dict(perks=person.get("perks"), spells=person.get("spells"))

    for who in pickup.PLAYERS:
        until(ctx, f"[{who}] Dawnguard startup", lambda: grants(who), visits.grants, 30, setup=True)
    pickup.connect(ctx)
    world = native_save.wait_world(ctx)
    arrival.healthy(ctx)
    people = {who: reading(ctx, who, "character") for who in pickup.PLAYERS}
    original = {who: person.get("race") for who, person in people.items()}
    check(ctx, "fresh characters without Vampire Lord powers",
          dict(races=original, spells=people["guest"].get("spells")),
          lambda row: spells.fresh(row, (CHANGE, REVERT)), setup=True)
    if ctx.camera("host").get("state") in (8, 9):
        ctx.key_on("host", "f")
    until(ctx, "[host] first-person view", lambda: ctx.camera("host").get("state"),
          lambda value: expected(value, 0, "camera state"), 5, setup=True)
    native_pairs.place(ctx, "host", "player", OBSERVER, 90)
    native_pairs.place(ctx, "guest", "player", STAGE, 270)
    ctx.console_on("host", "player.setangle x 0")
    return world, original


@contextmanager
def guest_with_vampire_powers(ctx):
    """Both players stand on the clear floor of QASmoke. The host looks at the guest, who knows Vampire Lord."""
    lord = VampireLord(ctx, *prepare_stage(ctx))
    lord.observe("before", setup=True)
    try:
        ctx.console_on("guest", f"player.addspell {CHANGE:X}")
        yield lord
    finally:
        with cleanup(ctx):
            if lord.changed:
                lord.guest_reverts()
                lord.expect_human()
        with cleanup(ctx):
            ctx.console_on("guest", f"player.removespell {CHANGE:X}")
