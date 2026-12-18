"""Both players acting at once (docs/design/repro-mcp.md, "together"), and the dialogue verbs its lanes use."""
import collections
import threading
import time
from ..common import ACTIVATE_KEY, CLIENT_NETNS, CLIENT_USER, DOWN_KEY, PAIR, UP_KEY
from ..errors import Inconclusive, TestFailure
from ..pairs import PAIRS
from .. import game as game_module
from ..voice_watch import VoiceWatch, layered

# How far ahead the shared moment is: each lane reads its game's clock and queues its input before it.
LEAD_SECONDS = 0.4
FRAME_MS = 40.0  # each input runs in its game's first frame past the moment: one slow frame (25 fps) apart at most
INSIDE = ("ip", "netns", "exec", CLIENT_NETNS)


def _delay_band(pair):
    """A pair's band in the loopback's queue (1:4, 1:5; 1-3 are the undelayed ones) and its delay's handle."""
    return f"1:{3 + pair}", f"{30 + 10 * pair}:"


def _delayed_links():
    """The namespace's link ends the two games' line crosses, each with the prefix that reaches it."""
    return (("coop2-host", ()), ("coop2-ns", INSIDE)) if CLIENT_USER else ()


class TogetherActions:
    def together(ctx, lanes, sync="frame", lead=LEAD_SECONDS):
        """Runs every lane (a callable) in its own thread from one shared moment. sync "frame": a lane's first input
        command (key, mouse, input) runs in its game's first frame at that moment, by the game's own clock, so two
        games' presses land in the same frame; "start": the lanes only start together. Returns each lane's
        {result, landed: {game, frame, late_ms}, seconds}; a lane's failure fails the call once every lane ended."""
        if sync not in ("frame", "start"):
            raise ctx.failure(f"together: sync is 'frame' or 'start', not {sync!r}")
        # Each game's clock read before the moment: a lane then only queues its input.
        offsets = {game.name: game.clock_offset() for game in ctx.games} if sync == "frame" else {}
        moment = time.monotonic() + lead
        outcomes = [{} for _ in lanes]

        def run(index, lane):
            game_module.SCHEDULE.at = None
            game_module.SCHEDULE.landed = None
            game_module.SCHEDULE.offsets = offsets
            # Leave time to queue the scheduled input; a lane without one starts at the moment itself.
            time.sleep(max(0.0, moment - time.monotonic() - (0.15 if sync == "frame" else 0.0)))
            if sync == "frame":
                game_module.SCHEDULE.at = moment
            started = time.monotonic()
            try:
                outcomes[index]["result"] = lane()
            except TestFailure as error:
                outcomes[index]["failure"] = str(error)
            except Exception as error:  # a bug in a lane: reported with the others
                outcomes[index]["failure"] = f"{type(error).__name__}: {error}"
            finally:
                outcomes[index]["landed"] = game_module.SCHEDULE.landed
                outcomes[index]["seconds"] = round(time.monotonic() - started, 3)
                game_module.SCHEDULE.at = None

        threads = [threading.Thread(target=run, args=(i, lane), daemon=True, name=f"together-{i}") for i, lane in enumerate(lanes)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()
        failed = [f"lane {i}: {o['failure']}" for i, o in enumerate(outcomes) if "failure" in o]
        if failed:
            raise ctx.failure("together: " + " | ".join(failed))
        if sync == "frame" and (apart := ctx.landed_apart(outcomes)) is not None and apart > FRAME_MS:
            raise ctx.failure(f"together: the inputs landed {apart} ms apart, not in one frame: {[o['landed'] for o in outcomes]}")
        return outcomes

    def landed_apart(ctx, outcomes):
        """How many ms apart the lanes' scheduled inputs ran (each game's own clock against the shared moment), None
        when a lane scheduled none. Under a frame (~16 ms) is the same frame for both games."""
        late = [(o.get("landed") or {}).get("late_ms") for o in outcomes]
        if any(value is None for value in late):
            return None
        return round(max(late) - min(late), 2)

    def line_delay(ctx, ms=0, jitter_ms=0):
        """The line between the two games delays each packet `ms` (each way, plus up to `jitter_ms`), as between two
        machines: netem on the namespace's loopback for this pair's game port, where both games of the default duo meet,
        and on the namespace's link too with COOP_CLIENT_USER, whose guest reaches its host across it. 0 takes it off;
        unstage and every duo boot do too. One machine's loopback-fast line hides races two players over the internet
        meet. Both duo pairs share that loopback: each has its own band and filters, and changes nothing else. Refused
        without a current hold, so a stale session never changes another's."""
        game_module.check_duo_held({"cmd": "line_delay"})
        # ListenLocal binds a free UDP port. Resolve it before changing any queues, never during cleanup.
        port = ctx.session_port() if ms or jitter_ms else None
        netem = ["netem", "delay", f"{ms}ms", *([f"{jitter_ms}ms"] if jitter_ms else [])]
        band, handle = _delay_band(PAIR)
        with ctx.shared_setup("netns"):
            ctx.clear_line_delay()
            if ms or jitter_ms:
                commands = [[*prefix, "tc", "qdisc", "add", "dev", device, "root", *netem] for device, prefix in _delayed_links()]
                if "qdisc prio 1: root" not in ctx.sudo(*INSIDE, "tc", "qdisc", "show", "dev", "lo").stdout:
                    commands.append([*INSIDE, "tc", "qdisc", "add", "dev", "lo", "root", "handle", "1:", "prio",
                                     "bands", str(3 + len(PAIRS)), "priomap", *["1"] * 16])
                commands.append([*INSIDE, "tc", "qdisc", "add", "dev", "lo", "parent", band, "handle", handle, *netem])
                # Both directions on the local ENet connection, leaving TCP commands alone.
                commands += [[*INSIDE, "tc", "filter", "add", "dev", "lo", "parent", "1:0", "protocol", "ip", "prio",
                              str(PAIR), "u32", "match", "ip", "protocol", "17", "0xff",
                              "match", "ip", direction, str(port), "0xffff", "flowid", band]
                             for direction in ("dport", "sport")]
                for command in commands:
                    if (result := ctx.sudo(*command)).returncode != 0:
                        ctx.clear_line_delay()  # none half on
                        ctx.LINE_DELAY = 0
                        raise ctx.failure(f"line_delay: {' '.join(command)}: {result.stderr.strip()}")
        ctx.LINE_DELAY = ms or jitter_ms
        return {"delay_ms": ms, "jitter_ms": jitter_ms}

    def clear_line_delay(ctx):
        """Takes this pair's delay off, and the shared queue with the last one (under shared_setup("netns"))."""
        for device, prefix in _delayed_links():
            ctx.sudo(*prefix, "tc", "qdisc", "del", "dev", device, "root")
        band, handle = _delay_band(PAIR)
        ctx.sudo(*INSIDE, "tc", "filter", "del", "dev", "lo", "parent", "1:0", "prio", str(PAIR))
        ctx.sudo(*INSIDE, "tc", "qdisc", "del", "dev", "lo", "parent", band, "handle", handle)
        left = ctx.sudo(*INSIDE, "tc", "qdisc", "show", "dev", "lo").stdout
        if "qdisc prio 1: root" in left and "netem" not in left:
            ctx.sudo(*INSIDE, "tc", "qdisc", "del", "dev", "lo", "root")

    def check_line_delay(ctx):
        """The delay is still on: a checkout from before the second pair takes every delay off when it boots a game."""
        _, handle = _delay_band(PAIR)
        if f"qdisc netem {handle}" not in ctx.sudo(*INSIDE, "tc", "qdisc", "show", "dev", "lo").stdout:
            raise Inconclusive("another checkout took the delay off the line between the games")

    # --- Dialogue lanes: real keys and mouse through the game's input dispatch ---

    def wait_list_shown(ctx, instance, seconds=10):
        """That game's menu shows its list (TOPIC_LIST_SHOWN): W and S do nothing while it slides in (DialogueMenu.as)."""
        ctx.wait_for(f"[{instance or 'host'}] its dialogue list is shown", lambda: ctx.list_shown(instance), seconds)

    def wait_takes_pick(ctx, instance, seconds=15):
        """That game's menu takes a pick: its list shown and the SWF's 750 ms after voice ready over."""
        ctx.wait_for(f"[{instance or 'host'}] its menu takes a pick", lambda: ctx.menu_takes_pick(instance), seconds)

    def wait_npc_quiet(ctx, seconds=90):
        """The NPC's line is over on every game in the conversation (a guest's copy ends it on its own timer) and each
        menu has taken a pick for a moment: a line's end re-arms the SWF's 750 ms gate (35285 sends voice ready, 52858),
        so a press then is dropped, in single player too."""
        games = [game for game in ("", "client") if game == "" or ctx.dialogue(game).get("menu")]
        for game in games:
            ctx.wait_for(f"[{game or 'host'}] the NPC's line is over", lambda g=game: not ctx.dialogue(g).get("current_info"), seconds)
        for game in games:
            if not ctx.dialogue(game).get("menu"):  # the host's game running it without its menu
                continue
            since = {"at": None}
            def steady(g=game):
                if not ctx.menu_takes_pick(g):
                    since["at"] = None
                    return False
                since["at"] = since["at"] or time.monotonic()
                return time.monotonic() - since["at"] >= 0.3
            ctx.wait_for(f"[{game or 'host'}] its menu keeps taking a pick", steady, 15)

    def dialogue_highlight(ctx, instance, index):
        """That game's player moves its menu's highlight to option `index` with W and S."""
        for _ in range(16):
            ctx.wait_list_shown(instance)  # each key: a list sent again (a player leaving) slides in anew
            here = ctx.cursor_index(instance)
            if here == index:
                return {"highlight": here}
            ctx.tap_key(instance, DOWN_KEY if here < index else UP_KEY)
            ctx.wait_for(f"[{instance or 'host'}] the key moves the highlight", lambda: ctx.cursor_index(instance) != here, 5)
        raise ctx.failure(f"[{instance or 'host'}] the highlight never reached {index}: at {ctx.cursor_index(instance)}")

    def dialogue_hover(ctx, instance, index):
        """That game's player puts the mouse over option `index` (its row on screen), without clicking."""
        from . import dialogue_mouse
        # Calibrating moves the mouse too: together's shared moment is for the hover itself.
        armed, game_module.SCHEDULE.at = getattr(game_module.SCHEDULE, "at", None), None
        scale = dialogue_mouse.calibrate(ctx, instance)
        game_module.SCHEDULE.at = armed
        return dialogue_mouse.hover(ctx, instance, index, scale, settle=False)

    def expect_same_highlight(ctx, seconds=2.0, index=None):
        """Both menus highlight the same option within `seconds` (the conversation's one highlight); with `index`, that one."""
        def same():
            host = ctx.cursor_index("")
            return host == ctx.cursor_index("client") >= 0 and index in (None, host)
        try:
            ctx.wait_for("both menus highlight the same option", same, seconds)
        except TestFailure:
            raise ctx.failure(f"the menus highlight different options: host {ctx.cursor_index('')}, guest {ctx.cursor_index('client')}")
        return {"highlight": ctx.cursor_index("")}

    def dialogue_move(ctx, instance, direction, wait=True):
        """That game's player taps W ("up") or S ("down") once in its dialogue menu, not waiting for the highlight;
        `wait`: once its list shows (W and S do nothing before), else into whatever the menu shows."""
        if direction not in ("up", "down"):
            raise ctx.failure(f"dialogue_move: up or down, not {direction!r}")
        if wait:
            ctx.wait_list_shown(instance)
        ctx.tap_key(instance, UP_KEY if direction == "up" else DOWN_KEY)
        return {"moved": direction}


    def dialogue_sweep(ctx, instance, rounds=2):
        """That game's player runs the mouse over every option, top to bottom, `rounds` times, without clicking."""
        from . import dialogue_mouse
        armed, game_module.SCHEDULE.at = getattr(game_module.SCHEDULE, "at", None), None
        scale = dialogue_mouse.calibrate(ctx, instance)
        game_module.SCHEDULE.at = armed
        count = len(ctx.dialogue(instance).get("options") or [])
        for _ in range(rounds):
            for index in range(count):
                if ctx.cursor_index(instance) < 0:  # the list went (a pick): nothing left to hover
                    return {"swept": index}
                dialogue_mouse.hover(ctx, instance, index, scale, settle=False)
        return {"swept": rounds * count}

    def dialogue_mark(ctx):
        """Keep the displayed rows for the next answer, even when the host has no movie."""
        host = ctx.dialogue("")
        menu = host if host["menu"] else ctx.dialogue("client")
        turn = host["shared"]
        if (not turn["id"] or not menu["menu"] or not menu["options"]
                or any(menu["shared"][k] != turn[k] for k in ("id", "step", "list"))):
            raise ctx.failure(f"No shared dialogue list to mark: {host}, {menu}")
        ctx.DIALOGUE_MARK = dict(turn=turn, options=menu["options"], said=[])
        return {"mark": turn["step"]}

    def voice_mark(ctx, name, game="host", wait=5.0):
        """Starts watching the actor's voice line in that game (coop_harness/voice_watch.py): each sound its voice handle
        takes from now on is a line started, read by voice_lines. A watch already running stops first. Waits up to `wait`
        seconds for a line to start (a pick goes through the host first); returns the line playing then."""
        form = ctx.resolve(name, game)
        instance = "client" if game in ("client", "guest") else ""
        ctx.voice_unwatch()
        deadline = time.monotonic() + wait
        while ctx.voice(instance, form).get("sound", -1) == -1 and time.monotonic() < deadline:
            time.sleep(0.05)
        ctx.VOICE_WATCH = VoiceWatch(lambda: ctx.voice(instance, form))
        return {"playing": ctx.VOICE_WATCH.rows[0]}

    def voice_unwatch(ctx):
        """Stops a voice watch still running (unstage calls it): its result, or None."""
        watch, ctx.VOICE_WATCH = getattr(ctx, "VOICE_WATCH", None), None
        return watch.stop() if watch else None

    def voice_lines(ctx):
        """The voice sounds the actor started since voice_mark (the first: the one playing then), and stops watching."""
        result = ctx.voice_unwatch()
        if result is None:
            raise ctx.failure("voice_lines before voice_mark")
        return result

    def expect_no_line_layered(ctx, seconds=0.0):
        """No voice line the actor started since voice_mark began while the one before still played (Actor::SpeakSound
        37542 stops nothing: two calls layer, louder). Watches `seconds` more first, then stops watching. Sampled: it
        can miss two starts between reads (voice_watch.py)."""
        if seconds:
            time.sleep(seconds)
        result = ctx.voice_lines()
        if result["rows"][0].get("sound", -1) == -1:
            raise ctx.failure("no voice line was playing at voice_mark: nothing to watch")
        if found := layered(result["rows"]):
            raise ctx.failure(f"a voice line started over one still playing ({found[0]['before_left']:.1f} s left): {result['rows']}")
        return result

    def guest_replays_mark(ctx):
        """Where the guest's log is now: expect_no_line_replayed looks at what its menus replayed after it."""
        ctx.REPLAY_MARK = ctx.log_trail("client", 1 << 62)[1]
        return {"mark": ctx.REPLAY_MARK}

    def expect_no_line_replayed(ctx, seconds=3.0):
        """The guest's menu, opening since guest_replays_mark, never starts the NPC's line again over its copy's (a join
        mid-line: Actor::SpeakSound 37542 stops nothing, the two overlap). Watched for `seconds`."""
        deadline = time.monotonic() + seconds
        while True:
            lines, _ = ctx.log_trail("client", getattr(ctx, "REPLAY_MARK", 0))
            replayed = [row["text"] for row in lines if "the NPC's last line again" in row["text"]]
            if replayed:
                raise ctx.failure(f"the guest's menu said the NPC's line again over its copy's: {replayed[0]}")
            if time.monotonic() >= deadline:
                return {"replayed": 0}
            time.sleep(0.2)

    def lines_said(ctx):
        """Keep each observed host answer once. A missed step cannot be reconstructed from a later menu."""
        mark = ctx.DIALOGUE_MARK
        before, said = mark["turn"], mark["said"]
        host = ctx.dialogue("")
        turn = host["shared"]
        if not turn["id"] and said:
            return said
        extra = turn["step"] - before["step"] - len(said)
        if turn["id"] != before["id"] or extra not in (0, 1):
            raise ctx.failure(f"Lost the marked dialogue turn: {before} -> {turn}, observed {said}")
        if extra == 1:
            if not turn["picked"]:
                raise ctx.failure(f"Missed the host's answer at step {turn['step']}")
            info = host["current_info"]
            option = next((row for row in mark["options"] if row["info"] == info), None)
            if option and info:
                said.append({"player": turn["target"], "topic": option["topic"], "info": info})
        elif host["menu"] and host["options"]:
            mark["options"] = host["options"]
        return said

    def expect_lines_said(ctx, count=1, seconds=10.0):
        """The host's game says exactly count picks since dialogue_mark, including through list recovery."""
        ctx.wait_for(f"the host's game says {count} line(s)", lambda: len(ctx.lines_said()) >= count, seconds,
                     explain=lambda: f"observed {ctx.DIALOGUE_MARK}, host {ctx.dialogue('')}")
        # A long answer on the duo's silent device runs about twice its spoken length (dialogue.md, how long a line lasts).
        ctx.wait_for("both menus take a pick again or the conversation is over", lambda: all(
            ctx.menu_takes_pick(game) or not ctx.dialogue(game).get("menu") for game in ("", "client")), 90)
        if len(said := ctx.lines_said()) != count:
            raise ctx.failure(f"the host's game said {len(said)} line(s), not {count}: {said}")
        return {"said": said}

    def dialogue_press_after_moves(ctx, instance, watch, moves=2):
        """That game's player presses E once the `watch` game's menu highlight has moved `moves` times: a press in the
        middle of another player's highlighting. expect_said_pressed then checks what it said."""
        watch = "" if watch in ("", "host") else "client"
        instance = "" if instance in ("", "host") else "client"
        seen = {"last": ctx.cursor_index(watch), "moves": 0}
        own_before = ctx.cursor_index(instance)
        def moved():
            here = ctx.cursor_index(watch)
            if here != seen["last"]:
                seen["last"], seen["moves"] = here, seen["moves"] + 1
            return seen["moves"] >= moves
        ctx.wait_for(f"[{watch or 'host'}] its highlight moves {moves} times", moved, 15)
        own = ctx.cursor_index(instance)
        options = ctx.dialogue(instance).get("options") or []
        ctx.PRESSED = {"game": instance, "before": own_before, "at": own,
                       "option": options[own] if 0 <= own < len(options) else None}
        ctx.tap_key(instance, ACTIVATE_KEY)
        return {"pressed_at": seen["last"], "own_highlight": own}

    def expect_said_pressed(ctx):
        """After dialogue_press_after_moves: the pressing game's highlight stayed its own while the other player's mouse
        moved (a hover moves only its own menu), and the host's game said the option that highlight was on."""
        pressed = getattr(ctx, "PRESSED", None)
        if pressed is None or pressed["option"] is None:
            raise ctx.failure(f"expect_said_pressed: no option was highlighted at the press: {pressed}")
        who = pressed["game"] or "host"
        if pressed["before"] != pressed["at"]:
            raise ctx.failure(f"[{who}] its highlight moved from {pressed['before']} to {pressed['at']} under the other "
                              "player's mouse")
        said = ctx.lines_said()
        wanted = pressed["option"]
        player = ctx.player_command(who, {"cmd": "status"})["player_id"]
        if not said or said[-1] != dict(player=player, topic=wanted["topic"], info=wanted["info"]):
            raise ctx.failure(f"[{who}] pressed on {wanted}, the host's game said {said}")
        return {"said": said[-1]}


    def dialogue_press(ctx, instance):
        """That game's player presses E once in its dialogue menu, whatever it shows: the highlighted option, a skip."""
        ctx.tap_key(instance, ACTIVATE_KEY)
        return {"pressed": True}

    def voice_log_mark(ctx):
        """Mark each game's native speech calls before the dialogue choice."""
        ctx.VOICE_LOG_MARK = {name: ctx.player_command(name, {"cmd": "flush_log", "voice_mark": True})["next_voice"]
                              for name in ("", "client")}
        return ctx.VOICE_LOG_MARK

    def voice_starts(ctx, instance, form):
        """Each allowed Speak call on this actor, including repeats between polls."""
        name = "client" if instance in ("client", "guest") else ""
        reply = ctx.player_command(name, {"cmd": "flush_log", "voices_since": ctx.VOICE_LOG_MARK[name]})
        return collections.Counter(row["file"] for row in reply["voices"]
                                   if row["actor"] == form and row["replay"] is bool(name))

    def voice_calls(ctx, instance, form):
        """Every Speak call on this actor since the mark, replayed or its own: {(file, replayed): n}."""
        name = "client" if instance in ("client", "guest") else ""
        reply = ctx.player_command(name, {"cmd": "flush_log", "voices_since": ctx.VOICE_LOG_MARK[name]})
        return collections.Counter((row["file"], bool(row["replay"])) for row in reply["voices"] if row["actor"] == form)

    def expect_same_voice_starts(ctx, name):
        """Every voice file the host's engine started on the NPC since voice_log_mark reached the guest's copy as often,
        no more and no less (a replay adds one, a missed line drops one), and at least one did."""
        host = ctx.voice_starts("", ctx.resolve(name, "host"))
        guest = ctx.voice_starts("client", ctx.resolve(name, "guest"))
        if not host:
            raise ctx.failure(f"[host] its engine voiced nothing on {name} since the mark: nothing to compare")
        if host != guest:
            raise ctx.failure(f"{name}'s lines: host's engine {dict(host - guest)} more, the guest's copy {dict(guest - host)} more")
        return {"lines": sum(host.values())}
