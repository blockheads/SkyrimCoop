"""Scenarios join for the co-op harness."""
import json
import math
import os
import shutil
import time
from collections import Counter
from contextlib import ExitStack, contextmanager

from . import native_save, solo_save
from ..checks.inventory import lines_since
from ..actions.join import _party_visit, _save_sync, base_view, face_view, race_change
from ..common import (
    ARMSMAN,
    BODY_CATEGORY,
    CREATED_ID,
    DOWN_KEY,
    ENTER_KEY,
    ESCAPE_KEY,
    FIREBOLT_SPELL,
    HOME_CELL,
    INN,
    INN_DOOR_INSIDE,
    INN_DOOR_OUTSIDE,
    IRON_SWORD,
    LOAD_REFUSAL,
    NEW_CHARACTER_NAME,
    NORD_VAMPIRE_RACE,
    QUICKLOAD_KEY,
    QUICKSAVE_KEY,
    RACE_MENU,
    SAVE_REFUSAL,
    TRACES,
    UP_KEY,
)
from ..checks import Missing, join, magic, session, visits
from ..checks.session import differences, field
from ..errors import Inconclusive, cleanup
from ..evidence import check, observing, sample, until
from ..game import between_visits, main_menu_ready, player_loaded
from ..utilities import log
from ..comparisons import world_differences


def _solo_from_menu(ctx, instance, command):
    game = ctx.game(instance)
    if not main_menu_ready(game.read_status(live=True) or {}):
        ctx.quit_to_main_menu(instance)
    until(ctx, "the main menu is ready", lambda: visits.status_view(game.read_status(live=True)),
          lambda status: [] if main_menu_ready(status) else ["waiting for the main menu"], 60, setup=True)
    ctx.console_on(instance, command)

    def solo():
        status = visits.status_view(game.read_status(live=True))
        if status:
            return dict(status=status, input=ctx.takes_input(instance))

    until(ctx, f"solo game ready after {command}", solo,
          lambda r: differences(r, {"input": True}) + ([] if between_visits(r["status"])
          and player_loaded(r["status"]) else ["not back in loaded solo play"]), 120, setup=True)


@contextmanager
def _steam_games(ctx, *, menu=False, cold=False):
    """Local admission owns different accounts. Save that party before handing both games to Steam."""
    guest_user = ctx.instance_user(_game=ctx.guest)
    if not guest_user or guest_user == ctx.instance_user(_game=ctx.host):
        raise ctx.failure("Steam scenarios require two signed-in accounts (COOP_CLIENT_USER)")
    original = ctx.player_record("client")["key"]
    host = ctx.player_record("")["key"]
    own = ctx.current_character("")
    with ExitStack() as files:
        saved = solo_save.console_save(ctx, files, "", _save_name(903, own["character"], own["modded"]))
        if cold or menu:
            ctx.restart_client_at_main_menu()
        else:
            ctx.guest_leaves_to_main_menu()
        ctx.wait_on("", "the local guest's copy leaves", lambda actors: ctx.other_player(actors) is None)
        ctx.player_command("", {"cmd": "leave_session"})
        until(ctx, "the host ends local admission", lambda: visits.status_view(ctx.host.read_status(live=True)),
              lambda status: [] if between_visits(status) else ["local visit still active"], 120, setup=True)
        try:
            _solo_from_menu(ctx, "", "coc QASmoke")
            if not menu:
                _solo_from_menu(ctx, "client", "coc QASmoke")
            ctx.steam_accounts()
            yield files
        finally:
            with cleanup(ctx):
                ctx.leave_steam("client")
            with cleanup(ctx):
                ctx.leave_steam("")
                _solo_from_menu(ctx, "", f"load {saved}")
                party = dict(host=ctx.player_record("").get("key"), kept=sorted(ctx.kept_records("")))
                check(ctx, "original party returned with the host checkpoint", party,
                      lambda r: differences(r, {"host": host}) + ([] if original in r["kept"] else [f"missing {original}"]))
                ctx.start_session("", _game=ctx.host)
                ctx.joins_picking("returns to the local party", "kept", key=original)


def _steam_departure(ctx, visit):
    ctx.leave_steam("client")

    def read():
        steam = ctx.steam_status("")
        status = ctx.host.read_status(live=True)
        if not status:
            return None
        actors = field(status, "world", dict)
        return dict(status=steam, loaded=player_loaded(status), player="20" in actors, copy=str(visit["copy"]) in actors)

    until(ctx, "the same Steam host releases the guest seat and native copy", read,
          lambda row: join.steam_departure(row, visit), 45)


def scenario_guest_joins_by_invite(ctx):
    """A loaded guest accepts a Steam invite. Both HUDs list the other player until the guest leaves."""
    with _steam_games(ctx):
        visit = ctx.client_accepts_steam_invite()
        for instance, name in (("", visit.get("guest_name")), ("client", visit.get("host_name"))):
            if not isinstance(name, str) or not name.strip():
                raise Inconclusive(f"[{instance or 'host'}] unreadable Steam roster name")
            until(ctx, f"[{instance or 'host'}] party panel lists {name}", lambda: ctx.session_ui(instance).get("party"),
                  lambda party: [] if party == [name] else [f"shown {party!r}, expected {[name]}"], 10)
        _steam_departure(ctx, visit)


def _require_full_transfer(ctx, timing):
    check(ctx, "whole Steam transfer", timing, join.full_transfer)
    log(f"[guest] {timing['payload_bytes']} bytes crossed Steam and verified in {timing['transfer_ms']:.2f} ms")


def scenario_steam_join_sends_save_fast(ctx):
    """A fresh guest process with no held save receives the whole world through Steam in under four seconds."""
    with _steam_games(ctx, cold=True):
        _require_full_transfer(ctx, ctx.client_accepts_steam_invite()["timings"])


def scenario_loaded_save_hosts_then_joins_friend(ctx):
    """A player loads a save, invites a friend to host alone, then accepts the friend's invite instead."""
    with _steam_games(ctx) as files:
        saved = solo_save.console_save(ctx, files, "client")
        _solo_from_menu(ctx, "client", f"load {saved}")
        solo = ctx.invite_steam_friend("client", "")
        check(ctx, "the loaded game hosts alone", solo, lambda r: differences(r, dict(players=[], player_id=1)))
        before = ctx.session_ui("")["system"]
        visit = ctx.client_accepts_steam_invite()
        check(ctx, "the guest switched Steam lobbies", dict(old=solo["session"]["lobby"], new=visit["lobby"]),
              lambda row: ["the joining game stayed in its own lobby"] if row["old"] == row["new"] else [])
        name = ctx.player_record("client")["name"]
        until(ctx, f"the new host announces {name}", lambda: lines_since(before, ctx.session_ui("")["system"]),
              lambda lines: [] if f"{name} joined the party." in lines else [f"new chat lines {lines}"], 10)
        _steam_departure(ctx, visit)


def _guest_chat(ctx, step, before=None, refusal=None, *, expected=1):
    """Compare open pages. Closed chat can expire during door loads."""
    until(ctx, "[guest] ready to read chat", lambda: ctx.takes_input("client"),
          lambda ready: [] if ready else ["cannot open chat"], 10, setup=True)
    check(ctx, f"[guest] chat closed after {step}", ctx.session_ui("client"),
          lambda r: differences(r, {"open": False}))

    def history():
        view = ctx.session_ui("client")
        lines = field(view, "system", list)
        row = dict(open=view.get("open"), system=lines,
                   added=lines_since(before, lines) if before is not None else [])
        if before is not None and row["open"] and (row["added"].count(refusal) > expected
                or expected == 0 and len(row["added"]) == len(lines)):
            check(ctx, f"[guest] {step}", row, problems)
        return row

    def problems(row):
        if before is None:
            return differences(row, {"open": True})
        return session.chat_problems(row, refusal, expected)

    ctx.tap_key("client", ENTER_KEY)
    try:
        return until(ctx, f"[guest] chat for {step}", history, problems, 10)["system"]
    finally:
        with cleanup(ctx):
            if ctx.session_ui("client")["open"]:
                ctx.tap_key("client", ESCAPE_KEY)
                until(ctx, "[guest] chat closes", lambda: ctx.session_ui("client"),
                      lambda view: differences(view, {"open": False}), 5)


def _guest_visit(ctx):
    status = ctx.guest.read_status(live=True)
    if not status:
        raise Inconclusive("No live guest status for refusal")
    admission = status.get("session", {})
    return dict(request=admission.get("request"), world=admission.get("world"), seat=status.get("player_id"),
                online=status.get("line", {}).get("online"), transfer=admission.get("transfer"))


def _before_refusal(ctx):
    row = _guest_visit(ctx)
    check(ctx, "guest installed before refusal", row, join.refusal_visit, setup=True)
    return row


def scenario_guest_cannot_save(ctx):
    """Console save, F5 and door autosaves write nothing for a guest. Chat explains each refusal,
    with one autosave explanation per visit. The host can still save."""
    ctx.disconnect_client()
    ctx.rejoin_client()  # a new session: the autosave's notice is due again
    visit = _before_refusal(ctx)
    before = ctx.save_files("client")
    chat = _guest_chat(ctx, "the start of the visit")
    ctx.console_on("client", "save SkyrimCoopGuestSave")
    chat = _guest_chat(ctx, "console save", chat, SAVE_REFUSAL)
    ctx.press_key("client", QUICKSAVE_KEY)
    chat = _guest_chat(ctx, "quicksave", chat, SAVE_REFUSAL)
    try:
        ctx.both_go(INN)
        ctx.travel("client", lambda: ctx.activate_on("client", INN_DOOR_INSIDE), ctx.player_cell("client"))
        chat = _guest_chat(ctx, "first door autosave", chat, SAVE_REFUSAL)
        ctx.travel("client", lambda: ctx.activate_on("client", INN_DOOR_OUTSIDE), ctx.player_cell("client"))
        _guest_chat(ctx, "second door autosave", chat, SAVE_REFUSAL, expected=0)
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)
    check(ctx, "guest save attempts leave the visit intact", _guest_visit(ctx), lambda r: differences(r, visit))
    check(ctx, "guest writes no save files", dict(before=sorted(before), after=sorted(ctx.save_files("client"))),
          lambda r: [f"wrote {name}" for name in r["after"] if name not in r["before"]])
    _host_can_save(ctx)


def _host_can_save(ctx):
    host_save = ctx.game("").my_games / "Saves" / "SkyrimCoopHostSave.ess"
    pair = (host_save, host_save.with_suffix(".skse"))
    if any(path.exists() or path.is_symlink() for path in pair):
        raise Inconclusive(f"Host control save already exists: {host_save}")
    try:
        ctx.console_on("", "save SkyrimCoopHostSave")
        until(ctx, "[host] its save is written", lambda: host_save.stat().st_size if host_save.is_file() else 0,
              lambda size: [] if size > 0 else [f"{host_save.name} absent or empty"], 10)
    finally:
        for path in pair:
            with cleanup(ctx):
                path.unlink(missing_ok=True)


def scenario_guest_cannot_load(ctx):
    """Chat explains why console load and quickload are refused. The Journal's Load lists no saves or characters
    (`SaveList::Limit::kNothing`), even when a real save exists."""
    ctx.disconnect_client()
    ctx.joins_with_world("stages an authorized load before refusing player loads")
    visit = _before_refusal(ctx)
    with _guest_load_files(ctx) as name:
        chat = _guest_chat(ctx, "the start of the load checks")
        ctx.console_on("client", f"load {name}")
        chat = _guest_chat(ctx, "console load", chat, LOAD_REFUSAL)
        check(ctx, "refused console load leaves the guest in the same world", _guest_visit(ctx),
              lambda row: differences(row, visit))
        ctx.press_key("client", QUICKLOAD_KEY)
        _guest_chat(ctx, "quickload", chat, LOAD_REFUSAL)
        check(ctx, "guest Journal lists no saves or characters", ctx.journal_character_rows("client"), join.guest_listing)
        until(ctx, "closing the Load menu gives control back to the guest",
              lambda: dict(menus=sorted(ctx.menus("client")), input=ctx.takes_input("client")),
              session.overlay_problems, 10)
        check(ctx, "refused quickload leaves the guest in the same world", _guest_visit(ctx),
              lambda row: differences(row, visit))


@contextmanager
def _guest_load_files(ctx):
    """Give the guest both a real console target and a selectable quicksave."""
    name = f"GuestLoadRefused_{int(time.time())}"
    checkpoint = ctx.save_game("", name)
    owned = [checkpoint, checkpoint.with_suffix(".skse")]

    def plant(source, load_name):
        target = ctx.save_file("client", load_name)
        for path in (source, source.with_suffix(".skse")):
            destination = target.with_suffix(path.suffix)
            if destination.exists() or destination.is_symlink():
                raise Inconclusive(f"Guest load fixture already exists: {destination}")
            owned.append(destination)
            shutil.copy2(path, destination)

    try:
        ctx.wait_for("the host writes a real save to try loading", ctx.saves_written(checkpoint), 15)
        plant(checkpoint, name)
        quick = ctx.make_host_quicksave()
        plant(quick, quick.stem)
        yield name
    finally:
        for path in owned:
            with cleanup(ctx):
                path.unlink(missing_ok=True)


def scenario_host_menu_loads_party(ctx):
    """The host selects a save from the System Load menu, a newer one above it: both games load the chosen one and
    keep their saved characters and places."""
    ctx.host_loads_party(False, menu=True)


def scenario_guest_arrival_leaves_host_in_place(ctx):
    """Trace the host through a guest restart, its arrival and two more seconds."""
    start = check(ctx, "host position before arrival", (ctx.player_snapshot("").get("placement") or {}).get("position"),
                  lambda pos: [] if join.point(pos) else ["no position"], setup=True)
    with _host_trace(ctx, start) as (trace, frames, drain):
        _, mark = ctx.log_trail("", 1 << 62)
        ctx.restart_client_at_main_menu()
        ctx.joins_with_world("arrives")
        if copy := ctx.player_copy(""):
            drain(refs=[copy])
        trace["arrival"] = time.time()
        try:
            until(ctx, "[host] its frames cover 2 s after the arrival", drain,
                  lambda row: [] if field(row, "last") > row["arrival"] + 2 else ["waiting for host frames"], 10,
                  setup=True)
        except Inconclusive as error:
            # Still compare the endpoints. A known displacement wins over an incomplete trace.
            trace["gap"] = str(error)
    end = (ctx.player_snapshot("").get("placement") or {}).get("position")
    row = dict(trace, start=start, end=end)
    label = "[host] stays in place during arrival"
    try:
        issues = join.host_movement(row)
    except Missing as error:
        sample(ctx, label, row, gap=str(error))
        raise Inconclusive(f"{label}: {error}") from error
    sample(ctx, label, row, issues)
    if issues:
        detail = f"frames at {trace['path']}"
        with cleanup(ctx):
            detail = _movement_detail(ctx, row, frames, mark)
        raise ctx.failure(f"{label}: {' | '.join(issues)}. {detail}")
    check(ctx, "[host] complete arrival trace", trace, join.trace_problems)


@contextmanager
def _host_trace(ctx, start):
    """Keep the full capture on disk, including on an interrupted join. Poll with just its coverage."""
    path = TRACES / f"{time.strftime('%Y%m%d-%H%M%S')}-guest-arrival" / "bodies.json"
    frames = []
    trace = dict(path=str(path), count=0, dropped=0, unreadable=0, first=None, last=None)

    def drain(**request):
        # Every call drains the queue, including the one that adds the copy to the watch.
        reply = ctx.host.rpc(dict(cmd="body_trace", **request), timeout=10)
        if not reply or not isinstance(reply.get("entries"), list):
            trace["unreadable"] += 1
            return None
        dropped = reply.get("dropped")
        if type(dropped) is int and dropped >= 0:
            trace["dropped"] += dropped
        else:
            trace["unreadable"] += 1
        if reply.get("ok") is not True:
            trace["unreadable"] += 1
        frames.extend(reply["entries"])
        for frame in reply["entries"]:
            if not isinstance(frame, dict) or type(frame.get("id")) is not int:
                trace["unreadable"] += 1
            elif frame["id"] == 0x14:
                try:
                    stamp = field(frame, "t", int) / 1e6
                    place = join.point(frame.get("position"))
                except Missing:
                    trace["unreadable"] += 1
                    continue
                trace["count"] += 1
                gap = math.dist(start[:2], place[:2])
                if gap > trace.get("furthest", 0):
                    trace.update(furthest=gap, at=stamp, position=place)
                trace["first"] = trace["first"] or stamp
                trace["last"] = stamp
        return dict(trace)

    try:
        started = ctx.host.rpc({"cmd": "body_trace", "refs": [0x14]})
        if not started or started.get("ok") is not True:
            raise Inconclusive("[host] the body trace did not start")
        yield trace, frames, drain
    finally:
        with cleanup(ctx):
            drain(stop=True)
        with cleanup(ctx):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(json.dumps(frames))


def _movement_detail(ctx, row, frames, mark):
    host = [f for f in frames if isinstance(f, dict) and f.get("id") == 0x14 and f.get("position")]
    if not host:
        return f"no host frames in {row['path']}"
    moves = [(b["t"] / 1e6, gap) for a, b in zip(host, host[1:])
             if (gap := math.dist(a["position"], b["position"])) > 0.1]
    first = moves[0][0] if moves else row["last"]
    lines, _ = ctx.log_trail("", mark)
    around = [f"{line['time_ms'] / 1000 - first:+.2f}s {line['text']}" for line in lines
              if abs(line["time_ms"] / 1000 - first) < 1.5]
    return (f"{len(host)} frames from {host[0]['position']} to {host[-1]['position']}, {len(moves)} moved, "
              f"first at {time.strftime('%H:%M:%S', time.localtime(first))} "
              f"({', '.join(f'{d:.1f}' for _, d in moves[:8])} units), host log: "
              + " | ".join(around[-25:]) + f" (frames: {row['path']})")


def scenario_guest_brings_character_into_hosts_world(ctx):
    """Bring a fresh level-nine solo character, then check the host record and both positions."""
    existing = sorted(ctx.kept_records(""))
    ctx.guest_leaves_to_main_menu()
    ctx.console_on("client", "coc QASmoke")
    until(ctx, "[guest] starts a fresh solo character", lambda: visits.status_view(ctx.guest.read_status(live=True)),
          lambda r: [] if player_loaded(r) and between_visits(r) else ["solo character not ready"], 90, setup=True)
    for line in ("player.setlevel 9", "player.addperk BABE4", "player.addspell 12FD0", f"player.additem {IRON_SWORD:X} 1"):
        ctx.console_on("client", line)
    own = ctx.player_record("client")
    check(ctx, "[guest] prepared solo character", {"record": own},
          lambda r: join.bring_problems(r, ARMSMAN, FIREBOLT_SPELL), setup=True)
    try:
        ctx.joins_picking("from its own game", "bring", name=own["name"])
    finally:
        with cleanup(ctx):
            game = ctx.game_state("client")
            if game.get("online") is not True and not game.get("join", {}).get("joining"):
                ctx.rejoin_client()
    record = ctx.player_record("client")
    check(ctx, "[guest] plays the character it brought", dict(record=record, existing=existing, name=own["name"]),
          lambda r: join.bring_problems(r, ARMSMAN, FIREBOLT_SPELL, f"0:{IRON_SWORD:X}"))
    key = record["key"]
    until(ctx, f"[host] keeps the character {key}", lambda: _kept(ctx, key),
          lambda row: _kept_level(row, ARMSMAN), 15)
    check(ctx, "room beside the host", dict(host=ctx.my_position(""), guest=ctx.my_position("client")), join.arrival_gap)
    ctx.wait_for("both joining players settle without pushing each other",
                 ctx.comes_to_rest(lambda: ctx.my_position("client"), still=1), 10)


def _kept(ctx, key):
    records = ctx.kept_records("")
    return dict(key=key, keys=sorted(records), record=records.get(key))


def _kept_level(row, perk):
    if row["key"] not in row["keys"]:
        return [f"host has no record for {row['key']}"]
    record = row["record"]
    return differences(record, {"level": 9}) + ([] if perk in field(record, "perks", list) else ["missing Armsman"])


def poses_end_as_hosts(ctx):
    """Compare the last animations of the loaded cell's animated objects."""
    def read():
        host, guest = ctx.world_state(""), ctx.world_state("client")
        if not host or not guest or not any(i < CREATED_ID and i in guest for i in host):
            raise Missing("no common placed reference in the loaded cells")
        return {form: fields["pose"] for form, fields in world_differences(host, guest).items() if "pose" in fields}

    until(ctx, "[guest] the loaded cell's animated objects end as the host's", read,
          lambda poses: [f"{form} {diff}" for form, diff in poses.items()], 10)


def _check_created(ctx, appearance, key, copy):
    made, sections, tints = appearance
    after = ctx.player_snapshot("client").get("identity")
    record = ctx.player_record("client")
    now = {f: ctx.form_save("client", 0x14, base=True, flags=f).get("data") for f in sections}
    seen = ctx.actor_snapshot("", copy).get("identity")
    row = dict(key=key, installed=record.get("key"), made=made, guest=after, host=seen,
               chosen_tints=tints, tints=record.get("tints"), items=record.get("items"),
               guest_base={f"{f:#x}": dict(own=data, copy=now[f]) for f, data in sections.items()},
               host_base=base_view(ctx, copy, now))
    check(ctx, f"created character and host copy {copy:X}", row, join.appearance_problems)
    until(ctx, "[host] the copy carries the starting kit",
          lambda: {f"{item:X}": ctx.item_count("", copy, item) for item in (0x3C9FE, 0x3CA00)},
          lambda counts: differences(counts, {"3C9FE": 1, "3CA00": 1}), 15)
    spells = {f"{who} {spell:X}": ctx.has_spell(instance, actor, spell)
              for spell in (0x12FCD, 0x12FCC, 0xAA01D, 0xAA01E)
              for who, instance, actor in (("guest", "client", 0x14), ("host", "", copy))}
    check(ctx, "Khajiit starting spells in both games", spells, lambda r: differences(r, dict.fromkeys(r, True)))
    until(ctx, f"[host] copy {copy:X} wears the created face", lambda: face_view(ctx, copy), join.face_problems, 15)
    until(ctx, f"[host] keeps created character {key}", lambda: _kept(ctx, key),
          lambda r: differences(r["record"], dict(name=NEW_CHARACTER_NAME))
          if key in r["keys"] else [f"missing kept character {key}"], 15)


def _check_return(ctx):
    check(ctx, "next invite restores the newly kept character", ctx.player_snapshot("client").get("identity"),
          lambda r: differences(r, dict(name=NEW_CHARACTER_NAME)))


def scenario_guest_makes_character_then_joins(ctx):
    """Create Rinara through the main-menu picker and rejoin with that exact kept character after restart."""
    original = ctx.player_record("client")["key"]
    load_order = ctx.load_order_file(_game=ctx.guest).read_bytes()
    ctx.restart_client_at_main_menu()
    try:
        appearance = ctx.joins_creating("creates a character from the main menu")
        key = ctx.player_record("client")["key"]
        _check_created(ctx, appearance, key, ctx.client_on_host())
        with ExitStack() as files:
            solo_save.console_save(ctx, files, "")
            ctx.restart_client_at_main_menu()
            ctx.joins_picking("the next invite loads the kept character", "kept", key=key)
            _check_return(ctx)
    finally:
        with cleanup(ctx):
            ctx.restart_client(load_order, dropped=bool(ctx.game_state("client").get("online")))
            ctx.joins_picking("returns as the original guest", "kept", key=original)


def scenario_first_time_join_by_invite(ctx):
    """Create a character from the main menu through Steam, then return as that character by a second invite."""
    with _steam_games(ctx, menu=True) as files:
        visit = ctx.client_accepts_steam_invite("new")
        _check_created(ctx, visit["appearance"], visit["key"], visit["copy"])
        solo_save.console_save(ctx, files, "")
        _steam_departure(ctx, visit)
        ctx.restart_client_at_main_menu(steam=True)
        ctx.client_accepts_steam_invite("kept", key=visit["key"])
        _check_return(ctx)


@contextmanager
def _race_menu(ctx, sublist):
    load_order = ctx.load_order_file(_game=ctx.game("client")).read_bytes()
    try:
        ctx.console_on("client", "showracemenu")
        until(ctx, "[guest] race menu opens", lambda: ctx.race_panel(f"_SubList{sublist}.selectedIndex"),
              lambda index: [] if join.index(index) else [f"selection {index}"], 30, setup=True)
        yield
    finally:
        with cleanup(ctx):
            ctx.restart_client(load_order, dropped=bool(ctx.game_state("client").get("online")))
            ctx.rejoin_client()


def scenario_race_menu_tab_after_race_change(ctx):
    """Use Up, then Down after going back. One arrow press must open Body both times."""
    def category():
        return ctx.race_panel("_CategoriesList.selectedIndex")

    def identity():
        return ctx.player_snapshot("client").get("identity") or {}

    def body(index):
        return [] if index == BODY_CATEGORY else [f"category {index}, expected Body at {BODY_CATEGORY}"]

    with _race_menu(ctx, 1):
        for key in (UP_KEY, DOWN_KEY):
            if category() != 0:
                ctx.clicks_race_tab(back=True)
                until(ctx, "[guest] back on Race", category, lambda i: [] if i == 0 else [f"category {i}"], 10)
            race_change(ctx, key, identity, identity().get("race"))
            ctx.clicks_race_tab()
            until(ctx, "[guest] the race menu opens Body", category, body, 10)
            check(ctx, "[guest] one click stays on Body", category(), body)


def scenario_guest_changes_looks_in_session(ctx):
    """Restyle and rename the guest, then become a vampire. Keep the existing host copy."""
    copy = ctx.player_copy("")
    if not copy:
        raise Inconclusive("No host copy for the appearance change")
    with _race_menu(ctx, 2):
        ctx.styles_character()
        ctx.finishes_race_menu("finishes and names the character again", "Restyled")
        until(ctx, "[guest] plays on with the race menu closed",
              lambda: dict(menus=sorted(ctx.menus("client")), input=ctx.takes_input("client")),
              lambda r: differences(r, {"input": True}) + (["creator still open"] if RACE_MENU in r["menus"] else []), 30)
        _same_looks(ctx, copy, "the race menu")
        ctx.console_on("client", "player.setrace NordRaceVampire")
        until(ctx, "[host] its existing copy changes to a vampire", lambda: ctx.player_race_on_host("client"),
              lambda race: [] if race == NORD_VAMPIRE_RACE else [f"copy race {race}"], 30)
        _same_looks(ctx, copy, "the vampire change")


def _same_looks(ctx, copy, stage):
    def read():
        others = ctx.other_players(_game=ctx.game(""))
        current = next(iter(others), None)
        if current is not None and current != copy:
            check(ctx, f"{stage} replaced the existing copy", dict(copy=current),
                  lambda row: differences(row, {"copy": copy}))
        row = dict(original=copy, copy=current, visible=bool(others))
        if current:
            row["name"] = (ctx.player_snapshot("client").get("identity") or {}).get("name")
            row["base"] = base_view(ctx, copy)
            row["face"] = face_view(ctx, copy)
        return row

    until(ctx, f"[host] same copy wears the guest's looks after {stage}", read, join.looks_problems, 30)
    check(ctx, f"[host] original copy after {stage}", dict(copy=ctx.player_copy("")),
          lambda row: differences(row, {"copy": copy}))


def _world_transfer(ctx, key, cold=None):
    """One fresh admission. Only a difference against a verified image can satisfy the second join."""
    ctx.joins_picking("rejoins with a warm cache" if cold else "joins with a cold cache", "kept", key=key)
    visit = _party_visit(ctx)
    transfer = dict(_save_sync(ctx, visit), world=visit[0], player_id=visit[1])
    label = "first join receives a full transfer" if cold is None else "verified delta under half the first transfer"
    check(ctx, label, dict(transfer=transfer, cold=cold), join.cache_problems)
    return transfer


def _transfer_report(ctx, instance):
    """Require fresh chat output and named measurements from the live connection."""
    before = Counter(ctx.session_ui(instance)["system"])
    ctx.steam_command(instance, "/perf")

    def report():
        return list((Counter(ctx.session_ui(instance)["system"]) - before).elements())

    who = instance or "host"
    lines = until(ctx, f"[{who}] /perf reports frame times", report,
                  lambda new: [] if any("frame p50" in line for line in new) else ["no new frame p50"], 10)
    connections = ctx.player_command(instance, {"cmd": "status"}).get("line", {}).get("connections")
    check(ctx, f"[{who}] /perf network costs and named RTT/loss rows", dict(lines=lines, connections=connections),
          join.perf_problems)


def scenario_guest_reuses_world_cache(ctx):
    """A fresh guest receives the whole world, then rejoins with the same character and a smaller difference."""
    key = ctx.player_record("client")["key"]
    ctx.restart_client_at_main_menu()
    cold = _world_transfer(ctx, key)
    # The verified library lives across visits in this process. A second restart would discard it.
    ctx.guest_leaves_to_main_menu()
    warm = _world_transfer(ctx, key, cold)
    TRACES.mkdir(parents=True, exist_ok=True)
    path = TRACES / f"{time.strftime('%Y%m%d-%H%M%S')}-world-cache.json"
    path.write_text(json.dumps([cold, warm], indent=2))
    log(f"World join measurements: {path}")
    for instance in ("", "client"):
        _transfer_report(ctx, instance)


def _save_name(number, character, modded):
    stamp = time.strftime("%Y%m%d%H%M%S")
    return f"Save{number}_{character}_{int(modded)}_507269736F6E6572_QASmoke_000001_{stamp}_1_1"


def _guest_join(ctx):
    with observing("guest save verification"):
        status = ctx.player_command("client", {"cmd": "status"})
        return field(field(status, "game", dict), "join", dict)


def _require_reused(ctx, world):
    check(ctx, f"guest loads the verified save for world {world}", _guest_join(ctx).get("timings"),
          lambda row: join.verified_save(row, world))


def _verify_checkpoint(ctx, before):
    last = None

    def advanced():
        nonlocal last
        last = _guest_join(ctx).get("ahead")
        if type(last) is not int or last < 0:
            raise Inconclusive(f"Guest has no verified save count after saving: {last}")
        return last > before

    label = "the guest verifies the host's new save"
    try:
        ctx.wait_for(label, advanced, 60)
    finally:
        sample(ctx, label, dict(before=before, ahead=last),
               [] if type(last) is int and last > before else [f"expected more than {before} verified saves"])


@contextmanager
def host_playthrough(ctx):
    """A real console load changes the catalogue pair. Keep an identical checkpoint under the original pair."""
    previous = _party_visit(ctx)
    with observing("original host playthrough"):
        original = ctx.current_character("")
    before = _guest_join(ctx).get("ahead")
    if type(before) is not int or before < 0:
        raise Inconclusive(f"Guest has no verified save count: {before}")
    chosen = native_save.save_path(ctx, "host", _save_name(901, "0BADF00D", False))
    restore = native_save.save_path(ctx, "host", _save_name(902, original["character"], original["modded"]))
    with ExitStack() as files:
        native_save.checkpoint(ctx, files, chosen, restore)
        _verify_checkpoint(ctx, before)
        ctx.console_on("", f"load {chosen.stem}")
        visit = _party_visit(ctx, previous)
        try:
            _require_reused(ctx, visit[0])
            with observing("host playthrough after the unflagged load"):
                loaded = ctx.current_character("")
            # Check before F5. A mismatched nonzero pair can invalidate the catalogue pointer in Save_Impl.
            check(ctx, f"Unsafe save character after loading {chosen.name}", loaded,
                  lambda r: differences(r, dict(character="0BADF00D", modded=field(r, "game_modded", bool))))
            yield loaded, files
        finally:
            with cleanup(ctx):
                ctx.console_on("", f"load {restore.stem}")
                _party_visit(ctx, visit)
                check(ctx, "reload original playthrough", dict(original=original, now=ctx.current_character("")),
                      join.original_playthrough)


# recorded: 20261127-183227-load-lists-only-playthrough.jsonl, 6 calls (scripts/check_scenarios.py)
# hand-written: R3 allows other playthroughs. Populate the second from the same F5 used to check Save_Impl.
def scenario_host_quicksaves_after_loading_unflagged_save(ctx):
    """After loading an unflagged save, F5 uses the loaded character and the game's modded flag (35749).
    The host's Journal shows that character's saves, then both playthroughs and Show all saves."""
    with host_playthrough(ctx) as (loaded, files):
        if not loaded["game_modded"]:
            raise Inconclusive("The unflagged-load regression requires a modded game")
        other = native_save.save_path(ctx, "host", _save_name(900, "0C0FFEE0", False))
        native_save.unused(ctx, other, setup=True)
        quick = ctx.make_host_quicksave()
        pair = _check_quicksave(ctx, files, loaded, quick)
        for source in pair:
            target = other.with_suffix(source.suffix)
            with source.open("rb") as src, target.open("xb") as dest:
                try:
                    shutil.copyfileobj(src, dest)
                    dest.flush()
                finally:
                    files.callback(native_save.remove_created, target, os.fstat(dest.fileno()))
        expected = {loaded["character"], "0C0FFEE0"}
        with observing("host catalogue scan"):
            characters = ctx.scan_saves("").get("characters")
        check(ctx, "host scan contains both playthroughs", characters,
              lambda seen: [f"missing {c}" for c in sorted(expected.difference(seen))])
        check(ctx, "Host Load needs active saves, both characters and Show all saves", ctx.journal_character_rows(""),
              lambda r: join.catalogue_problems(r, expected | {"FFFFFFFF"}))


def _check_quicksave(ctx, files, loaded, quick):
    pair = solo_save.own(ctx, files, quick)
    check(ctx, "quicksave names the loaded character", dict(stem=quick.stem, character=loaded), join.quicksave_problems)
    return pair


def scenario_guest_quicksaves_after_loading_unflagged_save(ctx):
    """Load an unflagged solo save, visit as the kept guest, then check the solo inventory, F5 and Journal."""
    kept = ctx.player_record("guest")
    character = "0BADF00D"
    name = _save_name(904, character, False)
    folder = native_save.save_path(ctx, "guest", name).parent
    # F5 can retire an earlier quicksave. Never borrow a playthrough or an orphan co-save.
    for path in folder.iterdir():
        fields = path.stem.split("_")
        if len(fields) > 1 and fields[1].upper().zfill(8) == character:
            raise ctx.failure(f"The guest already has files for character {character}")

    ctx.guest_leaves_to_main_menu()
    with ExitStack() as files:
        _solo_from_menu(ctx, "guest", "coc QASmoke")
        try:
            loaded, solo = _unflagged_solo(ctx, files, name, character, kept)
            restored = _visit_and_restore(ctx, loaded, solo, kept["key"])
            _check_quicksave(ctx, files, restored, ctx.make_quicksave("guest"))
            check(ctx, "Guest Journal includes the restored playthrough", ctx.journal_character_rows("guest"),
                  lambda r: join.catalogue_problems(r, [character]))
        finally:
            with cleanup(ctx):
                if not main_menu_ready(ctx.guest.read_status(live=True) or {}):
                    ctx.quit_to_main_menu("guest")
                    ctx.wait_for("the guest returns to the main menu",
                                 lambda: main_menu_ready(ctx.guest.read_status(live=True) or {}), 60)
                ctx.joins_picking("returns as the original guest", "kept", key=kept["key"])


def _unflagged_solo(ctx, files, name, character, kept):
    gold = ctx.player_record("guest")["items"].get("0:F", 0)
    extra = 17 if gold + 17 != kept["items"].get("0:F") else 18
    ctx.console_on("guest", f"player.additem f {extra}")
    until(ctx, "the solo inventory has distinct gold", lambda: ctx.player_record("guest").get("items"),
          lambda items: [] if items.get("0:F") == gold + extra else [f"expected {gold + extra} gold"], 15, setup=True)
    solo_save.console_save(ctx, files, "guest", name)
    _solo_from_menu(ctx, "guest", f"load {name}")
    loaded = check(ctx, "unflagged solo load in a modded game", ctx.current_character("guest"),
                   lambda r: differences(r, dict(character=character, modded=False, game_modded=True)))
    solo = check(ctx, f"solo gold after loading {name}", ctx.player_record("guest").get("items"),
                 lambda items: [] if items.get("0:F") == gold + extra else [f"expected {gold + extra} gold"])
    return loaded, solo


def _visit_and_restore(ctx, loaded, solo, key):
    try:
        ctx.joins_picking("visits before saving again", "kept", key=key)
        check(ctx, "kept guest has a different inventory", ctx.player_record("guest").get("items"),
              lambda items: ["kept guest still has the solo inventory"] if items == solo else [])
    except BaseException:
        with cleanup(ctx):
            ctx.disconnect_client()
        raise
    # A failed departure must stop the story before F5.
    ctx.disconnect_client()
    until(ctx, "the restored solo game takes input", lambda: ctx.takes_input("guest"),
          lambda ready: [] if ready else ["no input after leaving"], 30)
    check(ctx, "leaving restores the solo inventory", dict(items=ctx.player_record("guest").get("items")),
          lambda row: differences(row, {"items": solo}))
    return check(ctx, "Unsafe save character after the guest's return", ctx.current_character("guest"),
                 lambda r: differences(r, dict(loaded, modded=True)))


# recorded: 20261121-011548-guest-summons-familiar.jsonl, 6 calls, the commander's check and the players' names added (PR #88 review) (scripts/check_scenarios.py)
# hand-written: watch the same familiar before the host saves and loads with its effect active.
def scenario_host_loads_active_summon(ctx):
    """Both games show the spectral familiar commanded by the guest. Only the host runs it.
    Saving while it is active and reloading clears the summon effect and frees the guest's instant caster."""
    summon = 0x640B6
    with _summon_active(ctx, summon):
        ctx.host_loads_party(False)
        row = until(ctx, "[guest] readable player snapshot after reload", lambda: _caster(ctx),
                    join.caster_readable, 10)
        check(ctx, "[guest] no stuck caster or summon after reload", row, lambda r: join.summon_problems(r, summon))


def _caster(ctx):
    snap = ctx.player_snapshot("client")
    effects = field(snap, "effects", list)
    return dict(casting=(snap.get("state") or {}).get("casting"), spells=[field(e, "spell", int) for e in effects])


@contextmanager
def _summon_active(ctx, summon):
    had_spell = ctx.has_spell("client", 0x14, summon)
    cast_started = added_lockpick = False
    try:
        ctx.name_players()
        ctx.give_spell("client", summon)
        cast_started = True
        ctx.cast_spell("client", None, summon)

        def active(spells):
            return [] if summon in spells else [f"Conjure Familiar {summon:X} inactive"]

        ctx.find("Familiar", "familiar")
        ctx.expect("familiar", "agree")
        for who in ("host", "guest"):
            actor = ctx.resolve("familiar", who)
            check(ctx, f"[{who}] the familiar shows its spectral shader", ctx.actor_snapshot(who, actor).get("visuals"),
                  lambda seen: magic.visuals(seen, [0x3B6CB]))
        ctx.expect_commanded("familiar", "guest_player")
        ctx.expect("familiar", "guest_npcs", seconds=5)
        until(ctx, "[guest] Conjure Familiar is active before saving", lambda: ctx.effect_spells("client"),
              active, 10, setup=True)
        with observing("guest record before adding a lockpick"):
            record = ctx.player_record("client")
            key = field(record, "key", str)
            items = field(record, "items", dict)
            lockpicks = field(items, "0:A", int) + 1 if "0:A" in items else 1
        ctx.console_on("client", "player.additem a 1")
        added_lockpick = True
        until(ctx, "[host] keeps a post-cast guest record", lambda: _kept(ctx, key),
              lambda r: join.lockpick_problems(r, lockpicks), 15, setup=True)
        check(ctx, "[guest] still summoning at save", ctx.effect_spells("client"), active, setup=True)
        yield
    finally:
        if added_lockpick:
            with cleanup(ctx):
                ctx.console_on("client", "player.removeitem a 1")
        if cast_started:
            with cleanup(ctx):
                ctx.console_on("client", f"player.dispel {summon:X}")
            with cleanup(ctx):
                if copy := ctx.player_copy(""):
                    ctx.console_on("", f"{copy:X}.dispel {summon:X}")
        if not had_spell:
            with cleanup(ctx):
                ctx.console_on("client", f"player.removespell {summon:X}")
        with cleanup(ctx):
            ctx.unstage()


def scenario_guest_joins_elsewhere(ctx):
    """Rejoin from Riverwood. Find the dead chicken anew by subject in each visit."""
    chicken, subject, _ = ctx.spawn_host_npc("000FA6D9")
    try:
        ctx.console_on("", f"{chicken:X}.kill")
        until(ctx, "[guest] the chicken's copy is dead", lambda: _chicken(ctx, subject),
              join.dead_copy_problems, 5)
        ctx.disconnect_client()
        before = ctx.player_cell("client")
        if before is None:
            raise Inconclusive("missing cell before travel to Riverwood")
        ctx.console_on("client", "coc Riverwood")
        until(ctx, "[guest] in Riverwood, out of the session",
              lambda: dict(cell=ctx.player_cell("client"), input=ctx.takes_input("client")),
              lambda r: differences(r, {"input": True}) + (["cell unchanged"] if field(r, "cell", int) == before else []),
              60, setup=True)
        ctx.rejoin_client()
        ctx.players_together("the guest joined from Riverwood")
        until(ctx, "the games agree on every actor", ctx.check_desync, list, 5)
        until(ctx, "[guest] the chicken's copy is dead after joining",
              lambda: _chicken(ctx, subject), join.dead_copy_problems, 5)
    finally:
        with cleanup(ctx):
            if ctx.game_state("client").get("online") is False:
                ctx.rejoin_client()
            ctx.players_together("the guest is back with the host")
        with cleanup(ctx):
            ctx.remove_host_npc(chicken)


def _chicken(ctx, subject):
    status = ctx.guest.read_status(live=True)
    actors = field(status, "actors", dict)
    matches = [form for form, state in actors.items() if field(state, "session_id", int) == subject]
    row = dict(subject=subject, matches=matches)
    if len(matches) == 1:
        form = matches[0]
        row["placement"] = ctx.actor_place("client", int(form))
        actor = field(status, "world", dict).get(str(form)) or {}
        row["dead"] = (actor.get("state") or {}).get("dead")
    return row
