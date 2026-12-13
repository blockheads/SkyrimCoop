"""Actions for the co-op harness."""
import argparse
import html
import time
from contextlib import contextmanager
from ..common import (
    ACTIVATE_KEY,
    FLAMES,
    HEALING,
    STORM_CALL,
    TAB_KEY,
    UNRELENTING_FORCE,
    BOOT_TIMEOUT,
    WORLD_TIMEOUT,
    BACK_TAB,
    BODY_CATEGORY,
    BODY_TAB,
    DOWN_KEY,
    ENTER_KEY,
    ESCAPE_KEY,
    EYES_CATEGORY,
    FACE_CATEGORY,
    FINISH_NAMING_OK,
    HAIR_CATEGORY,
    HEAD_CATEGORY,
    JOURNAL_ROOT,
    JOURNAL_SYSTEM,
    KHAJIIT_RACE,
    MENU_RIGHT_KEY,
    NAME_ACCEPT,
    NEW_CHARACTER_NAME,
    NPC_FACE,
    NPC_FACTIONS,
    NPC_RACE,
    NPC_SKILLS,
    QUICKLOAD_KEY,
    QUICKSAVE_KEY,
    RACE_BASE,
    RACE_MENU,
    RACE_MENU_DONE_KEY,
    RACE_PANELS,
    TYPED_KEYS,
    UP_KEY,
    WAR_PAINT_TINT,
)
from ..errors import TestFailure
from ..game import between_visits, playing_as
from ..comparisons import distance
from ..objects import Watch


# UiInput handles physical arrows. Skyrim's UP_KEY/DOWN_KEY menu bindings are W/S.
PICK_UP, PICK_DOWN = 0xC8, 0xD0


def _close_journal(ctx, instance):
    """Back through the confirmation, character or save list and System, one observed page per key."""
    def page():
        return ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + "iCurrentState")

    for _ in range(4):
        if "Journal Menu" not in ctx.menus(instance):
            break
        before = page()
        ctx.tap_key(instance, TAB_KEY if before == 0 else ESCAPE_KEY)
        ctx.wait_for("the Journal closes or backs out one page",
                     lambda: "Journal Menu" not in ctx.menus(instance)
                     or ((now := page()) is not None and now != before), 5)
    ctx.wait_for("control returns after closing the Journal", lambda: ctx.takes_input(instance), 10)


def _begin_join(ctx, *, choose=False):
    port = ctx.session_port()
    command = {"cmd": "join_world", "port": port}
    if choose:
        command["choose"] = True
    request = ctx.player_command("client", command).get("request")
    if not isinstance(request, str) or not request:
        raise ctx.failure("[guest] join_world returned no request id")
    return request, port


def _observe_join(ctx, attempt):
    """A status file can still describe the visit before the socket request."""
    guest = ctx.guest.read_status() or {}
    session = guest.get("session", {})
    request = session.get("request")
    if not isinstance(request, str) or not request or (attempt and (request, session.get("port")) != attempt):
        return {}, {}
    join = guest.get("game", {}).get("join", {})
    if join.get("state") in ("refused", "ended"):
        raise ctx.failure(f"[guest] couldn't join ({join.get('reason')}): {join.get('message')} {join.get('details')}")
    if session.get("state") in ("failed", "disconnected"):
        raise ctx.failure(f"[guest] join stopped: {session}")
    return guest, join


def _creator_ready(ctx, menus):
    if RACE_MENU not in menus:
        return False
    index = ctx.race_panel("_SubList1.selectedIndex")
    return (type(index) in (int, float) and index >= 0
            and ctx.menu_var("client", RACE_MENU, f"{RACE_BASE}.LoadingIconInstance._visible") == 0)


def _check_pick(ctx, picked, expected, created_name):
    """Check source as well as identity. Two versions in the picker can share a key."""
    if not isinstance(picked, dict) or picked.get("kind") not in ("kept", "mine", "bring", "new", "created"):
        raise ctx.failure(f"[guest] no accepted character row: {picked}")
    kind, key = picked["kind"], picked.get("key")
    if expected and (kind, key) != (expected["kind"], expected["key"]):
        raise ctx.failure(f"[guest] accepted {picked}, selected {expected}")
    # The New button has no id. SkyrimCoop assigns one when the creator finishes.
    record = ctx.player_record("client")
    installed = record.get("key")
    if (not isinstance(installed, str) or len(installed) != 16 or installed == "0000000000000000"
            or any(c not in "0123456789abcdef" for c in installed)
            or key != ("0000000000000000" if kind == "new" else installed)):
        raise ctx.failure(f"[guest] installed key {installed} for picker row {picked}")
    if bool(created_name) != (kind in ("new", "created")) or (created_name and record.get("name") != created_name):
        raise ctx.failure(f"[guest] installed {record.get('name')!r} for picker row {picked}")


def _pick_visible(ctx, what, read_panel, kind, name=None, key=None):
    """Use only a displayed choice. Equal names and two versions of the same id are both possible."""
    def shown():
        panel = read_panel()
        if panel.get("state") != "choosing_character" or panel.get("visible") is not True:
            return None
        rows = panel["characters"]
        matches = [i for i, row in enumerate(rows) if row["kind"] == kind
                   and (name is None or row["name"] == name) and (key is None or row["key"] == key)]
        if len(matches) != 1:
            raise ctx.failure(f"[guest] {what} needs one {kind} row for {name!r} {key!r}: {rows}")
        index = matches[0]
        element = ctx.ui_element("client", f"pick-{index}")
        label = rows[index]["name"] or "New character"
        if element.get("shown") is True and label in html.unescape(element.get("text", "")):
            return index, rows

    index, rows = ctx.wait_for(f"[guest] {what} shows the character in the picker", shown, 30)
    if index < 9:
        ctx.tap_key("client", 0x02 + index)
    else:
        # Mouseover can change the initial highlight. Never press Enter on an unobserved row.
        current = ctx.wait_for("the picker highlights a character", lambda: ctx.session_ui("client")["selected"], 5)
        start = int(current.removeprefix("pick-"))
        for _ in range(abs(index - start)):
            ctx.tap_key("client", PICK_DOWN if start < index else PICK_UP)
        ctx.wait_for("the intended character is highlighted",
                     lambda: ctx.session_ui("client")["selected"] == f"pick-{index}", 10)
        if read_panel().get("characters") != rows:
            raise ctx.failure(f"[guest] {what} changed the offer during keyboard selection")
        ctx.tap_key("client", ENTER_KEY)
    ctx.wait_for(f"[guest] {what} accepts the key",
                 lambda: read_panel().get("state") in ("creating_character", "receiving_world", "loading", "joined"), 10)
    return rows[index], rows


def _session_sample(ctx, instance, command, **fields):
    """Match an on-demand observation to the frame after this request, including at the main menu."""
    request = {"cmd": command, "request": time.monotonic_ns(), **fields}
    game = ctx.game(instance)

    def sample():
        result = game.rpc(request)
        if result is None:  # The main loop can be inside a native load.
            return None
        if result.get("ok") is not True or result.get("request") != request["request"]:
            raise ctx.failure(f"[{instance or 'host'}] {command} failed: {result}")
        return None if result.get("pending") is True else result

    return ctx.wait_for(f"[{instance or 'host'}] fresh {command} observation", sample, 90, _game=game)


def _steam_room(status, state, owner, lobby=None):
    room = status.get("session", {})
    return (room.get("state") == state and room.get("owner") == owner
            and type(room.get("lobby")) is int and room["lobby"] > 0
            and (lobby is None or room["lobby"] == lobby))


def _steam_copy(ctx, instance, game, other):
    """The other authenticated seat, its current binding, and a loaded native model must agree."""
    players, copies = game.get("players"), game.get("copies")
    if not players or len(players) != 1 or not copies or len(copies) != 1:
        return None
    member, copy = players[0], copies[0]
    if (type(member.get("player_id")) is not int or member["player_id"] != other
            or member.get("host") is not (instance == "client")
            or type(member.get("health")) not in (float, int) or member["health"] < 0
            or type(copy.get("player_id")) is not int or copy.get("player_id") != other or copy.get("ready") is not True
            or type(copy.get("form")) is not int or copy["form"] in (0, 0x14)):
        return None
    where = ctx.actor_snapshot(instance, copy["form"]).get("placement", {})
    if where.get("has_3d") is True and where.get("disabled") is False and len(where.get("position", [])) == 3:
        return copy["form"]


def _party_visit(ctx, previous=None):
    """A load replaces the world and preserves the current guest seat, including after earlier rejoins."""
    def installed():
        host, guest = (game.rpc({"cmd": "status"}) or {} for game in (ctx.host, ctx.guest))
        for status in (host, guest):
            session = status.get("session", {})
            if session.get("state") in ("failed", "disconnected"):
                raise ctx.failure(f"Lost the party during the host load: {session}")
        if not playing_as(host, guest=False) or not playing_as(guest, guest=True):
            return None
        world = host["session"].get("world")
        if (type(world) is not int or world <= 0 or type(guest["session"].get("world")) is not int
                or guest["session"]["world"] != world
                or guest["session"].get("transfer") is not True or (previous and previous[0] == world)):
            return None
        if previous and previous[1] != guest["player_id"]:
            raise ctx.failure(f"Host load changed seat {previous[1]} to {guest['player_id']}")
        return world, guest["player_id"]

    return ctx.wait_for("both players installed in the host's world", installed, 195)


def _save_sync(ctx, visit):
    """Read the installed guest's transfer and its world together, without a heartbeat fallback."""
    guest = ctx.player_command("client", {"cmd": "status"})
    session, game = guest.get("session", {}), guest.get("game", {})
    if (not playing_as(guest, guest=True) or session.get("transfer") is not True
            or type(session.get("world")) is not int or (session["world"], guest["player_id"]) != visit
            or game.get("join", {}).get("state") != "joined"):
        raise ctx.failure(f"Expected installed guest in world and seat {visit}, got {session} seat {guest.get('player_id')}")
    data = game.get("save_sync", {})
    if (not isinstance(data, dict)
            or any(type(data.get(key)) is not int or data[key] < 0 for key in ("ahead", "ahead_bytes", "world_bytes"))
            or any(type(data.get(key)) is not bool for key in ("reused", "prefix", "retried"))):
        raise ctx.failure(f"Guest has no usable save transfer observation: {data}")
    return data


class JoinActions:
    def steam_status(ctx, instance, friend=None):
        """Read the production Steam visit, independently of the local harness session."""
        return _session_sample(ctx, instance, "steam_status", **({"friend": friend} if friend is not None else {}))


    def session_ui(ctx, instance):
        """One post-layout sample. Rml text is escaped, image sources are attribute values."""
        view = _session_sample(ctx, instance, "session_ui")
        result = dict(open=view["open"], draft=html.unescape(view["draft"]), selected=view.get("selected"),
                      party=list(map(html.unescape, view["party"])), system=list(map(html.unescape, view["system"])))
        if "members" in view:
            result["members"] = [dict(row, name=html.unescape(row["name"]), badge=html.unescape(row["badge"]),
                                      level=html.unescape(row["level"])) for row in view["members"]]
        if "lines" in view:
            result["lines"] = [dict(row, speaker=html.unescape(row["speaker"]), text=html.unescape(row["text"]))
                               for row in view["lines"]]
        return result


    def check_arrival_panels(ctx):
        """Read each party row while the HUD is showing the arrival."""
        ctx.party_panel_lists_the_other("on arrival")


    def steam_command(ctx, instance, text):
        """Send a normal chat command and verify the actual typed text before submitting."""
        if any(c.lower() not in TYPED_KEYS for c in text):
            raise ctx.failure(f"Cannot type {text!r} with the configured keyboard layout")
        ctx.wait_for("the solo or party HUD takes input", lambda: ctx.takes_input(instance), 30)
        if ctx.session_ui(instance)["open"]:
            raise ctx.failure("expected closed chat before a Steam command")
        ctx.tap_key(instance, ENTER_KEY)
        ctx.wait_for("chat opens", lambda: ctx.session_ui(instance)["open"], 5)
        ctx.type_text(instance, text)
        ctx.wait_for("the chat draft matches the command", lambda: ctx.session_ui(instance)["draft"] == text, 10)
        ctx.tap_key(instance, ENTER_KEY)
        ctx.wait_for("chat closes after Enter", lambda: ctx.session_ui(instance)["open"] is False, 10)


    def invite_steam_friend(ctx, instance, friend):
        """Inviting by exact Steam name starts hosting when needed. The game must confirm the invite."""
        target = ctx.steam_status(friend)
        owner = ctx.steam_status(instance, friend=target["id"])
        name = owner.get("friend_name")
        if (not name or name != name.strip() or not owner.get("id") or not target.get("id")
                or owner["id"] == target["id"]):
            raise ctx.failure(f"Cannot uniquely address Steam friend {target['id']} from {owner['id']}")
        sent = "Steam invite sent."
        before = ctx.session_ui(instance)["system"].count(sent)
        ctx.steam_command(instance, f"/invite {name}")

        def invited():
            status = ctx.steam_status(instance)
            if status["join"]["state"] in ("refused", "ended"):
                raise ctx.failure(f"Unable to host: {status}")
            if (_steam_room(status, "hosting", owner["id"]) and status.get("in_party") is True
                    and ctx.session_ui(instance)["system"].count(sent) > before):
                return status
        return ctx.wait_for(f"Steam sends the invitation to {name}", invited, 30)


    def client_accepts_steam_invite(ctx, kind="bring", key=None):
        """Follow the real invite link and choose a displayed character. No direct connection is active."""
        host_id, guest_id = ctx.steam_accounts()
        host = ctx.invite_steam_friend("", "client")
        lobby = host["session"]["lobby"]
        ctx.client_steam_opens(f"steam://joinlobby/489830/{lobby}/{host_id}")

        def panel():
            guest = ctx.steam_status("client")
            if guest["join"]["state"] in ("refused", "ended") or guest["session"]["state"] == "failed":
                raise ctx.failure(f"Steam admission failed: {guest}")
            if guest.get("id") == guest_id and _steam_room(guest, "connected", host_id, lobby):
                return guest["join"]
            return {}

        ctx.wait_for("the invited account connects to the correct Steam lobby", panel, 60)
        picked, rows = _pick_visible(ctx, "accepts the Steam invite", panel, kind, key=key)
        appearance = ctx.makes_new_character() if kind == "new" else None
        result = ctx.wait_for("the Steam visit installs and both games show the other player",
                              lambda: ctx.steam_arrival(host_id, guest_id, lobby), 240)
        actual = result["key"]
        if kind == "new":
            if any(row["key"] == actual for row in rows):
                raise ctx.failure(f"Steam New character reused {actual}")
        elif actual != picked["key"]:
            raise ctx.failure(f"Steam admitted {actual} after choosing {picked}")
        return dict(result, appearance=appearance)


    def steam_arrival(ctx, host_id, guest_id, lobby):
        host, guest = ctx.steam_status(""), ctx.steam_status("client")
        if guest["join"]["state"] in ("refused", "ended"):
            raise ctx.failure(f"Steam admission stopped: {guest}")
        if (host.get("id") != host_id or guest.get("id") != guest_id
                or not _steam_room(host, "hosting", host_id, lobby) or not _steam_room(guest, "connected", host_id, lobby)
                or guest["join"]["state"] != "joined" or guest.get("installed") is not True
                or host.get("in_party") is not True or guest.get("in_party") is not True
                or type(host.get("world")) is not int or not host["world"] or guest.get("world") != host["world"]
                or type(host.get("player_id")) is not int or host["player_id"] != 1
                or type(guest.get("player_id")) is not int or guest["player_id"] <= 1):
            return None
        copy = _steam_copy(ctx, "", host, guest["player_id"])
        if not copy or not _steam_copy(ctx, "client", guest, host["player_id"]):
            return None
        member = host["players"][0]
        key = member.get("key")
        if (member.get("account") != guest_id or not isinstance(key, str) or len(key) != 16
                or key == "0000000000000000" or any(c not in "0123456789abcdef" for c in key)):
            raise ctx.failure(f"The host admitted the wrong Steam character: {member}")
        return dict(key=member["key"], copy=copy, timings=guest["timings"], guest_name=member["name"],
                    host_name=guest["players"][0]["name"], lobby=lobby)


    def leave_steam(ctx, instance):
        """A notice can return to the picker. Act once on each rendered Back button and once via chat."""
        buttons = {"refused": "back", "ended": "back", "choosing_character": "back-out"}
        sent = set()
        last = None

        def ended():
            nonlocal last
            status = ctx.steam_status(instance)
            room, panel = status["session"]["state"], status["join"]
            stage = panel["state"]
            last = (room, stage, panel["visible"])
            if (room == "idle" and status["in_party"] is False and panel["visible"] is False
                    and stage in ("idle", "refused", "ended")):
                return between_visits(ctx.game(instance).read_status() or {})

            if (stage in buttons and panel["visible"] and stage not in sent
                    and ctx.ui_element(instance, buttons[stage]).get("shown") is True):
                ctx.tap_key(instance, ESCAPE_KEY)
                sent.add(stage)
                return False

            # Before admission, even "receiving_world" can return to a picker where Enter selects a row.
            # steam_status includes world once the game exists and no further offer can arrive.
            if (stage in ("hosting", "joined", "receiving_world") and "world" in status
                    and room not in ("idle", "failed") and "/leave" not in sent and ctx.takes_input(instance)):
                ctx.steam_command(instance, "/leave")
                sent.add("/leave")
            return False

        ctx.wait_for(f"[{instance or 'host'}] leaves Steam and returns to solo play or the main menu", ended, 120,
                     explain=lambda: f"last room, join stage and visibility {last}, actions {sorted(sent)}")


    def save_files(ctx, instance):
        """The game's save files, by name (its prefix's Saves folder)."""
        _game = ctx.game(instance)
        saves = _game.my_games / "Saves"
        return {path.name for path in saves.glob("*.ess")} if saves.exists() else set()


    def expect_plays(ctx, key, name=None):
        """The client plays the character of `key` in the host's save (its record there under that key, `name` if given)."""
        record = ctx.player_record("client")
        if record["key"] != key or (name and record["name"] != name):
            raise ctx.failure(f"[client] plays {record['name']} as {record['key']}, not {name or ''} as {key}")
        ctx.wait_for(f"[host] keeps the client's character under {key}", lambda: key in ctx.kept_records(""), 20)


    def scan_saves(ctx, instance):
        """The main menu's scan of every save (harness scan_saves: PopulateSaveList 35760, as Continue runs it), as a
        player coming from the main menu has had: the Journal's character map then knows every playthrough in the
        folder. The characters it saw."""
        def scan():
            reply = ctx.player_command(instance, {"cmd": "scan_saves"})
            return None if reply.get("pending") is True else reply

        reply = ctx.wait_for("the save worker finishes and Skyrim scans its catalogue", scan, 30)
        ids = reply.get("characters")
        if not isinstance(ids, list) or any(type(c) is not int or not 0 <= c <= 0xFFFFFFFF for c in ids):
            raise ctx.failure(f"Invalid save catalogue: {reply}")
        return {"characters": sorted({f"{c:08X}" for c in ids})}


    def journal_character_rows(ctx, instance):
        """The player opens Load, then the Journal's Character Selection (T, quest_journal.swf SystemPage): each row's
        character id (4294967295 for Show all saves) and how many saves the Load list showed first (None when the
        Journal went straight to the characters), the Journal then closed again."""
        rows, saves = [], None
        try:
            value = JoinActions.open_journal_load(ctx, instance)
            ctx.wait_for("the load list or the character list opens", lambda: value("iCurrentState") in (1, 17), 10)
            if value("iCurrentState") == 1:
                try:  # its rows come after the same save-thread scan
                    ctx.wait_for("the save rows arrive", lambda: int(value("SaveLoadListHolder.List_mc.entryList.length") or 0), 3)
                except TestFailure:
                    pass
                saves = int(value("SaveLoadListHolder.List_mc.entryList.length") or 0)
                ctx.tap_key(instance, 0x14)  # T: Character Selection
            ctx.wait_for("the character list opens", lambda: value("iCurrentState") == 17, 10)
            # The rows come after a save-thread scan (52882: 0x50000008, then 52890); vanilla always has Show all saves.
            length = lambda: int(value("SaveLoadListHolder.List_mc.entryList.length") or 0)
            try:
                ctx.wait_for("the character rows arrive", length, 5)
            except TestFailure:
                pass
            rows = [int(value(f"SaveLoadListHolder.List_mc.entryList.{i}.id")) & 0xFFFFFFFF
                    for i in range(int(value("SaveLoadListHolder.List_mc.entryList.length") or 0))]
        finally:
            _close_journal(ctx, instance)
        return {"rows": [f"{row:08X}" for row in rows], "saves": saves}


    def current_character(ctx, instance):
        """Read Skyrim's current save catalogue pair and the flag used for the next save name."""
        reply = ctx.player_command(instance, {"cmd": "current_character"})
        character = reply.get("character")
        if (type(character) is not int or not 0 <= character <= 0xFFFFFFFF
                or type(reply.get("modded")) is not bool or type(reply.get("game_modded")) is not bool):
            raise ctx.failure(f"Invalid save character: {reply}")
        return {"character": f"{character:08X}", "modded": reply["modded"], "game_modded": reply["game_modded"]}


    def press_key(ctx, instance, scan, sample=None):
        """The player presses and releases a keyboard key (DirectInput scan code), through the game's input dispatch.
        Returns sample() as read right before the key-down."""
        ctx.wait_for(f"[{instance or 'host'}] the game takes input", lambda: ctx.takes_input(instance), 10)
        seen = sample() if sample else None
        ctx.player_command(instance, {"cmd": "key", "scan": scan, "down": True})
        ctx.held_a_frame(instance)
        ctx.player_command(instance, {"cmd": "key", "scan": scan, "down": False})
        return seen


    def make_host_quicksave(ctx):
        return JoinActions.make_quicksave(ctx, "")


    def make_quicksave(ctx, instance):
        _game = ctx.game(instance)
        before = ctx.save_files(instance)
        # The engine saves no game while its player is down (CanSaveGame 35734): a refusal shows no file.
        pressed = ctx.press_key(instance, QUICKSAVE_KEY, sample=lambda: {
            who: ctx.death_state(who).get("down") for who in ("host", "guest")})

        def written():
            names = [name for name in ctx.save_files(instance) - before if name.casefold().startswith("quicksave")]
            if len(names) > 1:
                raise ctx.failure(f"Multiple new quicksaves after F5: {names}")
            return names[0] if names else None

        name = ctx.wait_for(f"[{instance or 'host'}] the quicksave appears", written, 15, _game=_game,
                            explain=lambda: {"down at the press": pressed})
        path = _game.my_games / "Saves" / name
        ctx.wait_for("the quicksave and co-save finish writing", ctx.saves_written(path), 15, _game=_game)
        return path


    @contextmanager
    def guest_receives_save(ctx):
        """Begin before the host writes. The guest may finish verifying before the file wait returns."""
        visit = _party_visit(ctx)
        before = _save_sync(ctx, visit)
        yield visit

        def verified():
            now = _save_sync(ctx, visit)
            return now["ahead"] > before["ahead"] and now["ahead_bytes"] > before["ahead_bytes"]

        ctx.wait_for("the guest verifies the host's save during play", verified, 60,
                     explain=lambda: f"before {before}, guest {_save_sync(ctx, visit)}")


    def host_loads_party(ctx, quick, menu=False):
        """The host's chosen save rolls back the whole party, keeping each character and saved place. Chosen by name or
        in the Load menu, a newer save exists: the chosen one loads, not the latest."""
        saved = {instance: ctx.player_record(instance) for instance in ("", "client")}
        if not all(row.get("key") for row in saved.values()) or saved[""]["key"] == saved["client"]["key"]:
            raise ctx.failure("Expected two distinct character keys before saving the party")
        guest_level = saved["client"]["level"]
        ctx.console_on("", "set gamehour to 12")
        ctx.wait_for("both games reach noon before saving",
                     lambda: all(abs(ctx.calendar(who).get("hour", 24) - 12) < 0.1 for who in saved), 10)
        positions = {instance: ctx.player_rests(instance) for instance in saved}
        # Distinct equipment exposes a guest left wearing the host's magic after the load.
        magic = saved["client"]["magic"]
        spell = next(s for s in (FLAMES, HEALING) if magic["left"] != f"0:{s:X}")
        shout = next(s for s in (UNRELENTING_FORCE, STORM_CALL) if magic["shout"] != f"0:{s:X}")
        ctx.console_on("", f"player.equipspell {spell:X} left")
        ctx.console_on("", f"player.addshout {shout:X}")
        ctx.console_on("", f"player.equipshout {shout:X}")
        host = ctx.player_record("")["magic"]
        if (host["left"], host["shout"]) != (f"0:{spell:X}", f"0:{shout:X}"):
            raise ctx.failure(f"[host] did not ready {spell:X} and {shout:X} for the save: {host}")
        with ctx.guest_receives_save() as previous:
            if quick or menu:
                chosen = ctx.make_host_quicksave()
            else:
                chosen = ctx.save_game("", f"HostLoadSelected_{int(time.time())}")
                ctx.wait_for("the chosen save and its co-save are written", ctx.saves_written(chosen), 15)
        ctx.moves_past_save(guest_level)
        if menu:
            # A newer row above it, saved as a player saves: a console save's bare name is another playthrough's and
            # a second quicksave replaces the first (save-game.md, "The Load menu's rows").
            ctx.journal_new_save("")
        elif not quick:
            # A later save catches loading the latest (PreviousSave()) instead of the chosen one.
            newer = ctx.save_game("", f"HostLoadNewer_{int(time.time())}")
            ctx.wait_for("the newer save is written", ctx.saves_written(newer), 15)
        if quick:
            ctx.press_key("", QUICKLOAD_KEY)
        elif menu:
            ctx.load_latest_from_menu("", row=1)
        else:
            ctx.run_console(f"load {chosen.stem}", timeout=195, _game=ctx.host)

        restored = _party_visit(ctx, previous)
        transfer = _save_sync(ctx, restored)
        if not transfer["reused"] or transfer["retried"] or transfer["prefix"] or transfer["world_bytes"]:
            raise ctx.failure(f"Guest did not reuse the verified save {chosen.name} in {restored}: {transfer}")
        ctx.party_restored(guest_level)
        for instance, expected in saved.items():
            now = ctx.player_record(instance)
            for field in ("key", "name", "level"):
                if now[field] != expected[field]:
                    raise ctx.failure(f"[{instance or 'host'}] {chosen.name} restored {field} {now[field]!r}, "
                                      f"expected {expected[field]!r}")
            equipped = magic if instance else host
            if now["magic"] != equipped:
                raise ctx.failure(f"[{instance or 'host'}] restored magic {now['magic']}, expected {equipped}")
            if distance(at := ctx.my_position(instance), positions[instance]) > 100:
                raise ctx.failure(f"[{instance or 'host'}] did not return to its saved place: at "
                                  f"{[round(v) for v in at]}, saved at {[round(v) for v in positions[instance]]}")


    def player_rests(ctx, instance, frames=5, timeout=10):
        """That game's player has not moved for `frames` game frames; where it rests."""
        seen = {}
        def rests():
            frame, at = ctx.game_frame(instance), ctx.my_position(instance)
            if "at" not in seen or distance(at, seen["at"]) >= 1:
                seen.update(frame=frame, at=at)
            return frame >= seen["frame"] + frames and (at,)
        return ctx.wait_for(f"[{instance or 'host'}] rests where it stands", rests, timeout)[0]


    def moves_past_save(ctx, guest_level):
        """The party plays on beyond a save made at noon: later hour, the guest a level up."""
        ctx.console_on("client", f"player.setlevel {guest_level + 1}")
        ctx.console_on("", "set gamehour to 17")

        def advanced():
            guest = ctx.game_state("client")
            return (guest.get("level") == guest_level + 1 and guest.get("time", {}).get("hour", 0) > 16
                    and ctx.calendar("").get("hour", 0) > 16)
        ctx.wait_for("both clocks and the guest's level advance past the chosen save", advanced, 10)


    def party_restored(ctx, guest_level):
        """Both games are back in the noon save with the guest's saved level, show each other, keep updating and can
        spawn a fresh actor."""
        def restored():
            return all(ctx.game_state(instance).get("online") and
                       abs(ctx.game_state(instance).get("time", {}).get("hour", 24) - 12) < 0.3
                       for instance in ("", "client")) and ctx.player_record("client")["level"] == guest_level
        ctx.wait_for("the whole party loads and rejoins in the saved world", restored, 120)
        ctx.wait_for("both games show their restored characters", ctx.both_see_each_other, 30)
        frames = {instance: ctx.game_frame(instance) for instance in ("", "client")}
        ctx.wait_for("both games keep updating after restoration",
                 lambda: all(ctx.game_frame(instance) > frame + 180 for instance, frame in frames.items()), 15)
        ctx.remove_host_npc(ctx.spawn_beside_host("0001A696"))
        if ctx.player_record("client")["level"] != guest_level:
            raise ctx.failure("the guest did not load its saved character: its later level survived")


    def open_journal_load(ctx, instance):
        """The player opens the Journal's System tab and presses Load; the System page's menu variables."""
        value = lambda field: ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + field)
        ctx.tap_key(instance, ESCAPE_KEY)
        ctx.wait_for("the journal opens", lambda: "Journal Menu" in ctx.menus(instance), 5)
        ctx.move_cursor(instance, (910, 100))
        ctx.click(instance)
        ctx.wait_for("the system tab opens", lambda: ctx.menu_var(instance, "Journal Menu", JOURNAL_ROOT + ".iCurrentTab") == 2, 5)
        ctx.move_cursor(instance, (700, 300))
        for _ in range(12):
            selected = value("CategoryList.selectedIndex")
            if value(f"CategoryList.entryList.{int(selected)}.text") == "$LOAD":
                break
            ctx.tap_key(instance, DOWN_KEY)
            ctx.wait_for("the category highlight moves", lambda: value("CategoryList.selectedIndex") != selected, 5)
        else:
            raise ctx.failure("Load is absent from the system menu")
        ctx.tap_key(instance, 0x12)  # E, the menu's Accept action
        return value


    def confirm_overwrite(ctx, instance, value, verify):
        ctx.wait_for("the overwrite confirmation opens", lambda: value("iCurrentState") == 2, 5)
        # The list can enter state 2 before its prompt starts accepting confirmation.
        ctx.move_cursor(instance, (683, 561))
        ctx.held_a_frame(instance)
        if value("iCurrentState") != 2:
            raise ctx.failure("The overwrite prompt changed")
        verify(value("SaveLoadListHolder.List_mc.entryList.length"))
        ctx.hold_key(instance, "Return", 0.16)


    def journal_new_save(ctx, instance, *, verify_overwrite=None, only_new=False):
        """The player opens the Journal's System, Save and picks New Save, as a player saves (the engine names it:
        MakeSaveName 35749). The save written (.ess), or None when none was (a guest's refused)."""
        folder = ctx.save_file(instance, "menus").parent
        before = {p.name: p.stat().st_mtime_ns for p in folder.glob("*.ess")}
        value = lambda field: ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + field)
        try:
            ctx.tap_key(instance, ESCAPE_KEY)
            ctx.wait_for("the journal opens", lambda: "Journal Menu" in ctx.menus(instance), 5)
            ctx.move_cursor(instance, (910, 100))
            ctx.click(instance)
            ctx.wait_for("the system tab opens", lambda: ctx.menu_var(instance, "Journal Menu", JOURNAL_ROOT + ".iCurrentTab") == 2, 5)
            ctx.move_cursor(instance, (700, 300))
            for _ in range(12):
                selected = value("CategoryList.selectedIndex")
                if value(f"CategoryList.entryList.{int(selected)}.text") == "$SAVE":
                    break
                ctx.tap_key(instance, DOWN_KEY)
                ctx.wait_for("the category highlight moves", lambda: value("CategoryList.selectedIndex") != selected, 5)
            else:
                raise ctx.failure("Save is absent from the system menu")
            ctx.tap_key(instance, ACTIVATE_KEY)
            ctx.wait_for("the save list opens", lambda: value("iCurrentState") == 1 and
                         value("SaveLoadListHolder.List_mc.entryList.length"), 10)
            ctx.move_cursor(instance, (700, 150))
            row = 1 if verify_overwrite else 0
            for _ in range(40):
                selected = value("SaveLoadListHolder.List_mc.selectedIndex")
                if selected == row:
                    break
                ctx.tap_key(instance, DOWN_KEY if selected < row else UP_KEY)
                ctx.wait_for("the save highlight moves", lambda: value("SaveLoadListHolder.List_mc.selectedIndex") != selected, 5)
            else:
                raise ctx.failure(f"couldn't select save row {row}")
            if only_new and value("SaveLoadListHolder.List_mc.entryList.length") != 1:
                raise ctx.failure("Expected only New Save in the Journal")
            if verify_overwrite:
                verify_overwrite(value("SaveLoadListHolder.List_mc.entryList.length"))
            ctx.tap_key(instance, ACTIVATE_KEY)
            if verify_overwrite:
                JoinActions.confirm_overwrite(ctx, instance, value, verify_overwrite)
            if instance:
                return None
            ctx.wait_for("the journal closes on a successful save", lambda: "Journal Menu" not in ctx.menus(instance),
                         8, explain=lambda: (ctx.menus(instance), value("iCurrentState")))
            saved = ctx.wait_for("the host's journal writes its save", lambda: next((p for p in folder.glob("*.ess")
                                 if before.get(p.name) != p.stat().st_mtime_ns), None), 15,
                                 explain=lambda: (ctx.menus(instance), value("iCurrentState"),
                                                  ctx.player_command(instance, {"cmd": "status"})["session"].get("save_refusals")))
            ctx.wait_for("the journal's save and co-save finish", ctx.saves_written(saved), 15)
            return saved
        finally:
            if instance:
                _close_journal(ctx, instance)


    def journal_load_list(ctx, instance):
        """The Journal's Load list as the player sees it, newest first (52894): each row's text and kind ("QUICK", or
        the save's number), the Journal then closed again."""
        names = []
        try:
            value = JoinActions.open_journal_load(ctx, instance)
            ctx.wait_for("the load list opens", lambda: value("iCurrentState") in (1, 17), 10)
            if value("iCurrentState") == 1:
                entry = "SaveLoadListHolder.List_mc.entryList"
                ctx.wait_for("the save rows arrive", lambda: int(value(entry + ".length") or 0), 5)
                names = [{field: value(f"{entry}.{i}.{field}") for field in ("text", "fileNum")}
                         for i in range(int(value(entry + ".length") or 0))]
        finally:
            _close_journal(ctx, instance)
        return {"rows": names}


    def load_latest_from_menu(ctx, instance, row=0):
        """The player opens System, Load, selects the newest save (or the `row`th below it) and confirms through menu
        input."""
        value = JoinActions.open_journal_load(ctx, instance)
        # With no save of this character the Journal shows the character list (state 17): E takes the first.
        ctx.wait_for("the load list opens", lambda: value("iCurrentState") in (1, 17), 10)
        if value("iCurrentState") == 17:
            ctx.tap_key(instance, 0x12)
        ctx.wait_for("the load list opens", lambda: value("SaveLoadListHolder.List_mc.entryList.length") and value("iCurrentState") == 1, 10)
        ctx.move_cursor(instance, (700, 150))
        for _ in range(40):
            selected = value("SaveLoadListHolder.List_mc.selectedIndex")
            if selected == row:
                break
            ctx.tap_key(instance, DOWN_KEY if selected < row else UP_KEY)
            ctx.wait_for("the save highlight moves", lambda: value("SaveLoadListHolder.List_mc.selectedIndex") != selected, 5)
        else:
            raise ctx.failure(f"couldn't select save row {row}")
        ctx.tap_key(instance, 0x12)
        ctx.wait_for("the load confirmation opens", lambda: value("iCurrentState") == 2, 5)
        ctx.move_cursor(instance, (700, 560))  # the confirmation's Yes button
        ctx.click(instance)


    def player_record(ctx, instance):
        """The game's player's character as the join flow reads it (harness `player_record`): key, name, level, perks..."""
        return ctx.player_command(instance, {"cmd": "player_record"})["record"]


    def kept_records(ctx, instance):
        """{key: record} of the characters the game keeps (its loaded save's, and on a host its guests')."""
        return {record["key"]: record for record in ctx.player_command(instance, {"cmd": "records"})["records"]}


    def session_port(ctx):
        host = ctx.host.read_status() or {}
        port = host.get("session", {}).get("port")
        if not playing_as(host, guest=False) or type(port) is not int or not 1 <= port <= 65535:
            raise ctx.failure("[host] no ready local session")
        return port


    def joins_with_world(ctx, what, timeout=240, make_character=False, *, expected=None):
        """Bring the loaded character or accept the first menu row. An expected kind and key only check the result."""
        ctx.finishes_join(what, timeout, attempt=_begin_join(ctx), make_character=make_character, expected=expected)


    def finishes_join(ctx, what, timeout=240, *, attempt=None, make_character=False, expected=None, customize=False):
        """Follow one admission through the creator, installation and arrival in the host's current world."""
        created_name = appearance = None

        def ready():
            guest, join = _observe_join(ctx, attempt)
            menus = guest.get("menus")
            if join.get("state") == "creating_character" and not created_name:
                if not make_character:
                    raise ctx.failure(f"[guest] {what} opened the creator instead of an existing character")
                return "creator" if isinstance(menus, list) and _creator_ready(ctx, menus) else None
            if (join.get("state") != "joined" or join.get("joining") is not False
                    or not playing_as(guest, guest=True) or guest["session"].get("transfer") is not True
                    or not isinstance(menus, list)
                    or {"Main Menu", "Loading Menu", "Fader Menu", RACE_MENU}.intersection(menus)):
                return None
            host = ctx.host.read_status() or {}
            world = guest["session"].get("world")
            port = guest["session"].get("port")
            if (playing_as(host, guest=False) and port and host["session"].get("port") == port
                    and type(world) is int and world > 0 and host["session"].get("world") == world):
                _check_pick(ctx, join.get("picked"), expected, created_name)
                return "joined"

        if ctx.wait_for(f"[guest] {what} in the host's world", ready, timeout) == "creator":
            if customize:
                appearance = ctx.makes_new_character()
                created_name = NEW_CHARACTER_NAME
            else:
                created_name = "Courier"
                ctx.finishes_race_menu(f"{what} and names a new character", created_name)
            ctx.wait_for(f"[guest] {what} with the new character", ready, timeout)
        ctx.wait_for("Each game shows the other player", ctx.both_see_each_other, 60)
        ctx.wait_for(f"[guest] {what} with the host's weather and calendar", lambda: not ctx.world_sync_problems(), 30)
        ctx.wait_for(f"[guest] {what} once the fade is over",
                     lambda: "Fader Menu" not in ctx.menus("client"), 15)
        ctx.apply_pack_world_memcap(_game=ctx.guest)
        return appearance


    def picker_rows(ctx, instance="client"):
        """The join panel's character picker: [{"kind": kept|mine|bring|new, "key", "name", "level"}]."""
        return ctx.join_status(instance).get("characters") or []


    def joins_picking(ctx, what, kind, name=None, timeout=240, key=None):
        """Pick a row through the game's input dispatch, then verify the installed character."""
        attempt = _begin_join(ctx, choose=True)
        picked, rows = _pick_visible(ctx, what, lambda: _observe_join(ctx, attempt)[1], kind, name, key)
        ctx.finishes_join(what, timeout, attempt=attempt, make_character=kind == "new", expected=picked)
        return rows


    def joins_creating(ctx, what):
        """Create a distinct character even when this account already has local or kept characters."""
        attempt = _begin_join(ctx, choose=True)
        picked, rows = _pick_visible(ctx, what, lambda: _observe_join(ctx, attempt)[1], "new")
        appearance = ctx.finishes_join(what, attempt=attempt, make_character=True, expected=picked, customize=True)
        key = ctx.player_record("client")["key"]
        if any(row["key"] == key for row in rows):
            raise ctx.failure(f"[guest] New character reused an offered key {key}")
        return appearance


    def restart_client_at_main_menu(ctx, *, steam=False):
        """The client's game starts again and stays at the main menu (no save loaded), as a friend's game before joining."""
        _game = ctx.game('client')
        ctx.stop_game(_game=_game)
        if not steam:
            ctx.wait_for("[host] drops the guest whose game ended",
                         lambda: (host := ctx.game_state("")).get("hosting") is True and host.get("players") == [],
                         40, _game=_game)
        _game = ctx.game('client')
        ctx.launch(argparse.Namespace(cell=None, save=None, main_menu=True, boot_timeout=BOOT_TIMEOUT, world_timeout=WORLD_TIMEOUT),
               ctx.new_run_dir("main-menu"), _game=_game)


    def race_panel(ctx, field):
        return ctx.menu_var("client", RACE_MENU, f"{RACE_PANELS}.{field}")


    def race_menu_state(ctx):
        """What the guest's race menu shows: the menus, the open category, the highlights, the panel's pending race
        change (RaceSexPanels.UpdateInterval, -1 none), its loading icon, its movie's pointer and the cursor."""
        var = lambda path: ctx.menu_var("client", RACE_MENU, path)
        return (f"menus {sorted(ctx.menus('client'))}, category {ctx.race_panel('_CategoriesList.selectedIndex')}"
                f" ({ctx.race_panel('_CategoriesList.selectedEntry.text')}), race {ctx.race_panel('_SubList1.selectedIndex')},"
                f" slider {ctx.race_panel('_SubList2.selectedIndex')}, pending {var('_global.RaceSexPanels.UpdateInterval')},"
                f" loading {var(f'{RACE_BASE}.LoadingIconInstance._visible')}, arrow {var(f'{RACE_BASE}.RightClickInstance.state')},"
                f" pointer {ctx.race_pointer()}, cursor {ctx.game_state('client').get('cursor')}")


    def race_pointer(ctx):
        """Where the race menu's movie has the mouse (window pixels)."""
        return tuple(ctx.menu_var("client", RACE_MENU, f"_root._{axis}mouse") for axis in "xy")


    def clicks_race_tab(ctx, back=False):
        """The guest's player clicks the race menu's next-category arrow (back: the previous one's). The menu's movie
        can miss the cursor's move (RaceSexMenu 52387): a press away from its pointer only brings it, so then the player
        clicks again (docs/re/systems/race-menu.md)."""
        target, arrow = (BACK_TAB, "LeftClickInstance") if back else (BODY_TAB, "RightClickInstance")
        ctx.move_cursor("client", target)
        on_arrow = lambda: all(v is not None and abs(v - t) <= 2 for v, t in zip(ctx.race_pointer(), target))
        state = lambda: ctx.menu_var("client", RACE_MENU, f"{RACE_BASE}.{arrow}.state")
        for _ in range(2):
            ctx.player_command("client", {"cmd": "mouse", "button": 0, "down": True})
            try:
                ctx.wait_for("[client] the race menu's pointer is on the arrow", on_arrow, 5, explain=ctx.race_menu_state)
                pressed = ctx.wait_for(f"[client] the race menu's {arrow} state reads", state, 5, explain=ctx.race_menu_state) == "down"
            finally:
                ctx.player_command("client", {"cmd": "mouse", "button": 0, "down": False})
            if pressed:
                return
        raise ctx.failure(f"[client] the race menu's {arrow} took no press with the pointer on it ({ctx.race_menu_state()})")


    def press_until(ctx, what, code, done, presses=12):
        """The client's player presses the key until done() holds, each press waiting for the menu to move."""
        for _ in range(presses):
            if done():
                return
            before = done.watch()
            ctx.tap_key("client", code)
            ctx.wait_for(f"[client] {what}: the menu takes the press", lambda: done.watch() != before, 5)
        if not done():
            raise ctx.failure(f"[client] {what}: not reached after {presses} presses")


    def race_category(ctx, index):
        """The client's player clicks the next category's tab until category `index` is open."""
        for _ in range(8):
            before = ctx.race_panel("_CategoriesList.selectedIndex")
            if before == index:
                return
            ctx.clicks_race_tab()
            ctx.wait_for(f"[client] the race menu opens its next category (for {index})",
                     lambda: ctx.race_panel("_CategoriesList.selectedIndex") != before, 10, explain=ctx.race_menu_state)
        raise ctx.failure(f"[client] the race menu never opened category {index}")


    def race_option(ctx, text):
        """The client's player moves the highlight down to the open category's option `text`."""
        ctx.press_until(f"{text} is highlighted", DOWN_KEY, Watch(ctx, lambda: ctx.race_panel("_SubList2.selectedEntry.text"), lambda t: t == text))


    def slides_until(ctx, what, done):
        """The client's player moves the highlighted slider right until done() holds of the engine's data."""
        ctx.press_until(what, MENU_RIGHT_KEY, Watch(ctx, lambda: ctx.race_panel("_SubList2.SelectedEntry.SliderInstance.position"), lambda _: done()))


    def styles_character(ctx):
        """In the race menu the client's player picks a war paint and its colour, a nose height, an eye colour, a hair style
        and a hair colour, each press waiting on the engine's data (the tints, the base's face section)."""
        face = lambda: ctx.form_save("client", 0x14, base=True, flags=NPC_FACE)["data"]
        paint = lambda: next(((t["name"], t["color"]) for t in ctx.player_record("client")["tints"]
                              if t["type"] == WAR_PAINT_TINT and t["alpha"] > 0), None)
        ctx.race_category(HEAD_CATEGORY)
        ctx.race_option("War Paint")
        ctx.slides_until("a war paint is on", lambda: paint() is not None)
        worn = paint()
        ctx.race_option("War Paint Color")
        ctx.slides_until("the war paint takes a colour", lambda: paint() not in (None, worn))
        for category, option in ((FACE_CATEGORY, "Nose Height"), (EYES_CATEGORY, "Eye Color"), (HAIR_CATEGORY, "Hair"),
                                 (HAIR_CATEGORY, "Hair Color")):
            ctx.race_category(category)
            ctx.race_option(option)
            was = face()
            ctx.slides_until(f"the {option.lower()} changes", lambda: face() != was)


    def finishes_race_menu(ctx, what, name):
        """The client's player finishes the race menu and names the character."""
        ctx.tap_key("client", RACE_MENU_DONE_KEY)
        ctx.clicks_box_button(what, FINISH_NAMING_OK)
        ctx.wait_for("[client] the name box takes text", lambda: ctx.input_state("client")["text_entry"] > 0, 10)
        ctx.player_command("client", {"cmd": "char", "text": name})
        ctx.move_cursor("client", NAME_ACCEPT)
        ctx.click("client")


    def tint_key(ctx, tint):
        return tint["name"], tint["color"], round(tint["alpha"], 3)


    def copy_face_differences(ctx, copy):
        """How the host's copy's head differs from the client's player's: painted with other tints than the client's head
        shows ("" when none)."""
        guest = ctx.player_command("client", {"cmd": "session_face", "actor": 0x14})
        face = ctx.player_command("", {"cmd": "session_face", "actor": copy})
        if face["painted"] is not True:
            return f"the copy {copy:X} has no painted head texture"
        shows = sorted(map(ctx.tint_key, guest["tints"]))
        painted = sorted(map(ctx.tint_key, face["tints"]))
        if painted == shows:
            return ""
        lacks, extra = sorted(set(shows) - set(painted))[:4], sorted(set(painted) - set(shows))[:4]
        return f"{len(painted)} tints painted, the client shows {len(shows)}; lacks {lacks}, also {extra}"


    def waits_until_same(ctx, what, differences, timeout):
        """Waits until differences() is "", failing with the last ones it found."""
        last = [""]

        def same():
            last[0] = differences()
            return not last[0]
        try:
            ctx.wait_for(what, same, timeout)
        except TestFailure:
            raise ctx.failure(f"{what}: {last[0]}") from None


    def copy_looks_differences(ctx, copy):
        """Where the host's copy of the client's player looks otherwise: its base's save bytes and its head's tints."""
        return "; ".join(filter(None, [ctx.copy_base_differences(copy), ctx.copy_face_differences(copy)]))


    def clicks_box_button(ctx, what, button):
        ctx.wait_for(f"[client] {what}: the box is up", lambda: "MessageBoxMenu" in ctx.menus("client"), 30)
        ctx.move_cursor("client", (button[0], button[1] + 80))
        ctx.move_cursor("client", button)
        ctx.click("client")
        ctx.wait_for(f"[client] {what}: the box is closed", lambda: "MessageBoxMenu" not in ctx.menus("client"), 10)


    def selects_race(ctx, race, identity):
        """Up through the race list until the engine wears `race`. Each press must move the list's highlight (the menu took
        it), then the engine must put that race on (it loads the race's body behind the fade)."""
        for _ in range(12):
            if identity().get("race") == race:
                return
            index, worn = ctx.race_panel("_SubList1.selectedIndex"), identity().get("race")
            ctx.tap_key("client", UP_KEY)
            ctx.wait_for("[client] the race list takes the press", lambda: ctx.race_panel("_SubList1.selectedIndex") != index, 5,
                         explain=ctx.race_menu_state)
            ctx.wait_for("[client] the engine puts on the highlighted race", lambda: identity().get("race") != worn, 15)
        raise ctx.failure(f"[client] race {race:X} not reached after 12 presses")


    def makes_new_character(ctx, race=KHAJIIT_RACE):
        """Customize and name the creator opened by joining, without manual New Game or startup prompts."""
        ctx.wait_for("[client] joining opens character creation", lambda: _creator_ready(ctx, ctx.menus("client")), 90)
        identity = lambda: ctx.player_snapshot("client").get("identity") or {}
        ctx.selects_race(race, identity)
        ctx.clicks_race_tab()
        ctx.wait_for("[client] the Body category is open", lambda: ctx.race_panel("_CategoriesList.selectedIndex") == BODY_CATEGORY, 10,
                     explain=ctx.race_menu_state)
        ctx.press_until("female", MENU_RIGHT_KEY, Watch(ctx, lambda: identity().get("female"), bool))
        ctx.styles_character()
        # Naming resumes joining immediately: capture the chosen face before confirming it.
        made = identity()
        sections = {flag: ctx.form_save("client", 0x14, base=True, flags=flag)["data"]
                    for flag in (NPC_FACE, NPC_RACE, 0x1000000)}
        tints = ctx.player_record("client")["tints"]
        ctx.finishes_race_menu("finishes and names the character", NEW_CHARACTER_NAME)
        made["name"] = NEW_CHARACTER_NAME
        return made, sections, tints


    def section_shown(ctx, data):
        """A save section's hex in a failure: whole when short."""
        return data if len(data) <= 128 else f"{len(data) // 2} bytes"


    def unpadded_skills(ctx, data):
        """The skills section's hex without the bytes TESNPC::SaveGame (24777) never fills: it builds the 52 bytes on its
        stack and leaves 0x2A-0x2B and 0x31-0x33 as they were, so each save has other garbage there."""
        raw = bytearray(bytes.fromhex(data))
        for offset in (*range(0x2A, 0x2C), *range(0x31, 0x34)):
            if offset < len(raw):
                raw[offset] = 0
        return raw.hex()


    def copy_base_differences(ctx, copy):
        """Where the host's copy's base saves other bytes than the client's player's base, section by section of the client's
        recorded change flags ("" when none). The race section only by its race: a copy's base has no original race
        (TESNPC::Create clears it for facegen). The factions section as the engine reads them, base and reference."""
        recorded = ctx.form_save("client", 0x14, base=True)["flags"]
        own = {1 << bit: ctx.form_save("client", 0x14, base=True, flags=1 << bit)["data"] for bit in range(32) if recorded & (1 << bit)}
        theirs = {flag: ctx.form_save("", copy, base=True, flags=flag)["data"] for flag in own}
        if NPC_RACE in own:
            own[NPC_RACE], theirs[NPC_RACE] = own[NPC_RACE][:8], theirs[NPC_RACE][:8]
        if NPC_SKILLS in own:
            own[NPC_SKILLS], theirs[NPC_SKILLS] = ctx.unpadded_skills(own[NPC_SKILLS]), ctx.unpadded_skills(theirs[NPC_SKILLS])
        if NPC_FACTIONS in own:
            # A created base's faction writes go to its reference (37677, ExtraFactionChanges): read both, as the engine.
            own[NPC_FACTIONS], theirs[NPC_FACTIONS] = ctx.factions_of("client", 0x14), ctx.factions_of("", copy)
        return ", ".join(f"{flag:#x} ({ctx.section_shown(own[flag])} -> {ctx.section_shown(theirs[flag])})" for flag in own if theirs[flag] != own[flag])


    def factions_of(ctx, instance, actor):
        """The actor's factions as the engine reads them (harness `factions`): its base's list overridden by its
        reference's changes, a rank of -1 leaving one. {faction: rank}."""
        factions = {}
        for row in sorted(ctx.player_command(instance, {"cmd": "factions", "actor": actor})["factions"],
                          key=lambda row: row["reference"]):
            factions[row["faction"]] = row["rank"]
        return {faction: rank for faction, rank in factions.items() if rank >= 0}


    def input_state(ctx, instance):
        return ctx.player_command(instance, {"cmd": "input_state"})


    def client_copy_looks_differences(ctx):
        """copy_looks_differences of the host's copy of the client's player, once the host shows one."""
        _game = ctx.game('')
        copy = next(iter(ctx.other_players(_game=_game)), None)
        return ctx.copy_looks_differences(copy) if copy else "the host shows no copy of the client"

