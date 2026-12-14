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
from .session import host_alone
from ..checks import Missing, join, visits
from ..checks.session import differences, field
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from ..game import between_visits, playing_as
from ..comparisons import distance
from ..objects import Watch


# UiInput handles physical arrows. Skyrim's UP_KEY/DOWN_KEY menu bindings are W/S.
PICK_UP, PICK_DOWN = 0xC8, 0xD0


JOURNAL_LIST = "SaveLoadListHolder.List_mc."


def _close_journal(ctx, instance):
    """Back through one observed page per key."""
    def page():
        return ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + "iCurrentState")

    def read():
        opened = "Journal Menu" in ctx.menus(instance)
        return dict(open=opened, page=page() if opened else None)

    for _ in range(4):
        before = read()
        if not before["open"]:
            break
        if before["page"] is None:
            raise Inconclusive("Journal page unreadable before backing out")
        ctx.tap_key(instance, TAB_KEY if before["page"] == 0 else ESCAPE_KEY)
        until(ctx, "the Journal closes or backs out one page", read,
              lambda row: ["page unchanged"] if row["open"] and field(row, "page") == before["page"] else [], 5)
    ctx.wait_for("control returns after closing the Journal", lambda: ctx.takes_input(instance), 10)


def _journal_category(ctx, instance, category):
    def value(path):
        return ctx.menu_var(instance, "Journal Menu", JOURNAL_SYSTEM + path)

    ctx.tap_key(instance, ESCAPE_KEY)
    ctx.wait_for("the journal opens", lambda: "Journal Menu" in ctx.menus(instance), 5)
    ctx.move_cursor(instance, (910, 100))
    ctx.click(instance)
    until(ctx, "the system tab opens", lambda: ctx.menu_var(instance, "Journal Menu", JOURNAL_ROOT + ".iCurrentTab"),
          lambda tab: [] if tab == 2 else [f"current tab {tab}"], 5)
    ctx.move_cursor(instance, (700, 300))
    for _ in range(12):
        selected = value("CategoryList.selectedIndex")
        if not join.index(selected):
            raise Inconclusive(f"Unreadable Journal category {selected}")
        text = value(f"CategoryList.entryList.{int(selected)}.text")
        if not isinstance(text, str):
            raise Inconclusive(f"Unreadable category label at {selected}")
        if text == category:
            ctx.tap_key(instance, ACTIVATE_KEY)
            return value
        ctx.tap_key(instance, DOWN_KEY)
        until(ctx, "the category highlight moves", lambda: value("CategoryList.selectedIndex"),
              lambda now: join.highlight_problems(now, selected), 5)
    raise ctx.failure(f"{category} is absent from the system menu")


def _journal_page(ctx, value, *pages):
    return until(ctx, f"Journal opens page {pages}", lambda: value("iCurrentState"),
                 lambda page: [] if page in pages else [f"current state {page}"], 10)


def _journal_length(ctx, value, page, seconds):
    """The save thread populates an initially empty page. Only an observed zero can prove refusal."""
    class EmptyPage(Exception):
        pass

    label = "the save rows arrive" if page == 1 else "the character rows arrive"
    last = None

    def populated():
        nonlocal last
        last = dict(page=value("iCurrentState"), length=value(JOURNAL_LIST + "entryList.length"))
        if last["page"] == page and join.index(last["length"]):
            return int(last["length"])

    def deadline():
        if last and last["page"] == page and join.index(last["length"]) and last["length"] == 0:
            raise EmptyPage
        raise Inconclusive(f"{label}: unreadable or replaced page {last}")

    try:
        return ctx.wait_for(label, populated, seconds, explain=deadline)
    except EmptyPage:
        return 0
    finally:
        sample(ctx, label, last)


def _select_save(ctx, instance, value, row):
    until(ctx, "the save list opens",
          lambda: dict(page=value("iCurrentState"), length=value(JOURNAL_LIST + "entryList.length")),
          lambda r: join.list_problems(r, row), 10)
    ctx.move_cursor(instance, (700, 150))
    for _ in range(40):
        selected = value(JOURNAL_LIST + "selectedIndex")
        if not join.index(selected):
            raise Inconclusive(f"Unreadable save highlight {selected}")
        if selected == row:
            return
        ctx.tap_key(instance, DOWN_KEY if selected < row else UP_KEY)
        until(ctx, "the save highlight moves", lambda: value(JOURNAL_LIST + "selectedIndex"),
              lambda now: join.highlight_problems(now, selected), 5)
    raise ctx.failure(f"couldn't select save row {row}")


def _journal_written(ctx, instance, value, folder, before):
    def read():
        status = ctx.player_command(instance, {"cmd": "status"})
        return dict(menus=status.get("menus"), state=value("iCurrentState"),
                    refusals=status.get("session", {}).get("save_refusals"))

    def written():
        changed = [p.name for p in folder.glob("*.ess") if before.get(p.name) != p.stat().st_mtime_ns]
        return dict(read(), changed=changed)

    until(ctx, "the journal closes on a successful save", read,
          lambda r: ["Journal still open"] if "Journal Menu" in field(r, "menus", list) else [], 8)
    row = until(ctx, "the host's journal writes its save", written,
                lambda r: [] if r["changed"] else [f"no new save, refusals {r['refusals']}"], 15)
    if len(row["changed"]) != 1:
        raise Inconclusive(f"Cannot identify the Journal save among {row['changed']}")
    saved = folder / row["changed"][0]
    ctx.wait_for("the journal's save and co-save finish", ctx.saves_written(saved), 15)
    return saved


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
    guest = ctx.guest.read_status(live=True)
    if not guest or not isinstance(guest.get("session"), dict):
        return {}, {}
    session = guest["session"]
    request = session.get("request")
    if not isinstance(request, str) or not request or (attempt and (request, session.get("port")) != attempt):
        return {}, {}
    panel = (guest.get("game") or {}).get("join")
    if not isinstance(panel, dict):
        panel = {}
    if issues := join.stopped(session, panel):
        sample(ctx, "[guest] admission stopped", visits.status_view(guest), issues)
        raise ctx.failure("[guest] " + " | ".join(issues))
    return guest, panel


def _creator(ctx, menus):
    if RACE_MENU not in menus:
        return dict(open=False)
    index = ctx.race_panel("_SubList1.selectedIndex")
    row = dict(open=True, index=index)
    if type(index) in (int, float) and index >= 0:
        row["loading"] = ctx.menu_var("client", RACE_MENU, f"{RACE_BASE}.LoadingIconInstance._visible")
    return row


def _check_pick(ctx, picked, expected, created_name):
    """Two versions in the picker can share a key. Compare source and installed identity."""
    record = ctx.player_record("client")
    row = dict(picked=picked, expected=expected, created=created_name,
               installed=record.get("key"), name=record.get("name"))
    check(ctx, "[guest] picker row and installed character", row, join.pick_problems)


def _pick_visible(ctx, what, read_panel, kind, name=None, key=None):
    """Never navigate or press a number until exactly one rendered row matches."""
    def read():
        panel = read_panel()
        if not panel:
            return None
        row = dict(panel=panel)
        if panel.get("state") == "choosing_character" and panel.get("visible") is True:
            matches = join.choices(panel, kind, name, key)
            if len(matches) != 1:
                check(ctx, f"[guest] {what} needs one {kind} row for {name!r} {key!r}", row,
                      lambda r: [f"matched {matches} in {r['panel']['characters']}"])
            index, = matches
            element = ctx.ui_element("client", f"pick-{index}")
            if isinstance(element, dict) and isinstance(element.get("text"), str):
                element = dict(element, text=html.unescape(element["text"]))
            row.update(index=index, element=element)
        return row

    shown = until(ctx, f"[guest] {what} shows the character in the picker", read, join.picker_problems, 30)
    index, rows = shown["index"], shown["panel"]["characters"]
    if index < 9:
        ctx.tap_key("client", 0x02 + index)
    else:
        # Mouseover can change the initial highlight. Never press Enter on an unobserved row.
        def highlighted():
            selected = ctx.session_ui("client").get("selected")
            if not isinstance(selected, str) or not selected.startswith("pick-") or not selected[5:].isdigit():
                return None
            return int(selected[5:])

        start = until(ctx, "the picker highlights a character", highlighted,
                      lambda i: [] if i < len(rows) else [f"invalid row {i}"], 5)
        for _ in range(abs(index - start)):
            ctx.tap_key("client", PICK_DOWN if start < index else PICK_UP)
        until(ctx, "the intended character is highlighted", highlighted,
              lambda i: [] if i == index else [f"highlight on {i}, expected {index}"], 10)
        check(ctx, f"[guest] {what} keeps the offer during keyboard selection", read_panel(),
              lambda panel: differences(panel, {"characters": rows}))
        ctx.tap_key("client", ENTER_KEY)
    accepted = ("creating_character", "receiving_world", "loading", "joined")
    until(ctx, f"[guest] {what} accepts the key", read_panel,
          lambda p: [] if field(p, "state", str) in accepted else [f"still {p['state']}"], 10)
    return rows[index], rows


def _session_sample(ctx, instance, command, **fields):
    """Match an on-demand observation to the frame after this request, including at the main menu."""
    request = {"cmd": command, "request": time.monotonic_ns(), **fields}
    game = ctx.game(instance)

    def read():
        result = game.rpc(request)
        if result is None:  # The main loop can be inside a native load.
            return None
        if not isinstance(result, dict) or result.get("ok") is not True:
            raise Inconclusive(f"[{instance or 'host'}] no {command} observation: {result}")
        if result.get("request") != request["request"]:
            raise ctx.failure(f"[{instance or 'host'}] {command} failed: {result}")
        return None if result.get("pending") is True else result

    def missing():
        raise Inconclusive(f"[{instance or 'host'}] no completed {command} sample for request {request['request']}")

    return ctx.wait_for(f"[{instance or 'host'}] fresh {command} observation", read, 90, _game=game, explain=missing)


def _steam_status(ctx, instance):
    status = ctx.steam_status(instance)
    if issues := join.stopped(status.get("session", {}), status.get("join", {})):
        sample(ctx, "Steam admission failed", status, issues)
        raise ctx.failure("Steam admission failed: " + " | ".join(issues))
    return status


def _steam_exit(ctx, instance, sent):
    """Choose at most one action from a rendered page. A notice can return to a picker."""
    status = ctx.steam_status(instance)
    room = field(field(status, "session", dict), "state", str)
    panel = field(status, "join", dict)
    stage = field(panel, "state", str)
    row = dict(room=room, stage=stage, visible=field(panel, "visible", bool),
               in_party=field(status, "in_party", bool), sent=sorted(sent))
    if (room == "idle" and status["in_party"] is False and panel["visible"] is False
            and stage in ("idle", "refused", "ended")):
        view = ctx.game(instance).read_status(live=True)
        if not view:
            raise Missing("waiting for local game status")
        row["local"] = visits.status_view(view)
        if between_visits(view):
            row["next"] = "done"
    buttons = {"refused": "back", "ended": "back", "choosing_character": "back-out"}
    if stage in buttons and panel["visible"] and stage not in sent:
        row["button"] = ctx.ui_element(instance, buttons[stage])
        if field(row["button"], "shown", bool):
            row["next"] = stage
    # Enter can pick a character while a further offer is still possible.
    if (stage in ("hosting", "joined", "receiving_world") and "world" in status
            and room not in ("idle", "failed") and "/leave" not in sent):
        row.update(world=status["world"], input=ctx.takes_input(instance))
        if row["input"]:
            row["next"] = "/leave"
    return row


def _party_visit(ctx, previous=None):
    """Only a new shared world with the original guest seat can prove a host load."""
    def read():
        row = dict(host=visits.status_view(ctx.host.rpc({"cmd": "status"})),
                   guest=visits.status_view(ctx.guest.rpc({"cmd": "status"})), previous=previous)
        lost = [f"{who} lost the party during the host load: {row[who]['session']}"
                for who in ("host", "guest")
                if (row[who] or {}).get("session", {}).get("state") in ("failed", "disconnected")]
        if lost:
            sample(ctx, "host load", row, lost)
            raise ctx.failure(" | ".join(lost))
        guest, host = row["guest"], row["host"]
        if previous and guest and host and playing_as(guest, guest=True) and playing_as(host, guest=False):
            world = guest["session"].get("world")
            if (world and world != previous[0] and world == host["session"].get("world")
                    and guest["session"].get("transfer") is True and previous[1] != guest["player_id"]):
                check(ctx, "host load", row, join.world_problems)
        return row

    pair = until(ctx, "both players installed in the host's world", read, join.world_problems, 195)
    return pair["host"]["session"]["world"], pair["guest"]["player_id"]


def _transfer_view(ctx, visit):
    guest = visits.status_view(ctx.player_command("client", {"cmd": "status"}))
    return dict(guest=guest, visit=visit)


def _save_sync(ctx, visit):
    """Read transfer and installed identity together, without a heartbeat fallback."""
    row = check(ctx, "installed guest and save transfer", _transfer_view(ctx, visit), join.save_problems)
    return row["guest"]["game"]["save_sync"]


def _new_key(ctx, key, rows):
    check(ctx, "new character has a fresh key", dict(key=key, offered=[r["key"] for r in rows]),
          lambda row: [f"New character reused an offered key {row['key']}"] if row["key"] in row["offered"]
          else [] if join.valid_key(row["key"]) else [f"invalid new character key {row['key']}"])


def face_view(ctx, copy):
    return dict(guest=ctx.player_command("client", {"cmd": "session_face", "actor": 0x14}),
                host=ctx.player_command("", {"cmd": "session_face", "actor": copy}))


def base_view(ctx, copy, sections=None):
    """Compare every recorded change flag, reusing sections read for the creator check."""
    flags = ctx.form_save("client", 0x14, base=True).get("flags")
    if type(flags) is not int or not 0 <= flags <= 0xFFFFFFFF:
        raise Inconclusive(f"unreadable player base flags {flags}")
    own = dict(sections or {})
    changed = [1 << bit for bit in range(32) if flags & (1 << bit)]
    for flag in changed:
        if flag not in own:
            own[flag] = ctx.form_save("client", 0x14, base=True, flags=flag).get("data")
    theirs = {f: ctx.form_save("", copy, base=True, flags=f).get("data") for f in changed}
    for flag in changed:
        if not isinstance(own[flag], str) or not isinstance(theirs[flag], str):
            raise Inconclusive(f"unreadable base section {flag:#x}")
    if NPC_RACE in theirs:
        # Only the race survives TESNPC::Create. The copy has no original race.
        own[NPC_RACE], theirs[NPC_RACE] = own[NPC_RACE][:8], theirs[NPC_RACE][:8]
    if NPC_SKILLS in theirs:
        own[NPC_SKILLS] = join.unpadded_skills(own[NPC_SKILLS])
        theirs[NPC_SKILLS] = join.unpadded_skills(theirs[NPC_SKILLS])
    if NPC_FACTIONS in theirs:
        # ExtraFactionChanges overrides the created base on the reference.
        own[NPC_FACTIONS], theirs[NPC_FACTIONS] = ctx.factions_of("client", 0x14), ctx.factions_of("", copy)
    return {f"{flag:#x}": dict(own=own[flag], copy=theirs[flag]) for flag in changed}


def race_change(ctx, key, identity, worn):
    index = ctx.race_panel("_SubList1.selectedIndex")
    if not join.index(index) or type(worn) is not int or not worn:
        raise Inconclusive(f"Cannot change race with highlight {index}, race {worn}")
    ctx.tap_key("client", key)
    until(ctx, "[guest] the race list takes the press", lambda: ctx.race_panel("_SubList1.selectedIndex"),
          lambda i: join.highlight_problems(i, index), 5)
    return until(ctx, "[guest] the engine puts on the highlighted race", lambda: identity().get("race"),
                 lambda r: [] if type(r) is int and r and r != worn else [f"race {r}, previously {worn}"], 15)


def _show_both(ctx, description, seconds):
    # both_see_each_other returns None when either player is absent.
    until(ctx, description, lambda: ctx.both_see_each_other() or {}, join.visible_players, seconds)


def _prepare_party(ctx):
    players = {"host": "", "guest": "client"}
    records = {who: ctx.player_record(instance) for who, instance in players.items()}
    keys = [record.get("key") for record in records.values()]
    if not all(map(join.valid_key, keys)) or keys[0] == keys[1]:
        raise Inconclusive(f"Expected two distinct character keys before saving the party, got {keys}")
    try:
        for record in records.values():
            field(record, "level", int)
            field(record, "name", str)
            magic = field(record, "magic", dict)
            field(magic, "left", str)
            field(magic, "shout", str)
    except Missing as error:
        raise Inconclusive(f"Cannot stage a party save: {error}") from error
    ctx.console_on("", "set gamehour to 12")
    until(ctx, "both games reach noon before saving",
          lambda: {who: ctx.calendar(instance) for who, instance in players.items()}, join.clock_problems, 10, setup=True)
    saved = {who: dict(position=ctx.player_rests(instance),
                       saved={k: records[who][k] for k in ("key", "name", "level", "magic")})
             for who, instance in players.items()}
    # Distinct equipment exposes a guest left wearing the host's magic after the load.
    magic = records["guest"]["magic"]
    spell = next(s for s in (FLAMES, HEALING) if magic["left"] != f"0:{s:X}")
    shout = next(s for s in (UNRELENTING_FORCE, STORM_CALL) if magic["shout"] != f"0:{s:X}")
    ctx.console_on("", f"player.equipspell {spell:X} left")
    ctx.console_on("", f"player.addshout {shout:X}")
    ctx.console_on("", f"player.equipshout {shout:X}")
    saved["host"]["saved"]["magic"] = check(ctx, "[host] distinct equipment before saving",
        ctx.player_record("").get("magic"),
        lambda row: differences(row, dict(left=f"0:{spell:X}", shout=f"0:{shout:X}")), setup=True)
    return saved


def _load_party(ctx, chosen, quick, menu):
    if menu:
        # A newer row above it. Another quicksave would replace the chosen one.
        ctx.journal_new_save("")
    elif not quick:
        newer = ctx.save_game("", f"HostLoadNewer_{int(time.time())}")
        ctx.wait_for("the newer save is written", ctx.saves_written(newer), 15)
    if quick:
        ctx.press_key("", QUICKLOAD_KEY)
    elif menu:
        ctx.load_latest_from_menu("", row=1)
    else:
        ctx.run_console(f"load {chosen.stem}", timeout=195, _game=ctx.host)


class JoinActions:
    def steam_status(ctx, instance, friend=None):
        """Read the production Steam visit, independently of the local harness session."""
        return _session_sample(ctx, instance, "steam_status", **({"friend": friend} if friend is not None else {}))


    def session_ui(ctx, instance):
        """One post-layout sample. Rml text is escaped, image sources are attribute values."""
        view = _session_sample(ctx, instance, "session_ui")
        try:
            result = dict(open=field(view, "open", bool), draft=html.unescape(field(view, "draft", str)),
                          selected=view.get("selected"))
            for key in ("party", "system"):
                lines = field(view, key, list)
                if not all(isinstance(line, str) for line in lines):
                    raise Missing(f"unreadable {key} lines")
                result[key] = list(map(html.unescape, lines))
            for key, labels in (("members", ("name", "badge", "level")), ("lines", ("speaker", "text"))):
                if key in view:
                    result[key] = [dict(row, **{k: html.unescape(field(row, k, str)) for k in labels})
                                   for row in field(view, key, list)]
        except Missing as error:
            raise Inconclusive(f"[{instance or 'host'}] session_ui: {error}") from error
        return result


    def check_arrival_panels(ctx):
        """Read each party row while the HUD is showing the arrival."""
        ctx.party_panel_lists_the_other("on arrival")


    def steam_command(ctx, instance, text):
        """Send a normal chat command and verify the actual typed text before submitting."""
        if any(c.lower() not in TYPED_KEYS for c in text):
            raise ctx.failure(f"Cannot type {text!r} with the configured keyboard layout")
        until(ctx, "the solo or party HUD takes input", lambda: ctx.takes_input(instance),
              lambda ready: [] if ready else ["HUD not ready for a chat command"], 30, setup=True)
        check(ctx, "chat closed before a Steam command", ctx.session_ui(instance),
              lambda view: differences(view, {"open": False}), setup=True)
        ctx.tap_key(instance, ENTER_KEY)
        until(ctx, "chat opens", lambda: ctx.session_ui(instance), lambda view: differences(view, {"open": True}), 5)
        ctx.type_text(instance, text)
        until(ctx, "the chat draft matches the command", lambda: ctx.session_ui(instance),
              lambda view: differences(view, {"draft": text}), 10)
        ctx.tap_key(instance, ENTER_KEY)
        until(ctx, "chat closes after Enter", lambda: ctx.session_ui(instance),
              lambda view: differences(view, {"open": False}), 10)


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
            status = _steam_status(ctx, instance)
            row = dict(status=status)
            if not join.room_problems(status, "hosting", owner["id"]) and status.get("in_party") is True:
                row["sent"] = ctx.session_ui(instance)["system"].count(sent)
            return row

        return until(ctx, f"Steam sends the invitation to {name}", invited,
                     lambda row: join.invitation_problems(row, owner["id"], before), 30)["status"]


    def client_accepts_steam_invite(ctx, kind="bring", key=None):
        """Open the real invite, choose a displayed character and verify the authenticated arrival."""
        host_id, guest_id = ctx.steam_accounts()
        host = ctx.invite_steam_friend("", "client")
        lobby = host["session"]["lobby"]
        ctx.client_steam_opens(f"steam://joinlobby/489830/{lobby}/{host_id}")

        def connected(guest):
            return differences(guest, {"id": guest_id}) + join.room_problems(guest, "connected", host_id, lobby)

        def panel():
            guest = _steam_status(ctx, "client")
            return {} if connected(guest) else guest["join"]

        until(ctx, "the invited account connects to the correct Steam lobby",
              lambda: _steam_status(ctx, "client"), connected, 60)
        picked, rows = _pick_visible(ctx, "accepts the Steam invite", panel, kind, key=key)
        appearance = ctx.makes_new_character() if kind == "new" else None
        result = until(ctx, "the Steam visit installs and both games show the other player",
                       lambda: dict(visit=ctx.steam_arrival(host_id, guest_id, lobby)),
                       lambda row: [] if row["visit"] else ["waiting for both authenticated seats and copies"], 240)["visit"]
        if kind == "new":
            _new_key(ctx, result["key"], rows)
        else:
            check(ctx, "Steam admitted the chosen character", result,
                  lambda row: differences(row, {"key": picked["key"]}))
        return dict(result, appearance=appearance)


    def steam_arrival(ctx, host_id, guest_id, lobby):
        host, guest = _steam_status(ctx, ""), _steam_status(ctx, "client")
        row = dict(owner=host_id, account=guest_id, lobby=lobby, host=host, guest=guest, placement={})
        for who, instance in (("host", ""), ("guest", "client")):
            copies = row[who].get("copies")
            if (isinstance(copies, list) and len(copies) == 1 and isinstance(copies[0], dict)
                    and copies[0].get("ready") is True):
                form = copies[0].get("form")
                if type(form) is int and form not in (0, 0x14):
                    row["placement"][who] = ctx.actor_snapshot(instance, form).get("placement")
        try:
            issues = join.steam_problems(row)
        except Missing as error:
            sample(ctx, "Steam arrival", row, gap=str(error))
            raise Inconclusive(f"Steam arrival: {error}") from error
        sample(ctx, "Steam arrival", row, issues)
        if issues:
            return None
        member = host["players"][0]
        check(ctx, "reject the wrong Steam character", member, lambda r: join.steam_character(r, guest_id))
        # ReadParty omits the local player. Each name comes from the other game's authenticated roster.
        return dict(key=member["key"], copy=host["copies"][0]["form"], timings=guest["timings"],
                    guest_name=member["name"], host_name=guest["players"][0]["name"], lobby=lobby, world=host["world"])


    def leave_steam(ctx, instance):
        deadline = time.monotonic() + 120
        sent = set()
        while True:
            row = until(ctx, f"[{instance or 'host'}] leaves Steam and returns to solo play or the main menu",
                        lambda: _steam_exit(ctx, instance, sent),
                        lambda r: [] if "next" in r else [f"still in {r['room']} at {r['stage']}, sent {r['sent']}"],
                        max(0, deadline - time.monotonic()))
            action = row["next"]
            if action == "done":
                return
            if action == "/leave":
                ctx.steam_command(instance, action)
            else:
                ctx.tap_key(instance, ESCAPE_KEY)
            sent.add(action)


    def save_files(ctx, instance):
        """The game's save files, by name (its prefix's Saves folder)."""
        _game = ctx.game(instance)
        saves = _game.my_games / "Saves"
        return {path.name for path in saves.glob("*.ess")} if saves.exists() else set()


    def expect_plays(ctx, key, name=None):
        """The client plays the character of `key` in the host's save (its record there under that key, `name` if given)."""
        record = ctx.player_record("client")
        expected = {"key": key}
        if name is not None:
            expected["name"] = name
        check(ctx, f"[guest] plays the chosen character {key}", {k: record.get(k) for k in expected},
              lambda row: differences(row, expected))
        until(ctx, f"[host] keeps the client's character under {key}", lambda: sorted(ctx.kept_records("")),
              lambda keys: [] if key in keys else [f"kept keys {keys}"], 20)


    def scan_saves(ctx, instance):
        """The main menu's scan of every save (harness scan_saves: PopulateSaveList 35760, as Continue runs it), as a
        player coming from the main menu has had: the Journal's character map then knows every playthrough in the
        folder. The characters it saw."""
        def scan():
            # SessionProbe returns pending before PopulateSaveList. Never repeat a completed scan.
            reply = ctx.player_command(instance, {"cmd": "scan_saves"})
            return None if reply.get("pending") is True else reply

        def busy():
            raise Inconclusive("the save worker never let the catalogue scan start")

        reply = ctx.wait_for("the save worker finishes and Skyrim scans its catalogue", scan, 30, explain=busy)
        ids = reply.get("characters")
        if not isinstance(ids, list) or any(type(c) is not int or not 0 <= c <= 0xFFFFFFFF for c in ids):
            raise ctx.failure(f"Invalid save catalogue: {reply}")
        catalogue = {"characters": sorted({f"{c:08X}" for c in ids})}
        sample(ctx, f"[{instance or 'host'}] scanned playthroughs", catalogue)
        return catalogue


    def journal_character_rows(ctx, instance):
        """The player opens Load, then the Journal's Character Selection (T, quest_journal.swf SystemPage): each row's
        character id (4294967295 for Show all saves) and how many saves the Load list showed first (None when the
        Journal went straight to the characters), the Journal then closed again."""
        saves = None
        try:
            value = JoinActions.open_journal_load(ctx, instance)
            if _journal_page(ctx, value, 1, 17) == 1:
                saves = _journal_length(ctx, value, 1, 3)
                ctx.tap_key(instance, 0x14)  # T selects a character.
            _journal_page(ctx, value, 17)
            length = _journal_length(ctx, value, 17, 5)
            rows = [value(f"{JOURNAL_LIST}entryList.{i}.id") for i in range(length)]
            if any(type(x) not in (float, int) or not float(x).is_integer() for x in rows):
                raise Inconclusive(f"Unreadable Journal character ids {rows}")
            listing = dict(rows=[f"{int(x) & 0xFFFFFFFF:08X}" for x in rows], saves=saves)
            sample(ctx, f"[{instance or 'host'}] Journal Load characters", listing)
            return listing
        finally:
            with cleanup(ctx):
                _close_journal(ctx, instance)


    def current_character(ctx, instance):
        """Read Skyrim's current save catalogue pair and the flag used for the next save name."""
        reply = ctx.player_command(instance, {"cmd": "current_character"})
        character = reply.get("character")
        if (type(character) is not int or not 0 <= character <= 0xFFFFFFFF
                or type(reply.get("modded")) is not bool or type(reply.get("game_modded")) is not bool):
            raise ctx.failure(f"Invalid save character: {reply}")
        current = {"character": f"{character:08X}", "modded": reply["modded"], "game_modded": reply["game_modded"]}
        sample(ctx, f"[{instance or 'host'}] save character and game flag", current)
        return current


    def press_key(ctx, instance, scan, sample=None):
        """The player presses and releases a keyboard key (DirectInput scan code), through the game's input dispatch.
        Returns sample() as read right before the key-down."""
        until(ctx, f"[{instance or 'host'}] the game takes input", lambda: ctx.takes_input(instance),
              lambda ready: [] if ready else [f"not ready for key {scan}"], 10, setup=True)
        seen = sample() if sample else None
        ctx.player_command(instance, {"cmd": "key", "scan": scan, "down": True})
        try:
            ctx.held_a_frame(instance)
        finally:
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
            names = sorted(name for name in ctx.save_files(instance) - before if name.casefold().startswith("quicksave"))
            if len(names) > 1:
                check(ctx, "Multiple new quicksaves after F5", names, lambda rows: [str(rows)])
            return dict(names=names, down=pressed)

        row = until(ctx, f"[{instance or 'host'}] the quicksave appears", written,
                    lambda r: [] if r["names"] else [f"no new quicksave, down at the press {r['down']}"], 15)
        path = _game.my_games / "Saves" / row["names"][0]
        ctx.wait_for("the quicksave and co-save finish writing", ctx.saves_written(path), 15, _game=_game)
        return path


    @contextmanager
    def guest_receives_save(ctx):
        """Begin before the host writes. The guest may finish verifying before the file wait returns."""
        visit = _party_visit(ctx)
        before = _save_sync(ctx, visit)
        yield visit

        def read():
            view = _transfer_view(ctx, visit)
            if problems := join.save_problems(view):
                sample(ctx, "installed guest during save verification", view, problems)
                raise ctx.failure("installed guest during save verification: " + " | ".join(problems))
            return dict(before=before, **view)

        until(ctx, "the guest verifies the host's save during play", read, join.ahead_problems, 60)


    def host_loads_party(ctx, quick, menu=False):
        """Roll the party back to the chosen save, even when a newer one is available."""
        saved = _prepare_party(ctx)
        with ctx.guest_receives_save() as previous:
            if quick or menu:
                chosen = ctx.make_host_quicksave()
            else:
                chosen = ctx.save_game("", f"HostLoadSelected_{int(time.time())}")
                ctx.wait_for("the chosen save and its co-save are written", ctx.saves_written(chosen), 15)
        guest_level = saved["guest"]["saved"]["level"]
        ctx.moves_past_save(guest_level)
        _load_party(ctx, chosen, quick, menu)
        restored = _party_visit(ctx, previous)
        check(ctx, f"verified save {chosen.name} in {restored}", _save_sync(ctx, restored), join.reuse_problems)
        ctx.party_restored(guest_level)
        for who, instance in (("host", ""), ("guest", "client")):
            now = ctx.player_record(instance)
            saved[who].update(now={k: now.get(k) for k in ("key", "name", "level", "magic")}, at=ctx.my_position(instance))
        check(ctx, f"{chosen.name} restored both characters and places", saved, join.restored_problems)


    def player_rests(ctx, instance, frames=5, timeout=10):
        """That game's player has not moved for `frames` game frames; where it rests."""
        seen = {}

        def read():
            status = ctx.game(instance).read_status(live=True)
            if not status:
                return None
            frame = field(status.get("frames"), "frames", int)
            at = join.point((status.get("player") or {}).get("position"))
            if not seen or distance(at, seen["at"]) >= 1:
                seen.update(frame=frame, at=at)
            return dict(frame=frame, at=at, resting_since=seen["frame"], start=seen["at"])

        row = until(ctx, f"[{instance or 'host'}] rests where it stands", read,
                    lambda r: [] if r["frame"] >= r["resting_since"] + frames else [f"not still for {frames} frames"],
                    timeout, setup=True)
        return row["at"]


    def moves_past_save(ctx, guest_level):
        ctx.console_on("client", f"player.setlevel {guest_level + 1}")
        ctx.console_on("", "set gamehour to 17")

        def read():
            guest = ctx.game_state("client")
            return dict(host=ctx.calendar(""), guest=dict(level=guest.get("level"), hour=guest.get("time", {}).get("hour")))

        until(ctx, "both clocks and the guest's level advance past the chosen save", read,
              lambda pair: join.clock_problems(pair, level=guest_level + 1, advanced=True), 10, setup=True)


    def party_restored(ctx, guest_level):
        """Both games show the saved characters, keep updating and can spawn a fresh actor."""
        def clocks():
            pair = {}
            for who, instance in (("host", ""), ("guest", "client")):
                game = ctx.game_state(instance)
                pair[who] = dict(online=game.get("online"), hour=game.get("time", {}).get("hour"))
            pair["guest"]["level"] = ctx.player_record("client").get("level")
            return pair

        until(ctx, "the whole party loads and rejoins in the saved world", clocks,
              lambda pair: join.clock_problems(pair, level=guest_level), 120)
        _show_both(ctx, "both games show their restored characters", 30)
        frames = {who: ctx.game_frame(who) for who in ("", "client")}
        if any(type(n) is not int or n <= 0 for n in frames.values()):
            raise Inconclusive(f"unreadable starting frame after reload {frames}")
        until(ctx, "both games keep updating after restoration",
              lambda: dict(before=frames, now={who: ctx.game_frame(who) for who in frames}), join.frame_problems, 15)
        ctx.remove_host_npc(ctx.spawn_beside_host("0001A696"))
        check(ctx, "guest still has the saved level", {"level": ctx.player_record("client").get("level")},
              lambda row: differences(row, {"level": guest_level}))


    def open_journal_load(ctx, instance):
        """The player opens the Journal's System tab and presses Load; the System page's menu variables."""
        return _journal_category(ctx, instance, "$LOAD")


    def confirm_overwrite(ctx, instance, value, verify):
        until(ctx, "the overwrite confirmation opens", lambda: value("iCurrentState"),
              lambda page: [] if page == 2 else [f"Journal page {page}"], 5)
        # The list can enter state 2 before its prompt starts accepting confirmation.
        ctx.move_cursor(instance, (683, 561))
        ctx.held_a_frame(instance)
        check(ctx, "the overwrite prompt stays open for confirmation", value("iCurrentState"),
              lambda page: [] if page == 2 else [f"Journal page {page}"])
        verify(value("SaveLoadListHolder.List_mc.entryList.length"))
        ctx.hold_key(instance, "Return", 0.16)


    def journal_new_save(ctx, instance, *, verify_overwrite=None, only_new=False):
        """The player opens the Journal's System, Save and picks New Save, as a player saves (the engine names it:
        MakeSaveName 35749). The save written (.ess), or None when none was (a guest's refused)."""
        folder = ctx.save_file(instance, "menus").parent
        before = {p.name: p.stat().st_mtime_ns for p in folder.glob("*.ess")}
        try:
            value = _journal_category(ctx, instance, "$SAVE")
            _select_save(ctx, instance, value, 1 if verify_overwrite else 0)
            if only_new:
                check(ctx, "Expected only New Save in the Journal", value(JOURNAL_LIST + "entryList.length"),
                      lambda count: [] if count == 1 else [f"saw {count} rows"])
            if verify_overwrite:
                verify_overwrite(value("SaveLoadListHolder.List_mc.entryList.length"))
            ctx.tap_key(instance, ACTIVATE_KEY)
            if verify_overwrite:
                JoinActions.confirm_overwrite(ctx, instance, value, verify_overwrite)
            if instance:
                return None
            return _journal_written(ctx, instance, value, folder, before)
        finally:
            if instance:
                with cleanup(ctx):
                    _close_journal(ctx, instance)


    def journal_load_list(ctx, instance):
        """The Journal's Load list as the player sees it, newest first (52894): each row's text and kind ("QUICK", or
        the save's number), the Journal then closed again."""
        names = []
        try:
            value = JoinActions.open_journal_load(ctx, instance)
            if _journal_page(ctx, value, 1, 17) == 1:
                entry = JOURNAL_LIST + "entryList"
                count = until(ctx, "the save rows arrive", lambda: value(entry + ".length"),
                              lambda n: [] if join.index(n) and n > 0 else [f"save count {n}"], 5)
                names = [{key: value(f"{entry}.{i}.{key}") for key in ("text", "fileNum")} for i in range(int(count))]
                if any(None in row.values() for row in names):
                    raise Inconclusive(f"Unreadable save rows {names}")
        finally:
            with cleanup(ctx):
                _close_journal(ctx, instance)
        return {"rows": names}


    def load_latest_from_menu(ctx, instance, row=0):
        """Select the intended row below the newest save and confirm through native menu input."""
        value = JoinActions.open_journal_load(ctx, instance)
        # With no save of this character the Journal goes straight to the character list.
        if _journal_page(ctx, value, 1, 17) == 17:
            ctx.tap_key(instance, ACTIVATE_KEY)
        _select_save(ctx, instance, value, row)
        ctx.tap_key(instance, ACTIVATE_KEY)
        until(ctx, "the load confirmation opens", lambda: value("iCurrentState"),
              lambda page: [] if page == 2 else [f"Journal page {page}"], 5)
        ctx.move_cursor(instance, (700, 560))  # the confirmation's Yes button
        ctx.click(instance)


    def player_record(ctx, instance):
        """The game's player's character as the join flow reads it (harness `player_record`): key, name, level, perks..."""
        return ctx.player_command(instance, {"cmd": "player_record"})["record"]


    def kept_records(ctx, instance):
        """{key: record} of the characters the game keeps (its loaded save's, and on a host its guests')."""
        return {record["key"]: record for record in ctx.player_command(instance, {"cmd": "records"})["records"]}


    def session_port(ctx):
        host = ctx.host.read_status(live=True) or {}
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

        def read():
            status, panel = _observe_join(ctx, attempt)
            if not status:
                return None
            row = dict(guest=visits.status_view(status))
            if panel.get("state") == "creating_character" and not created_name:
                if not make_character:
                    check(ctx, f"[guest] {what}", row, lambda r: ["opened the creator instead of an existing character"])
                row["creator"] = _creator(ctx, field(status, "menus", list))
            elif panel.get("state") == "joined":
                row["host"] = visits.status_view(ctx.host.read_status(live=True))
            return row

        def installed(label):
            return until(ctx, f"[guest] {what} {label}", read, lambda row: join.admission_problems(row, RACE_MENU), timeout)

        row = installed("in the host's world")
        if "creator" in row:
            if customize:
                appearance = ctx.makes_new_character()
                created_name = NEW_CHARACTER_NAME
            else:
                created_name = "Courier"
                ctx.finishes_race_menu(f"{what} and names a new character", created_name)
            row = installed("with the new character")
        _check_pick(ctx, row["guest"]["game"]["join"].get("picked"), expected, created_name)
        _show_both(ctx, "Each game shows the other player", 60)
        until(ctx, f"[guest] {what} with the host's weather and calendar", ctx.world_sync_problems, list, 30)
        until(ctx, f"[guest] {what} once the fade is over", lambda: sorted(ctx.menus("client")) or None,
              lambda menus: ["fade still visible"] if "Fader Menu" in menus else [], 15)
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
        _new_key(ctx, key, rows)
        return appearance


    def restart_client_at_main_menu(ctx, *, steam=False):
        """The client's game starts again and stays at the main menu (no save loaded), as a friend's game before joining."""
        _game = ctx.game('client')
        ctx.stop_game(_game=_game)
        if not steam:
            host_alone(ctx, "[host] drops the guest whose game ended", 40)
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
        def state():
            return ctx.menu_var("client", RACE_MENU, f"{RACE_BASE}.{arrow}.state")

        for _ in range(2):
            ctx.player_command("client", {"cmd": "mouse", "button": 0, "down": True})
            try:
                until(ctx, "[guest] race menu pointer is on the arrow",
                      lambda: dict(pointer=ctx.race_pointer(), target=target), join.arrow_problems, 5)
                pressed = until(ctx, f"[guest] the race menu's {arrow} state reads", state,
                                lambda value: [] if value else ["unreadable arrow state"], 5)
            finally:
                ctx.player_command("client", {"cmd": "mouse", "button": 0, "down": False})
            if pressed == "down":
                return
        raise ctx.failure(f"[guest] {arrow} took no press with the pointer on it, last state {pressed!r}")


    def press_until(ctx, what, code, done, presses=12):
        """Navigate a list or slider. Wait for a real change before sending another key."""
        current = done.watch()
        for _ in range(presses):
            if done.test(current):
                return
            if current is None:
                raise Inconclusive(f"[guest] missing initial value for {what}")
            ctx.tap_key("client", code)
            current = until(ctx, f"[guest] {what}: the menu takes the press", done.watch,
                            lambda now: [] if now != current else [f"still at {current!r}"], 5)
        if not done.test(current):
            raise ctx.failure(f"[guest] {what}: still at {current!r} after {presses} presses")


    def race_category(ctx, index):
        def category():
            return ctx.race_panel("_CategoriesList.selectedIndex")

        current = category()
        for _ in range(8):
            if not join.index(current):
                raise Inconclusive(f"unreadable race category {current}")
            if current == index:
                return
            ctx.clicks_race_tab()
            current = until(ctx, f"[guest] the race menu opens its next category (for {index})",
                            category, lambda now: join.highlight_problems(now, current), 10)
        if current != index:
            raise ctx.failure(f"[guest] the race menu never opened category {index}")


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
        until(ctx, "[guest] the name box takes text", lambda: ctx.input_state("client").get("text_entry"),
              lambda count: [] if type(count) is int and count > 0 else [f"text entry depth {count}"], 10)
        ctx.player_command("client", {"cmd": "char", "text": name})
        ctx.move_cursor("client", NAME_ACCEPT)
        ctx.click("client")


    def tint_key(ctx, tint):
        return join.tint_key(tint)


    def copy_face_differences(ctx, copy):
        return " | ".join(join.face_problems(face_view(ctx, copy)))


    def waits_until_same(ctx, what, differences, timeout):
        until(ctx, what, differences, lambda text: [text] if text else [], timeout)


    def copy_looks_differences(ctx, copy):
        """Where the host's copy of the client's player looks otherwise: its base's save bytes and its head's tints."""
        return "; ".join(filter(None, [ctx.copy_base_differences(copy), ctx.copy_face_differences(copy)]))


    def clicks_box_button(ctx, what, button):
        ctx.wait_for(f"[client] {what}: the box is up", lambda: "MessageBoxMenu" in ctx.menus("client"), 30)
        ctx.move_cursor("client", (button[0], button[1] + 80))
        ctx.move_cursor("client", button)
        ctx.click("client")
        until(ctx, f"[guest] {what}: the box is closed", lambda: sorted(ctx.menus("client")) or None,
              lambda menus: ["message box still open"] if "MessageBoxMenu" in menus else [], 10)


    def selects_race(ctx, race, identity):
        """Up through the race list until the engine wears `race`. Each press must move the list's highlight (the menu took
        it), then the engine must put that race on (it loads the race's body behind the fade)."""
        worn = identity().get("race")
        for _ in range(12):
            if worn == race:
                return
            worn = race_change(ctx, UP_KEY, identity, worn)
        if worn != race:
            raise ctx.failure(f"[guest] race {race:X} not reached after 12 presses")


    def makes_new_character(ctx, race=KHAJIIT_RACE):
        """Customize and name the creator opened by joining, without manual New Game or startup prompts."""
        until(ctx, "[guest] joining opens character creation", lambda: _creator(ctx, ctx.menus("client")),
              join.creator_problems, 90)
        identity = lambda: ctx.player_snapshot("client").get("identity") or {}
        ctx.selects_race(race, identity)
        ctx.clicks_race_tab()
        until(ctx, "[guest] the Body category is open", lambda: ctx.race_panel("_CategoriesList.selectedIndex"),
              lambda index: [] if index == BODY_CATEGORY else [f"category {index}"], 10)
        ctx.press_until("female", MENU_RIGHT_KEY, Watch(ctx, lambda: identity().get("female"), bool))
        ctx.styles_character()
        # Naming resumes joining immediately: capture the chosen face before confirming it.
        made = dict(identity())
        sections = {flag: ctx.form_save("client", 0x14, base=True, flags=flag)["data"]
                    for flag in (NPC_FACE, NPC_RACE, 0x1000000)}
        tints = ctx.player_record("client")["tints"]
        ctx.finishes_race_menu("finishes and names the character", NEW_CHARACTER_NAME)
        made["name"] = NEW_CHARACTER_NAME
        return made, sections, tints


    def section_shown(ctx, data):
        """A save section's hex in a failure: whole when short."""
        return join.section_shown(data)


    def unpadded_skills(ctx, data):
        return join.unpadded_skills(data)


    def copy_base_differences(ctx, copy):
        return ", ".join(join.base_problems(base_view(ctx, copy)))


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

