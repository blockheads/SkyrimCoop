"""The playtest's Ivarstead theft, guard choice and travel, through native player input."""
import contextlib
import json
import subprocess
import time
import uuid

from ..actions import dialogue
from ..actions.crime import setup
from ..actions.expectations import GAMES
from ..actions.inventory import count_now
from ..actions.magic import status
from ..actions.physics import place_before
from ..checks import actors, arrest, crime as rules, dialogue as talk
from ..checks.inventory import equals, ready
from ..common import TEST_HOME, WINDOWS
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..utilities import log
from . import crime, dialogue_mouse as mouse

INN = 0x13A5C
RIFT = 0x2816B
GOLD = 0x9E63D
THEFTS = [(GOLD, 0xF), (0x9E63A, 0xF), (0x9E5C2, 0x65C97), (0x9E572, 0x65C9D)]
GUARD = 0x2123C
FINE = 0x267DB
JAIL = 0x267DD
LIST = '_root.DialogueMenu_mc.TopicList.'


def ivarstead(ctx, outcome="fine", rapid=False):
    """Take the reported objects until arrested, then click fine or jail and follow the host."""
    with checkpoint(ctx, outcome, rapid) as folder:
        guest, copy = stage_guard(ctx)
        steal_until_arrest(ctx, folder, guest)
        amount = crime.wait_charge(ctx, "the theft adds a Rift bounty", RIFT)
        crime.guard_dialogue(ctx, GUARD, copy, "for the Ivarstead arrest")
        purse = ctx.player_golds()
        pick_mouse(ctx, FINE if outcome == "fine" else JAIL, folder, rapid)
        destination = crime.follow_host(ctx, INN, combined=True)
        state = ctx.crime_command("", "jail_state")
        capture(ctx, folder, "arrived", destination=destination, sentence=state,
                bounty_before=amount, gold_before=purse, gold_after=ctx.player_golds())
        check(ctx, f"the {outcome} route out of Ivarstead", dict(destination=destination, state=state),
              lambda row: arrest.route(row, outcome, RIFT, cell=0x42245 if outcome == "fine" else None))
        if outcome == "fine":
            crime.shared(ctx, RIFT, (0, 0))
        frames = frame_counts(ctx)
        until(ctx, "both games keep drawing frames after arrest travel", lambda: frame_counts(ctx),
              lambda row: arrest.drawing(row, frames), 10)


def stage_guard(ctx):
    with setup("entering the reported inn"):
        ctx.both_go("IvarsteadVilemyrInn")
        check(ctx, "the party entered the reported inn", ctx.player_cell(""),
              lambda cell: equals(cell, INN, "inn cell"), setup=True)
    crime.restore(ctx, {})
    ctx.set_party_gold(max(ctx.party_gold(), 100))
    ctx.console_on("", "player.setav invisibility 1")
    place_before(ctx, "client", GOLD, 90)
    guest = crime.guest_body(ctx)
    ctx.console_on("", f"{GUARD:X}.enable")
    ctx.console_on("", f"{GUARD:X}.moveto {guest:X}")
    sid = until(ctx, "the Ivarstead guard is synchronized", lambda: ctx.host_npc_state(GUARD).get("session_id"),
                actors.assigned, 10, setup=True)
    with setup("the guest's copy of the Ivarstead guard"):
        copy = ctx.copy_of("client", sid)
    watch_guest(ctx, guest, GOLD, "the Rift guard sees the guest stealing")
    return guest, copy


def watch_guest(ctx, guest, ref, description):
    ctx.stand_by(GUARD, guest, "client", 100, aside_of=ref)
    crime.face_guest(ctx, GUARD)
    crime.detection(ctx, description, GUARD, guest)


def steal_until_arrest(ctx, folder, guest):
    for ref, item in THEFTS:
        with setup("checking for an arrest before the next theft"):
            if not talk.talking(ctx.dialogue(""), GUARD):
                break
        place_before(ctx, "client", ref, 90)
        watch_guest(ctx, guest, ref, f"the guard sees the guest at {ref:X}")
        count = count_now(ctx, "client", 0x14, item)
        ctx.activate_on("client", ref)
        until(ctx, f"the guest picks up {ref:X}", lambda: ctx.item_count("client", 0x14, item),
              lambda n: rules.at_least(n, count + 1, f"guest item {item:X}"), 10)
        capture(ctx, folder, f"after-theft-{ref:X}",
                guard=ctx.crime_command("", "reaction", actor=GUARD, target=guest))


def pick_mouse(ctx, topic, folder, rapid=False):
    state = dialogue.ready(ctx, "client", description="the guard menu accepts mouse input")
    check(ctx, f"the guard lists {topic:X}", state, lambda row: talk.offered(row, topic))
    options = state["options"]
    target = next(i for i, option in enumerate(options) if option["topic"] == topic)
    with setup("calibrating the guard's dialogue list"):
        scale = mouse.calibrate(ctx, "client")
    sequence = [2, 0, 1, target] if rapid else [target]
    hovered = [mouse.hover(ctx, "client", index, scale, settle=not rapid) for index in sequence]
    selected = until(ctx, "the final hovered guard choice is selected", lambda: ctx.dialogue("client"),
                     lambda row: equals(talk.cursor(row), target, "highlighted index"), 5)
    text = ctx.menu_var("client", "Dialogue Menu", LIST + "selectedEntry.text")
    choice = dict(requested=options[target], selected=selected, rendered_text=text)
    capture(ctx, folder, "before-click", **choice, mouse_scale=scale, hovers=hovered)
    check(ctx, "highlight and rendered text before the click", choice, arrest.highlight)
    log(f"Guest mouse selects {topic:X}: {text}")
    ctx.click("client")


def frame_counts(ctx):
    return {who: dialogue.frame(ctx, game) for who, game in GAMES}


@contextlib.contextmanager
def checkpoint(ctx, outcome, rapid):
    folder = TEST_HOME / "s3-repro" / (time.strftime("%Y%m%d-%H%M%S") + "-" + outcome + ("-sweep" if rapid else "-mouse"))
    folder.mkdir(parents=True)
    name = "S3Arrest" + uuid.uuid4().hex[:10]
    before = status(ctx, "")
    home = (before.get("player") or {}).get("cell")
    world = (before.get("session") or {}).get("world")
    if type(home) is not int or not home or type(world) is not int or not world:
        raise Inconclusive("missing pre-theft cell or world")
    save = ctx.save_game("", name)
    try:
        until(ctx, "the reproduction checkpoint is written", ctx.saves_written(save), ready, 15, setup=True)
        yield folder
    except BaseException:
        # Keep the failed world available to the runner.
        with cleanup(ctx):
            capture(ctx, folder, "failure")
        raise
    else:
        with cleanup(ctx):
            ctx.console_on("", f"load {name}")
            until(ctx, "the party reloads its pre-theft checkpoint", lambda: reloaded(ctx),
                  lambda row: arrest.restored(row, home, world), 90)
    finally:
        for file in (save, save.with_suffix(".skse")):
            with cleanup(ctx):
                file.unlink(missing_ok=True)


def reloaded(ctx):
    # Keep the world number, cell, controls and visible copies from one heartbeat per game.
    views, worlds = {}, {}
    for who, game in GAMES:
        row = status(ctx, game)
        session, player, actors = row.get("session") or {}, row.get("player") or {}, row.get("actors")
        worlds[who] = session.get("world")
        views[who] = dict(cell=player.get("cell"), world_ready=session.get("world_ready"), player_id=row.get("player_id"),
                          has_3d=player.get("has_3d"), menus=row.get("menus"), kill_camera=row.get("kill_camera"),
                          others=None if not isinstance(actors, dict) else [
                              ref for ref, a in actors.items() if a.get("other_player") is True and a.get("has_3d") is True
                              and isinstance(a.get("actual"), list) and len(a["actual"]) == 3])
    return dict(views=views, worlds=worlds)


def capture(ctx, folder, label, **values):
    data = {"time": time.time(), **values, "games": {}}
    for game in ctx.games:
        snapshot = game.read_status() or {}
        view = {key: snapshot.get(key) for key in ("frames", "player", "game")}
        data["games"][game.name or "host"] = view
        with contextlib.suppress(Inconclusive):
            view["dialogue"] = values["selected"] if game.name and "selected" in values else ctx.dialogue(game.name)
        with contextlib.suppress(Inconclusive):
            view["bounty"] = crime.bounty(ctx, game.name)
    (folder / f"{label}.json").write_text(json.dumps(data, indent=2) + "\n")
    if not WINDOWS:
        subprocess.run(["import", "-display", ctx.guest.display, "-window", "root",
                        str(folder / f"{label}.png")], capture_output=True)
    log(f"S3 evidence: {folder / label}")
