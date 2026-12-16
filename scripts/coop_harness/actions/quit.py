"""Player input for both Quit choices, the guest's way back and the standalone solo exit checks."""
import shutil
import sys
from types import SimpleNamespace

from ..checks import join
from ..checks.dialogue import after_frames, expect
from ..checks.inventory import equals
from ..checks.session import differences, field
from ..common import ACTIVATE_KEY, DOWN_KEY, ESCAPE_KEY, JOURNAL_ROOT, JOURNAL_SYSTEM, UP_KEY, WINDOW_SIZE, WINDOWS
from ..errors import Inconclusive
from ..evidence import check, until
from ..utilities import log
from .inventory import wait_menu
from .magic import frame, status


def guest_quits_to_main_menu(ctx):
    quit_to_menu(ctx, "client")


def expect_host_plays_on_alone(ctx):
    """The guest's character is gone, the session stays open and the host's game keeps running."""
    def party():
        host = status(ctx, "")
        game = field(host, "game", dict)
        return dict(players=game.get("players"), copy=ctx.other_player(field(host, "actors", dict)) or 0,
                    hosting=game.get("hosting"), guest_online=ctx.game_state("client").get("online"))

    left = until(ctx, "the host removes the guest and its character", party,
                 lambda row: differences(row, dict(players=[], copy=0)), 15)
    check(ctx, "the guest is offline and the host keeps hosting", left,
          lambda row: differences(row, dict(hosting=True, guest_online=False)))
    start = frame(ctx, "")
    until(ctx, "the host's game runs on", lambda: frame(ctx, ""), lambda now: after_frames(now, start, 60), 10)


def guest_joins_again(ctx):
    ctx.joins_with_world("joins after quitting")


def move_quit_cursor(ctx, instance, point):
    width, height = WINDOW_SIZE if WINDOWS else (1280, 720)
    ctx.move_cursor(instance, (round(point[0] * width / 1280), round(point[1] * height / 720)))


def open_quit_panel(ctx, instance):
    def value(path):
        return ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + path)

    ctx.tap_key(instance, ESCAPE_KEY)
    wait_menu(ctx, instance, "Journal Menu", True, 5)
    move_quit_cursor(ctx, instance, (910, 100))
    ctx.click(instance)
    until(ctx, "the system tab opens", lambda: ctx.menu_var(instance, "Journal Menu", JOURNAL_ROOT + ".iCurrentTab"),
          lambda tab: expect("journal tab", tab, 2), 5)
    move_quit_cursor(ctx, instance, (700, 300))
    selected = value("CategoryList.selectedIndex")
    for _ in range(12):
        if not join.index(selected):
            raise Inconclusive(f"unreadable Journal category {selected}")
        text = value(f"CategoryList.entryList.{int(selected)}.text")
        if not isinstance(text, str):
            raise Inconclusive(f"unreadable Journal category label at {selected}")
        if text == "$QUIT":
            break
        ctx.tap_key(instance, DOWN_KEY)
        selected = until(ctx, "the category highlight moves", lambda: value("CategoryList.selectedIndex"),
                         lambda now: join.highlight_problems(now, selected), 5)
    else:
        raise ctx.failure("Quit is absent from the system menu")
    ctx.tap_key(instance, ACTIVATE_KEY)
    until(ctx, "the quit list opens", lambda: value("iCurrentState"), lambda page: expect("page", page, 8), 5)


def quit_to_menu(ctx, instance):
    def selection():
        return ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + "PCQuitList.selectedIndex")

    open_quit_panel(ctx, instance)
    move_quit_cursor(ctx, instance, (700, 150))
    selected = selection()
    if not join.index(selected):
        raise Inconclusive(f"unreadable Quit selection {selected}")
    if selected != 0:
        ctx.tap_key(instance, UP_KEY)
        until(ctx, "Main Menu is selected", selection, lambda index: expect("Quit selection", index, 0), 5)
    ctx.tap_key(instance, ACTIVATE_KEY)
    until(ctx, "the quit confirmation opens",
          lambda: ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + "iCurrentState"),
          lambda page: expect("page", page, 9), 5)
    move_quit_cursor(ctx, instance, (700, 560))
    ctx.click(instance)
    until(ctx, "the game returns to the main menu", lambda: ctx.game_state(instance).get("main_menu"),
          lambda shown: equals(shown, True, "main menu"), 30)


def quit_to_desktop(ctx, instance, *, main_menu, before_confirm=None):
    if main_menu:
        if not ctx.game_state(instance).get("main_menu"):
            quit_to_menu(ctx, instance)
        menu = "Main Menu"
        roots = ("_root.MenuHolder.Menu_mc.", "_root.Menu_mc.", "_root.StartMenuObj.")
        root = ctx.wait_for("the main menu's list is ready", lambda: next(
            (path for path in roots if ctx.menu_var(instance, menu, path + "MainListHolder.List_mc.selectedIndex") is not None), None), 10)
        listing = root + "MainListHolder.List_mc."
        state = lambda: ctx.menu_var(instance, menu, root + "currentState")
        selected = lambda: ctx.menu_var(instance, menu, listing + "selectedIndex")
        for _ in range(12):
            index = selected()
            text = ctx.menu_var(instance, menu, listing + f"entryList.{int(index)}.text") or ""
            if text.lstrip("$").casefold() == "quit":
                break
            ctx.tap_key(instance, DOWN_KEY)
            ctx.wait_for("the main menu selection moves", lambda: selected() != index, 5)
        else:
            raise ctx.failure("Quit is absent from the main menu")
        ctx.tap_key(instance, ACTIVATE_KEY)
        ctx.wait_for("the desktop quit confirmation finishes opening", lambda: state() == "MainConfirm", 5)
    else:
        ctx.wait_for("the loaded game takes menu input",
                     lambda: "HUD Menu" in ctx.menus(instance) and ctx.takes_input(instance), 15)
        # The journal's Quit panel is the same one used by the main-menu session scenarios.
        open_quit_panel(ctx, instance)
        move_quit_cursor(ctx, instance, (700, 150))
        if ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + "PCQuitList.selectedIndex") != 1:
            ctx.tap_key(instance, DOWN_KEY)
        ctx.wait_for("Desktop is selected", lambda: ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + "PCQuitList.selectedIndex") == 1, 5)
        ctx.tap_key(instance, ACTIVATE_KEY)
        ctx.wait_for("the desktop quit confirmation opens", lambda: ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + "iCurrentState") == 9, 5)
    # The movie must observe the preceding Accept release before another Accept press.
    ctx.held_a_frame(instance)
    # The solo recipe also handles a socket closing before the terminal input's reply.
    if main_menu:
        request = {"cmd": "key", "scan": ACTIVATE_KEY, "down": True}
    else:
        move_quit_cursor(ctx, instance, (700, 560))
        if before_confirm:
            before_confirm()
        ctx.player_command(instance, {"cmd": "mouse", "button": 0, "down": True})
        request = {"cmd": "mouse", "button": 0, "down": False}
    response = ctx.game(instance).rpc(request)
    if response and not response.get("ok"):
        raise ctx.failure(f"Quit confirmation refused: {response.get('error')}")
    return response


WINDOW_GONE = "a frame ran after the game's window was destroyed"


def close_game_window(ctx, instance):
    """The window's X button (WM_CLOSE, as Alt+F4 sends it too) while the loaded game plays."""
    ctx.wait_for("the loaded game takes input", lambda: "HUD Menu" in ctx.menus(instance) and ctx.takes_input(instance), 15)
    ctx.player_command(instance, {"cmd": "close_window"})


def crash_files(ctx, game):
    # Windows delays assigning shared crash logs to a game. Include new reports before classification.
    raw = {path for path in (game.my_games / "SKSE").glob("crash-*.log") if path.suffixes == [".log"]}
    return set(ctx.crash_logs(game.name)) | raw


def reproduce(ctx, args, *, main_menu, game, close_window=False):
    # A solo recipe owns only games it starts; refuse before deployment or cleanup can touch a live game.
    for other in ctx.games:
        if ctx.prefix_processes(_game=other):
            raise ctx.failure(f"[{other.name or 'host'}] the test Skyrim is already running")
    ctx.check_prerequisites()

    for run in range(args.runs):
        directory = ctx.new_run_dir("quit-close-window" if close_window else "quit-main-menu" if main_menu else "quit-in-game")
        boot = SimpleNamespace(**vars(args))
        boot.main_menu = main_menu
        boot.save = None
        before = crash_files(ctx, game)
        try:
            ctx.launch(boot, directory, _game=game)
            pid = ctx.game_process(game.name)
            plugin_log = ctx.plugin_log(game.name)
            launched_at = plugin_log.stat().st_size if plugin_log.exists() else 0  # earlier launches' lines stay in it
            if close_window:
                close_game_window(ctx, game.name)
            else:
                quit_to_desktop(ctx, game.name, main_menu=main_menu)
            ctx.wait_for("Skyrim exits after confirming Quit", lambda: ctx.game_exited(game.name, pid), 30, _game=game)
            if crashes := crash_files(ctx, game) - before:
                raise ctx.failure(f"Quit crashed: {sorted(crashes)[-1]}")
            # On Windows that frame crashes resizing the swap chain; DXVK lets it pass, so the log is the check.
            if close_window and WINDOW_GONE in plugin_log.read_bytes()[launched_at:].decode(errors="replace"):
                raise ctx.failure("a frame ran after the window was destroyed (Windows crashes there)")
        finally:
            original = sys.exc_info()[1]
            stopped = ctx.stop_game(_game=game)
            ctx.collect_logs(directory, _game=game)
            for crash in crash_files(ctx, game) - before:
                shutil.copy2(crash, directory / crash.name)
            if not stopped:
                error = ctx.failure(f"[{game.name or 'host'}] could not stop the test game")
                if original is None:
                    raise error
                ctx.cleanup_errors.append(error)
                log(f"Cleanup failed: {error}")
        how = "by closing the window" if close_window else "from the main menu" if main_menu else "from in-game"
        log(f"PASS quit {how} ({run + 1}/{args.runs})")
