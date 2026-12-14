"""Native reproductions for guest exits, shared mouse selection and picked-text rendering."""
import contextlib
import json
import math
import subprocess
import time

from ..common import ACTIVATE_KEY, DOWN_KEY, ESCAPE_KEY, GOLDEN_CLAW_QUEST, LUCAN, LYDIA, TAB_KEY, TEST_HOME, UP_KEY, WINDOWS
from ..utilities import log
from ..actions import dialogue as talk
from ..actions.physics import place_before
from ..checks import Missing, dialogue as rules
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from . import dialogue_mouse as mouse


def evidence_folder(label):
    folder = TEST_HOME / 'dialogue-repro' / (time.strftime('%Y%m%d-%H%M%S') + '-' + label)
    folder.mkdir(parents=True)
    return folder


def capture(ctx, folder, label, **values):
    data = {'time': time.time(), **values, 'games': {}}
    for game in ctx.games:
        name = game.name or 'host'
        status = game.read_status() or {}
        data['games'][name] = {'frames': status.get('frames'), 'game': status.get('game'),
                               'menus': status.get('menus'), 'player': status.get('player')}
        with contextlib.suppress(Exception):
            data['games'][name]['input'] = ctx.player_command(game.name, {'cmd': 'input_state'})
            data['games'][name]['dialogue'] = ctx.dialogue(game.name)
            data['games'][name]['rendered'] = mouse.value(ctx, game.name, 'selectedEntry.text')
            data['games'][name]['rows'] = mouse.rows(ctx, game.name)
            data['games'][name]['picked'] = {
                key: ctx.menu_var(game.name, 'Dialogue Menu', '_root.DialogueMenu_mc.TopicListHolder.TextCopy_mc.' + key)
                for key in ('_visible', '_x', '_y', 'textField.text', 'textField._y')}
        if not WINDOWS:
            subprocess.run(['import', '-display', game.display, '-window', 'root',
                            str(folder / f'{label}-{name}.png')], capture_output=True)
    (folder / f'{label}.json').write_text(json.dumps(data, indent=2) + '\n')
    log(f'Dialogue evidence: {folder / label}')


@contextlib.contextmanager
def lucan(ctx, folder):
    copy = ctx.stage_host_npc(LUCAN)
    try:
        ctx.console_on("", f"{LUCAN:X}.setrestrained 1")
        ctx.freeze("", LUCAN, False)
        if not ctx.quest_running("", GOLDEN_CLAW_QUEST):
            talk.start_claw(ctx, GOLDEN_CLAW_QUEST)
        ctx.console_on("", "setstage MS13 60")
        place_before(ctx, "", LUCAN, 110)
        place_before(ctx, "client", copy, 110)
        talk.activate(ctx, "client", copy)
        talk.activate(ctx, "", LUCAN)
        for instance in ("", "client"):
            talk.ready(ctx, instance, 30)
        options = talk.shared_options(ctx, "before the mouse test")["guest"]["options"]
        check(ctx, "mouse fixture has at least two Lucan options", options,
              lambda rows: [] if len(rows) >= 2 else [f"only {len(rows)} options"], setup=True)
        yield copy
    except BaseException:
        with cleanup(ctx):
            capture(ctx, folder, "failure")
        raise
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
            talk.regain_input(ctx, "both players return to gameplay after the mouse test")
        with cleanup(ctx):
            ctx.console_on("", f"{LUCAN:X}.setrestrained 0")
        with cleanup(ctx):
            ctx.release_host_npc(LUCAN)
        with cleanup(ctx):
            ctx.console_on("", "stopquest MS13")


def guest_exits(ctx):
    folder = evidence_folder("guest-exits")
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    try:
        place_before(ctx, "", npc, 800, bearing=90)
        place_before(ctx, "client", copy, 110)
        for mode in ("list-tab", "list-escape", "answer-tab", "greeting-tab", "walk-back"):
            talk.activate(ctx, "client", copy)
            check(ctx, "the guest starts alone", ctx.dialogue(""), rules.menu_closed)
            prepare_exit(ctx, folder, npc, mode)
            capture(ctx, folder, mode + "-before")
            if guest_menu(ctx):
                ctx.tap_key("client", ESCAPE_KEY if mode == "list-escape" else TAB_KEY)
            until(ctx, f"{mode} exits without host intervention", lambda: exit_state(ctx), rules.closed_during_exit, 10)
            capture(ctx, folder, mode + "-after")
            if mode == "walk-back":
                walk_after_exit(ctx, folder)
    except BaseException:
        with cleanup(ctx):
            capture(ctx, folder, "failure")
        raise
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def guest_menu(ctx):
    menu = ctx.dialogue("client").get("menu")
    if type(menu) is not bool:
        raise Inconclusive("missing guest menu state before exit")
    return menu


def exit_state(ctx):
    rows = talk.pair(ctx)
    if rules.field(rows["host"], "menu", bool):
        check(ctx, "the host joined during guest exit", rows["host"], rules.menu_closed)
    return dict(rows, input=talk.input_state(ctx, "client"))


def prepare_exit(ctx, folder, npc, mode):
    if mode == "greeting-tab":
        before = ctx.dialogue("client")
        ctx.tap_key("client", TAB_KEY)
        capture(ctx, folder, "greeting-tab-press", before=before)
        until(ctx, "the greeting can be skipped or completed without the host", lambda: ctx.dialogue("client"),
              rules.playing_or_done, 30)
        return
    talk.ready(ctx, "client", 30)
    if mode == "answer-tab":
        ctx.tap_key("client", ACTIVATE_KEY)
        talk.wait_voice(ctx, "", npc, playing=True, seconds=10)
    if mode == "walk-back":
        walk_in_menu(ctx, folder)


def guest_position(ctx):
    try:
        return rules.position(ctx.my_position("client"))
    except Missing as error:
        raise Inconclusive(f"guest movement: {error}") from error


def walk_in_menu(ctx, folder):
    # Send the button directly. press() waits for gameplay input, which the open menu owns.
    start, frame = guest_position(ctx), talk.frame(ctx, "client")
    ctx.player_command("client", {"cmd": "input", "button": "back", "down": True})
    ctx.guest.held_buttons.add("back")
    try:
        until(ctx, "the guest attempts to walk away with its dialogue menu open",
              lambda: movement(ctx), lambda row: rules.step_back(row, start, frame), 10)
    finally:
        with cleanup(ctx):
            ctx.release("client", "back")
    end = guest_position(ctx)
    capture(ctx, folder, "movement-with-menu", start=start, end=end, moved=math.dist(end, start))


def movement(ctx):
    row = ctx.dialogue("client")
    return dict(menu=row.get("menu"), frame=row.get("frame"), position=(row.get("viewer") or {}).get("position"))


def walk_after_exit(ctx, folder):
    start = guest_position(ctx)
    ctx.press("client", "back")
    try:
        until(ctx, "the guest can walk after closing dialogue", lambda: guest_position(ctx),
              lambda end: rules.walked_after_exit(end, start), 5)
    finally:
        with cleanup(ctx):
            ctx.release("client", "back")
    capture(ctx, folder, "movement-after-tab", start=start, end=guest_position(ctx))


def mouse_highlights(ctx):
    """The guest's mouse is local. The host's next key moves both highlights."""
    folder = evidence_folder("mouse-highlight")
    with lucan(ctx, folder):
        scale = mouse.calibrate(ctx, "client")
        options = ctx.dialogue("client").get("options")
        check(ctx, "the calibrated list has multiple options", options,
              lambda rows: [] if len(rows) >= 2 else [f"only {len(rows)} options"])
        history = []
        host_start = ctx.cursor_index("")
        for index in [1, 0, min(2, len(options) - 1), 1, 0]:
            history.append(mouse.hover(ctx, "client", index, scale))
            rendered_choice(ctx, options[index], "hovered")
            hold_highlights(ctx, {"host": host_start}, 30)
            capture(ctx, folder, f"hover-{len(history)}", history=history)

        ctx.tap_key("", DOWN_KEY if host_start + 1 < len(options) else UP_KEY)
        state = until(ctx, "the host key moves the highlight", lambda: ctx.dialogue(""),
                      lambda r: ["highlight unchanged"] if rules.cursor(r) == host_start else [], 5)
        target = rules.cursor(state)
        until(ctx, "guest follows the host key with its mouse still", lambda: ctx.dialogue("client"),
              lambda r: rules.expect("guest highlight", rules.cursor(r), target), 5)
        hold_highlights(ctx, {"host": target, "guest": target}, 60)
        capture(ctx, folder, "stable", history=history)


def rendered_choice(ctx, option, label):
    check(ctx, f"the {label} row renders its own text", mouse.value(ctx, "client", "selectedEntry.text"),
          lambda value: rules.expect("rendered entry", value, option["text"]))


def hold_highlights(ctx, expected, frames):
    start = {who: talk.frame(ctx, who) for who in ("host", "guest")}
    label = f"highlights stay at {expected} for {frames} frames on both games"

    def read():
        rows = talk.pair(ctx)
        if problems := rules.highlights(rows, expected):
            sample(ctx, label, rows, problems)
            raise ctx.failure(" | ".join(problems))
        return rows

    until(ctx, label, read, lambda rows: rules.held_frames(rows, start, frames), 10)
