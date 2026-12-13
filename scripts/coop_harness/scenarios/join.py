"""Scenarios join for the co-op harness."""
import json
import math
import os
import shutil
import time
from collections import Counter
from contextlib import ExitStack, contextmanager
from uuid import uuid4

from . import native_save, solo_save
from .inventory import lines_since
from ..actions.join import _party_visit, _save_sync
from ..common import (
    ARMSMAN,
    BODY_CATEGORY,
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
from ..errors import TestFailure
from ..game import between_visits, main_menu_ready, player_loaded
from ..utilities import log
from ..comparisons import (
    distance,
    world_differences,
)


def _solo_from_menu(ctx, instance, command):
    game = ctx.game(instance)
    if not main_menu_ready(game.read_status() or {}):
        ctx.quit_to_main_menu(instance)
    ctx.wait_for("the main menu is ready", lambda: main_menu_ready(game.read_status() or {}), 60)
    ctx.console_on(instance, command)
    ctx.wait_for(f"solo game ready after {command}",
                 lambda: between_visits(game.read_status() or {}) and ctx.takes_input(instance), 120)


def _checkpoint(ctx, files, instance, name=None):
    path = native_save.save_path(ctx, instance, name or "Session" + uuid4().hex[:16])
    native_save.unused(ctx, path)
    ctx.console_on(instance, f"save {path.stem}")
    solo_save.own(ctx, files, path)
    return path.stem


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
        saved = _checkpoint(ctx, files, "", _save_name(903, own["character"], own["modded"]))
        if cold or menu:
            ctx.restart_client_at_main_menu()
        else:
            ctx.guest_leaves_to_main_menu()
        ctx.wait_on("", "the local guest's copy leaves", lambda actors: ctx.other_player(actors) is None)
        ctx.player_command("", {"cmd": "leave_session"})
        ctx.wait_for("the host ends local admission", lambda: between_visits(ctx.host.read_status() or {}), 120)
        try:
            _solo_from_menu(ctx, "", "coc QASmoke")
            if not menu:
                _solo_from_menu(ctx, "client", "coc QASmoke")
            ctx.steam_accounts()
            yield files
        finally:
            try:
                ctx.leave_steam("client")
            finally:
                ctx.leave_steam("")
                _solo_from_menu(ctx, "", f"load {saved}")
                if ctx.player_record("").get("key") != host or original not in ctx.kept_records(""):
                    raise ctx.failure("the original party did not return with the host checkpoint")
                ctx.start_session("", _game=ctx.host)
            ctx.joins_picking("returns to the local party", "kept", key=original)


def _steam_departure(ctx, visit):
    ctx.leave_steam("client")

    def gone():
        host = ctx.steam_status("")
        status = ctx.host.read_status() or {}
        actors = status.get("world", {})
        return (host["session"]["state"] == "hosting" and host["session"]["lobby"] == visit["lobby"]
                and host.get("in_party") is True and host.get("players") == [] and host.get("copies") == []
                and player_loaded(status) and "20" in actors and str(visit["copy"]) not in actors)
    ctx.wait_for("the same Steam host releases the guest seat and native copy", gone, 45)


def scenario_guest_joins_by_invite(ctx):
    """A loaded guest accepts a Steam invite. Both HUDs list the other player until the guest leaves."""
    with _steam_games(ctx):
        visit = ctx.client_accepts_steam_invite()
        for instance, name in (("", visit["guest_name"]), ("client", visit["host_name"])):
            ctx.wait_for(f"the party panel lists {name}",
                         lambda: ctx.session_ui(instance)["party"] == [name], 10)
        _steam_departure(ctx, visit)


def _require_full_transfer(ctx, timing):
    size, elapsed = timing.get("payload_bytes"), timing.get("transfer_ms")
    if (any(timing.get(field) is not False for field in ("from_store", "against_held", "retried"))
            or type(size) is not int or size < 500_000 or type(elapsed) not in (int, float) or not 0 < elapsed < 4000):
        raise ctx.failure(f"Expected a whole Steam transfer of at least 500000 bytes in under 4000 ms: {timing}")
    log(f"[guest] {size} bytes crossed Steam and verified in {elapsed:.0f} ms")


def scenario_steam_join_sends_save_fast(ctx):
    """A fresh guest process with no held save receives the whole world through Steam in under four seconds."""
    with _steam_games(ctx, cold=True):
        _require_full_transfer(ctx, ctx.client_accepts_steam_invite()["timings"])


def scenario_loaded_save_hosts_then_joins_friend(ctx):
    """A player loads a save, invites a friend to host alone, then accepts the friend's invite instead."""
    with _steam_games(ctx) as files:
        saved = _checkpoint(ctx, files, "client")
        _solo_from_menu(ctx, "client", f"load {saved}")
        solo = ctx.invite_steam_friend("client", "")
        if solo.get("players") != [] or solo.get("player_id") != 1:
            raise ctx.failure(f"The loaded game did not host alone: {solo}")
        visit = ctx.client_accepts_steam_invite()
        if visit["lobby"] == solo["session"]["lobby"]:
            raise ctx.failure("the joining game stayed in its own lobby")
        name = ctx.player_record("client")["name"]
        ctx.wait_for(f"the new host announces {name}",
                     lambda: f"{name} joined the party." in ctx.session_ui("")["system"], 10)
        _steam_departure(ctx, visit)


def _guest_chat(ctx, step, before=None, refusal=None, *, expected=1):
    """Compare open chat pages. Closed chat can expire during door loads (ShownChatLines, cShownFor)."""
    ctx.wait_for("[guest] ready to read chat", lambda: ctx.takes_input("client"), 10)
    if ctx.session_ui("client")["open"]:
        raise ctx.failure(f"[guest] chat already open after {step}")

    def history():
        view = ctx.session_ui("client")
        if not view["open"]:
            return None
        if before is not None:
            added = lines_since(before, view["system"])
            if expected == 0 and len(added) == len(view["system"]):
                raise ctx.failure(f"[guest] chat lost the previous page during {step}")
            count = added.count(refusal)
            if count > expected:
                raise ctx.failure(f"[guest] {step} added {count} refusal lines, expected {expected}")
            if count < expected:
                return None
        return view

    ctx.tap_key("client", ENTER_KEY)
    try:
        return ctx.wait_for(f"[guest] chat for {step}", history, 10)["system"]
    finally:
        if ctx.session_ui("client")["open"]:
            ctx.tap_key("client", ESCAPE_KEY)
            ctx.wait_for("[guest] chat closes", lambda: not ctx.session_ui("client")["open"], 5)


def scenario_guest_cannot_save(ctx):
    """Console save, F5 and door autosaves write nothing for a guest. Chat explains each refusal,
    with one autosave explanation per visit. The host can still save."""
    ctx.disconnect_client()
    ctx.rejoin_client()  # a new session: the autosave's notice is due again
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
        ctx.both_go(HOME_CELL)
    if written := ctx.save_files("client") - before:
        raise ctx.failure(f"[client] wrote saves while a guest: {sorted(written)}")
    _game = ctx.game('')
    host_save = _game.my_games / "Saves" / "SkyrimCoopHostSave.ess"
    host_save.unlink(missing_ok=True)
    try:
        ctx.console_on("", "save SkyrimCoopHostSave")
        ctx.wait_for("[host] its save is written", host_save.exists, 10, _game=_game)
    finally:
        host_save.unlink(missing_ok=True)
        host_save.with_suffix(".skse").unlink(missing_ok=True)

def scenario_guest_cannot_load(ctx):
    """Chat explains why console load and quickload are refused. The Journal's Load lists no saves or characters
    (`SaveList::Limit::kNothing`), even when a real save exists."""
    _game = ctx.game()
    ctx.disconnect_client()
    ctx.joins_with_world("stages an authorized load before refusing player loads")
    name = f"GuestLoadRefused_{int(time.time())}"
    checkpoint = ctx.save_game("", name)
    ctx.wait_for("the host writes a real save to try loading", ctx.saves_written(checkpoint), 15)
    # A real file ensures the refusal precedes the engine opening it. This is test setup, not a guest save.
    target = ctx.save_file("client", name)
    shutil.copy2(checkpoint, target)
    shutil.copy2(checkpoint.with_suffix(".skse"), target.with_suffix(".skse"))
    # A quicksave of the loaded character gives the guest's Load menu a genuine selectable entry.
    quick = ctx.make_host_quicksave()
    quick_target = ctx.save_file("client", quick.stem)
    copied = []
    for source in (quick, quick.with_suffix(".skse")):
        destination = quick_target.with_suffix(source.suffix)
        if not destination.exists():
            shutil.copy2(source, destination)
            copied.append(destination)
    try:
        chat = _guest_chat(ctx, "the start of the load checks")
        ctx.console_on("client", f"load {name}")
        chat = _guest_chat(ctx, "console load", chat, LOAD_REFUSAL)
        ctx.press_key("client", QUICKLOAD_KEY)
        _guest_chat(ctx, "quickload", chat, LOAD_REFUSAL)
        listed = ctx.journal_character_rows("client")
        if listed["rows"] or listed["saves"]:
            raise ctx.failure(f"the guest's Journal Load still lists {listed['saves']} saves and characters {listed['rows']}")
        ctx.wait_for("closing the Load menu gives control back to the guest",
                 lambda: not ({"Journal Menu", "Fader Menu"} & ctx.menus("client")) and ctx.takes_input("client"), 10)
        if not ctx.game_state("client").get("online"):
            raise ctx.failure("the refused load disconnected the guest")
    finally:
        for path in (target, target.with_suffix(".skse"), checkpoint, checkpoint.with_suffix(".skse"), *copied):
            path.unlink(missing_ok=True)

def scenario_host_menu_loads_party(ctx):
    """The host selects a save from the System Load menu, a newer one above it: both games load the chosen one and
    keep their saved characters and places."""
    ctx.host_loads_party(False, menu=True)

def scenario_host_quickloads_party(ctx):
    """The host presses quicksave then quickload: both games load it and rejoin as their saved characters."""
    ctx.host_loads_party(True)

def scenario_guest_arrival_leaves_host_in_place(ctx):
    """The client's game starts again at the main menu and joins with the host's world, as a friend joining: the host's
    player stays where it stands. When it moves, the failure says when (the host's frames, harness body_trace) and
    what the host's game logged around then (its copy of the client spawning, where)."""
    _game = ctx.game()
    start = ctx.player_snapshot("")["placement"]["position"]
    _game = ctx.game('')
    if not (_game.rpc({"cmd": "body_trace", "refs": [0x14]}) or {}).get("ok"):
        raise ctx.failure("[host] the body trace did not start")
    _, mark = ctx.log_trail("", 1 << 62)
    frames = []
    def take(stop=False):
        _game = ctx.game('')
        frames.extend((_game.rpc({"cmd": "body_trace", **({"stop": True} if stop else {})}, timeout=10) or {}).get("entries", []))
    try:
        ctx.restart_client_at_main_menu()
        ctx.joins_with_world("arrives")
        if copy := ctx.player_copy(""):
            _game = ctx.game('')
            _game.rpc({"cmd": "body_trace", "refs": [copy]})
        arrived = time.time()
        ctx.wait_for("[host] its frames cover 2 s after the arrival", lambda: take() or (frames and frames[-1]["t"] / 1e6 > arrived + 2), 10, _game=_game)
    finally:
        take(stop=True)
    folder = TRACES / f"{time.strftime('%Y%m%d-%H%M%S')}-guest-arrival"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "bodies.json").write_text(json.dumps(frames))
    host = [f for f in frames if f["id"] == 0x14 and f.get("position")]
    moves = [(b["t"] / 1e6, math.dist(a["position"], b["position"]), b["position"]) for a, b in zip(host, host[1:])
             if math.dist(a["position"], b["position"]) > 0.1]
    end = ctx.player_snapshot("")["placement"]["position"]
    if math.dist(start[:2], end[:2]) > 10:
        lines, _ = ctx.log_trail("", mark)
        first = moves[0][0] if moves else time.time()
        around = [f"{l['time_ms'] / 1000 - first:+.2f}s {l['text']}" for l in lines if abs(l["time_ms"] / 1000 - first) < 1.5]
        traced = f"{len(host)} frames traced" + (f" from {[round(v) for v in host[0]['position']]} to "
                                                 f"{[round(v) for v in host[-1]['position']]}" if host else "")
        raise ctx.failure(f"[host] its player moved {math.dist(start[:2], end[:2]):.0f} units while the client arrived "
                          f"({[round(v) for v in start]} to {[round(v) for v in end]}; {traced}): "
                          f"{len(moves)} frames moved, the first at {time.strftime('%H:%M:%S', time.localtime(first))} "
                          f"({', '.join(f'{d:.1f}' for _, d, _ in moves[:8])} units); the host's log around it: "
                          + " | ".join(around[-25:]) + f" (frames: {folder / 'bodies.json'})")


def scenario_guest_brings_character_into_hosts_world(ctx):
    """A friend new to the host's save joins from a game of its own (a direct connection): its game takes its
    character (level 9, Armsman, Firebolt, an iron sword), receives the host's save and loads it, and plays that
    character in the host's world, which the host's game then keeps."""
    existing = set(ctx.kept_records(""))
    ctx.guest_leaves_to_main_menu()
    ctx.console_on("client", "coc QASmoke")
    ctx.wait_for("[client] starts a fresh solo character",
                 lambda: player_loaded(status := ctx.guest.read_status() or {}) and between_visits(status), 90)
    for line in ("player.setlevel 9", "player.addperk BABE4", "player.addspell 12FD0", f"player.additem {IRON_SWORD:X} 1"):
        ctx.console_on("client", line)
    own = ctx.player_record("client")
    if own["level"] != 9 or ARMSMAN not in own["perks"] or FIREBOLT_SPELL not in own["spells"]:
        raise ctx.failure(f"[client] its own character did not take the changes: {own}")
    try:
        ctx.joins_picking("from its own game", "bring", name=own["name"])
    finally:
        if ctx.game_state("client").get("online") is not True and not ctx.join_status("client").get("joining"):
            ctx.rejoin_client()
    record = ctx.player_record("client")
    key = record["key"]
    if key in existing:
        raise ctx.failure(f"[client] its fresh solo character replaced a kept character {key}")
    for what, ok in (("level 9", record["level"] == 9), ("Armsman", ARMSMAN in record["perks"]),
                     ("Firebolt", FIREBOLT_SPELL in record["spells"]), ("the sword", f"0:{IRON_SWORD:X}" in record["items"]),
                     ("its name", record["name"] == own["name"])):
        if not ok:
            raise ctx.failure(f"[client] plays another character in the host's world: no {what} ({record})")
    ctx.wait_for("[host] keeps the character the client brought",
             lambda: (kept := ctx.kept_records("").get(key)) and kept["level"] == 9 and ARMSMAN in kept["perks"], 15)
    gap = distance(ctx.my_position(""), ctx.my_position("client"))
    if gap < 80 or gap > 250:
        raise ctx.failure(f"the joining player stands {gap:.0f} units from the host; expected room beside it")
    ctx.wait_for("both joining players settle without pushing each other",
             ctx.comes_to_rest(lambda: ctx.my_position("client"), still=1), 10)

def poses_end_as_hosts(ctx):
    """A join's load replays the cell's animated objects' last animation (QASmoke's cover plates): they end where the
    host's are."""
    differences = {}
    def poses_agree():
        nonlocal differences
        differences = {form: fields["pose"] for form, fields in
                       world_differences(ctx.world_state(""), ctx.world_state("client")).items() if "pose" in fields}
        return not differences
    try:
        ctx.wait_for("[client] the loaded cell's animated objects end as the host's", poses_agree, 10)
    except TestFailure as error:
        raise ctx.failure(f"{error}: {differences}") from None

def _check_created(ctx, appearance, key, copy):
    made, mine, made_tints = appearance
    sections = list(mine)
    base_sections = lambda: {flag: ctx.form_save("client", 0x14, base=True, flags=flag)["data"] for flag in sections}
    after = ctx.player_snapshot("client").get("identity") or {}
    for what in ("name", "race", "female", "weight"):
        if after.get(what) != made[what]:
            raise ctx.failure(f"[client] its {what} in the host's world is {after.get(what)!r}, made {made[what]!r}")
    tint_key = lambda tint: (tint["name"], tint["color"], round(tint["alpha"], 3))
    if (now_tints := sorted(map(tint_key, ctx.player_record("client")["tints"]))) != sorted(map(tint_key, made_tints)):
        lost = sorted(set(map(tint_key, made_tints)) - set(now_tints))[:5]
        raise ctx.failure(f"[client] its face tints in the host's world are not the ones it made: {len(now_tints)} "
                          f"masks, {len(made_tints)} made; missing {lost}")
    now = base_sections()
    if differ := [f"{flag:#x} ({ctx.section_shown(mine[flag])} -> {ctx.section_shown(now[flag])})" for flag in sections if now[flag] != mine[flag]]:
        raise ctx.failure(f"[client] its base in the host's world saves other bytes than the character it made, "
                          f"in the sections of change flags {', '.join(differ)}")
    kit = {"0:3C9FE": 1, "0:3CA00": 1}
    actual_kit = {k: v for k, v in ctx.player_record("client")["items"].items() if k != "0:F"}
    if actual_kit != kit:
        raise ctx.failure(f"[client] the starting kit changed: {actual_kit}, expected {kit}")
    _game = ctx.game('')
    seen = ctx.actor_snapshot("", copy).get("identity") or {}
    for what in ("name", "race", "female", "weight"):
        if seen.get(what) != made[what]:
            raise ctx.failure(f"[host] its copy of the client has {what} {seen.get(what)!r}, made {made[what]!r}")
    if differ := ctx.copy_base_differences(copy):
        raise ctx.failure(f"[host] its copy's base {copy:X} saves other bytes than the client's own, in the sections of "
                          f"change flags {differ}")
    ctx.wait_for("[host] the copy carries the starting kit",
             lambda: ctx.item_count("", copy, 0x3C9FE) == 1 and ctx.item_count("", copy, 0x3CA00) == 1, 15, _game=_game)
    for spell in (0x12FCD, 0x12FCC, 0xAA01D, 0xAA01E):  # the Khajiit's
        if not ctx.has_spell("client", 0x14, spell) or not ctx.has_spell("", copy, spell):
            raise ctx.failure(f"starting spell {spell:X} did not survive arrival on both games")
    ctx.waits_until_same(f"[host] its copy {copy:X} wears the face the client made", lambda: ctx.copy_face_differences(copy), 15)
    ctx.wait_for("[host] keeps the character the client made",
             lambda: (kept := ctx.kept_records("").get(key)) and kept["name"] == NEW_CHARACTER_NAME, 15, _game=_game)


def _check_return(ctx):
    if (ctx.player_snapshot("client").get("identity") or {}).get("name") != NEW_CHARACTER_NAME:
        raise ctx.failure("the next invite did not restore the newly kept character")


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
            _checkpoint(ctx, files, "")
            ctx.restart_client_at_main_menu()
            ctx.joins_picking("the next invite loads the kept character", "kept", key=key)
            _check_return(ctx)
    finally:
        ctx.restart_client(load_order, dropped=bool(ctx.game_state("client").get("online")))
        ctx.joins_picking("returns as the original guest", "kept", key=original)


def scenario_first_time_join_by_invite(ctx):
    """Create a character from the main menu through Steam, then return as that character by a second invite."""
    with _steam_games(ctx, menu=True) as files:
        visit = ctx.client_accepts_steam_invite("new")
        _check_created(ctx, visit["appearance"], visit["key"], visit["copy"])
        _checkpoint(ctx, files, "")
        _steam_departure(ctx, visit)
        ctx.restart_client_at_main_menu(steam=True)
        ctx.client_accepts_steam_invite("kept", key=visit["key"])
        _check_return(ctx)


def scenario_race_menu_tab_after_race_change(ctx):
    """The guest's player opens the race menu and twice changes race (Up, then Down after the previous-category
    arrow) and clicks the next-category arrow once: Body opens each time (RaceSexMenu 52387, race-menu.md)."""
    _game = ctx.game('client')
    load_order = ctx.load_order_file(_game=_game).read_bytes()
    race = lambda: (ctx.player_snapshot("client").get("identity") or {}).get("race")
    category = lambda: ctx.race_panel("_CategoriesList.selectedIndex")
    try:
        ctx.console_on("client", "showracemenu")
        ctx.wait_for("[client] the race menu opens", lambda: ctx.race_panel("_SubList1.selectedIndex") is not None, 30, _game=_game)
        for key in (UP_KEY, DOWN_KEY):
            if category() != 0:
                ctx.clicks_race_tab(back=True)
                ctx.wait_for("[client] the race menu is back on Race", lambda: category() == 0, 10, explain=ctx.race_menu_state, _game=_game)
            index, worn = ctx.race_panel("_SubList1.selectedIndex"), race()
            if index is None or worn is None:
                raise ctx.failure(f"[client] no race highlight or race to start from: {index}, {worn}")
            ctx.tap_key("client", key)
            ctx.wait_for("[client] the race list takes the press", lambda: ctx.race_panel("_SubList1.selectedIndex") not in (None, index),
                         5, explain=ctx.race_menu_state, _game=_game)
            ctx.wait_for("[client] the engine puts on the highlighted race", lambda: race() not in (None, worn), 15, _game=_game)
            ctx.clicks_race_tab()
            ctx.wait_for("[client] the race menu opens Body", lambda: category() == BODY_CATEGORY, 10, explain=ctx.race_menu_state, _game=_game)
            if (now := category()) != BODY_CATEGORY:
                raise ctx.failure(f"[client] one click went past Body to category {now}")
    finally:  # the duo's character again, in QASmoke, joined
        ctx.restart_client(load_order, dropped=bool(ctx.game_state("client").get("online")))
        ctx.rejoin_client()

def scenario_guest_changes_looks_in_session(ctx):
    """The client's player changes its looks while joined: in the race menu (showracemenu: a war paint, a nose, eyes,
    hair, a new name), then by catching vampirism (its race switches to the Nord vampire's, by setrace as the disease's
    script does). Each time the host's existing copy changes: its base saves the client's bytes and its head is painted
    with the tints the client's head shows, a vampire's pale skin too (CharacterService::OnPlayerLooksChange,
    HostCharacters::OnRespawn). The client's game then starts again as the duo's."""
    _game = ctx.game('client')
    load_order = ctx.load_order_file(_game=_game).read_bytes()
    copy = ctx.player_copy("")
    try:
        ctx.console_on("client", "showracemenu")
        ctx.wait_for("[client] the race menu opens", lambda: ctx.race_panel("_SubList2.selectedIndex") is not None, 30, _game=_game)
        ctx.styles_character()
        ctx.finishes_race_menu("finishes and names the character again", "Restyled")
        ctx.wait_for("[client] plays on, the race menu closed", lambda: RACE_MENU not in ctx.menus("client") and ctx.takes_input("client"), 30, _game=_game)
        ctx.waits_until_same("[host] its existing copy wears the client's new looks",
                         ctx.client_copy_looks_differences, 30)
        if ctx.player_copy("") != copy:
            raise ctx.failure("the race menu replaced the existing copy")
        ctx.console_on("client", "player.setrace NordRaceVampire")
        ctx.wait_for("[host] its existing copy changes to a vampire", lambda: ctx.player_race_on_host("client") == NORD_VAMPIRE_RACE, 30, _game=_game)
        ctx.waits_until_same("[host] its vampire copy wears the client's looks, its pale skin too",
                         ctx.client_copy_looks_differences, 30)
        if ctx.player_copy("") != copy:
            raise ctx.failure("the vampire change replaced the existing copy")
    finally:  # the duo's character again, in QASmoke, joined
        ctx.restart_client(load_order, dropped=bool(ctx.game_state("client").get("online")))
        ctx.rejoin_client()


def _world_transfer(ctx, key, cold=None):
    """One fresh admission. Only a difference against a verified image can satisfy the second join."""
    ctx.joins_picking("rejoins with a warm cache" if cold else "joins with a cold cache", "kept", key=key)
    visit = _party_visit(ctx)
    sample = dict(_save_sync(ctx, visit), world=visit[0], player_id=visit[1])
    if sample["reused"] or sample["retried"] or not sample["world_bytes"]:
        raise ctx.failure(f"Expected a measured transfer without a retry: {sample}")
    if cold is None:
        if sample["prefix"]:
            raise ctx.failure(f"The first join already used a prefix: {sample}")
    elif (sample["world"] != cold["world"] or not sample["prefix"]
          or 2 * sample["world_bytes"] >= cold["world_bytes"]):
        raise ctx.failure(f"Expected a delta under half the first transfer in the same world: {sample} after {cold}")
    return sample


def _transfer_report(ctx, instance):
    """Require new output from the rendered chat and named measurements from the live connection."""
    before = Counter(ctx.session_ui(instance)["system"])
    ctx.steam_command(instance, "/perf")

    def report():
        new = Counter(ctx.session_ui(instance)["system"]) - before
        return list(new) if any("frame p50" in line for line in new) else None

    def measured(row):
        return (isinstance(row, dict) and isinstance(row.get("player"), str) and row["player"].strip()
                and type(row.get("rtt_ms")) is int and row["rtt_ms"] >= 0
                and type(row.get("loss_percent")) in (int, float) and 0 <= row["loss_percent"] <= 100)

    who = instance or "host"
    lines = ctx.wait_for(f"[{who}] /perf reports frame times", report, 10)
    connections = ctx.player_command(instance, {"cmd": "status"}).get("line", {}).get("connections")
    if (not any(line.startswith("Network messages:") for line in lines)
            or not isinstance(connections, list) or not connections or not all(map(measured, connections))):
        raise ctx.failure(f"[{who}] expected /perf network costs and named RTT/loss rows, got {lines}, {connections}")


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
    return ctx.player_command("client", {"cmd": "status"}).get("game", {}).get("join", {})


def _require_reused(ctx, world):
    timing = _guest_join(ctx).get("timings", {})
    if (timing.get("outcome") != "joined" or timing.get("world") != world
            or timing.get("from_store") is not True or timing.get("retried") is not False
            or type(timing.get("payload_bytes")) is not int or timing["payload_bytes"] != 0):
        raise ctx.failure(f"Guest did not load the verified save for world {world}: {timing}")


@contextmanager
def host_playthrough(ctx):
    """A real console load changes the catalogue pair. Keep an identical checkpoint under the original pair."""
    previous = _party_visit(ctx)
    original = ctx.current_character("")
    before = _guest_join(ctx).get("ahead")
    if type(before) is not int or before < 0:
        raise ctx.failure(f"Guest has no verified save count: {before}")
    chosen = native_save.save_path(ctx, "host", _save_name(901, "0BADF00D", False))
    restore = native_save.save_path(ctx, "host", _save_name(902, original["character"], original["modded"]))
    with ExitStack() as files:
        native_save.checkpoint(ctx, files, chosen, restore)
        ctx.wait_for("the guest verifies the host's new save",
                     lambda: type(n := _guest_join(ctx).get("ahead")) is int and n > before, 60)
        ctx.console_on("", f"load {chosen.stem}")
        visit = _party_visit(ctx, previous)
        try:
            _require_reused(ctx, visit[0])
            loaded = ctx.current_character("")
            # Check before F5. A mismatched nonzero pair can invalidate the catalogue pointer in Save_Impl.
            if loaded["character"] != "0BADF00D" or loaded["modded"] != loaded["game_modded"]:
                raise ctx.failure(f"Unsafe save character after loading {chosen.name}: {loaded}")
            yield loaded, files
        finally:
            ctx.console_on("", f"load {restore.stem}")
            _party_visit(ctx, visit)
            now = ctx.current_character("")
            # A coc starts with id zero and no flag. Loading id zero can adopt the game's flag (442580).
            normalized = (original["character"] == "00000000" and now == dict(original, modded=original["game_modded"]))
            if now != original and not normalized:
                raise ctx.failure(f"Reloading the original playthrough changed {original} to {now}")


def check_host_catalogue(ctx):
    """R3 permits the host to load other playthroughs. The guest still gets an empty Journal."""
    with host_playthrough(ctx) as (loaded, files):
        other = native_save.save_path(ctx, "host", _save_name(900, "0C0FFEE0", False))
        native_save.unused(ctx, other)
        quick = ctx.make_host_quicksave()
        for source in solo_save.own(ctx, files, quick):
            target = other.with_suffix(source.suffix)
            with source.open("rb") as src, target.open("xb") as dest:
                try:
                    shutil.copyfileobj(src, dest)
                    dest.flush()
                finally:
                    files.callback(native_save.remove_created, target, os.fstat(dest.fileno()))
        expected = {loaded["character"], "0C0FFEE0"}
        seen = ctx.scan_saves("")["characters"]
        if not expected.issubset(seen):
            raise ctx.failure(f"Host scan missed a playthrough: {seen}, expected {expected}")
        listed = ctx.journal_character_rows("")
        if (type(listed["saves"]) is not int or listed["saves"] < 1
                or not (expected | {"FFFFFFFF"}).issubset(listed["rows"])):
            raise ctx.failure(f"Host Load needs the active saves, both characters and Show all saves: {listed}")


def _check_quicksave(ctx, files, loaded, quick):
    fields = quick.stem.split("_")
    if (not fields[0].lower().startswith("quicksave")
            or fields[1:3] != [loaded["character"], str(int(loaded["modded"]))]):
        raise ctx.failure(f"Quicksave {quick.name} does not match the loaded character {loaded}")
    solo_save.own(ctx, files, quick)


def scenario_host_quicksaves_after_loading_unflagged_save(ctx):
    """The host loads a save whose name says unmodded (`_0_`) in this modded game, then quicksaves: the quicksave is
    written under that save's character. The engine's name builder moves the character to the game's flag (35749);
    a pair set with the name's flag made that add a catalogue entry under Save_Impl's pointer, a use after free
    (crash 2026-11-28-05-55-26, save-game.md, The modded flag is half the character)."""
    with host_playthrough(ctx) as (loaded, files):
        if not loaded["game_modded"]:
            raise ctx.failure("The unflagged-load regression requires a modded game")
        _check_quicksave(ctx, files, loaded, ctx.make_host_quicksave())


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
            gold = ctx.player_record("guest")["items"].get("0:F", 0)
            extra = 17 if gold + 17 != kept["items"].get("0:F") else 18
            ctx.console_on("guest", f"player.additem f {extra}")
            ctx.wait_for("the solo inventory has distinct gold",
                         lambda: ctx.player_record("guest")["items"].get("0:F") == gold + extra, 15)
            _checkpoint(ctx, files, "guest", name)
            _solo_from_menu(ctx, "guest", f"load {name}")
            loaded = ctx.current_character("guest")
            if loaded != dict(character=character, modded=False, game_modded=True):
                raise ctx.failure(f"Expected an unflagged solo load in a modded game, got {loaded}")
            solo = ctx.player_record("guest")["items"]
            if solo.get("0:F") != gold + extra:
                raise ctx.failure(f"Missing the solo gold after loading {name}")
            try:
                ctx.joins_picking("visits before saving again", "kept", key=kept["key"])
                if ctx.player_record("guest")["items"] == solo:
                    raise ctx.failure("The kept guest still has the marked solo inventory")
            finally:
                ctx.disconnect_client()
            ctx.wait_for("the restored solo game takes input", lambda: ctx.takes_input("guest"), 30)
            if ctx.player_record("guest")["items"] != solo:
                raise ctx.failure("Leaving did not restore the guest's solo inventory")
            restored = ctx.current_character("guest")
            if restored != dict(loaded, modded=True):
                raise ctx.failure(f"Unsafe save character after the guest's return: {restored}")
            _check_quicksave(ctx, files, restored, ctx.make_quicksave("guest"))
            listed = ctx.journal_character_rows("guest")
            if type(listed["saves"]) is not int or listed["saves"] < 1 or character not in listed["rows"]:
                raise ctx.failure(f"Guest Journal missed the restored playthrough: {listed}")
        finally:
            if not main_menu_ready(ctx.guest.read_status() or {}):
                ctx.quit_to_main_menu("guest")
                ctx.wait_for("the guest returns to the main menu",
                             lambda: main_menu_ready(ctx.guest.read_status() or {}), 60)
            ctx.joins_picking("returns as the original guest", "kept", key=kept["key"])


def scenario_host_loads_active_summon(ctx):
    """The guest casts Conjure Familiar while the host saves and reloads the party: PlayerSaveState skips recasting
    kSummonCreature effects and FinishCast ensures MagicCaster[3]->pCurrentSpell does not remain stuck."""
    summon = 0x640B6
    had_spell = ctx.has_spell("client", 0x14, summon)
    cast_started = False
    added_lockpick = False
    try:
        ctx.give_spell("client", summon)
        cast_started = True
        ctx.cast_spell("client", None, summon)
        ctx.wait_for("[client] Conjure Familiar is active before saving",
                     lambda: summon in ctx.effect_spells("client"), 10)
        key = ctx.player_record("client")["key"]
        before_lockpicks = ctx.player_record("client")["items"].get("0:A", 0)
        ctx.console_on("client", "player.additem a 1")
        added_lockpick = True
        ctx.wait_for("[host] keeps a post-cast guest record",
                     lambda: (ctx.kept_records("").get(key) or {}).get("items", {}).get("0:A", 0) == before_lockpicks + 1, 15)
        if summon not in ctx.effect_spells("client"):
            raise ctx.failure(f"[client] Conjure Familiar {summon:X} ended before saving")
        ctx.host_loads_party(False)
        def read_snapshot():
            snap = ctx.player_snapshot("client")
            casting = (snap.get("state") or {}).get("casting")
            return snap if isinstance(casting, list) and len(casting) >= 4 and "effects" in snap else None
        snap = ctx.wait_for("[client] readable player snapshot after reload", read_snapshot, 10)
        casting = snap["state"]["casting"]
        if casting[3] != 0:
            raise ctx.failure(f"[client] instant caster stayed stuck at {casting} after reload")
        if summon in [e["spell"] for e in (snap["effects"] or [])]:
            raise ctx.failure(f"[client] summon effect {summon:X} carried across reload")
    finally:
        if added_lockpick:
            ctx.console_on("client", "player.removeitem a 1")
        if cast_started:
            ctx.console_on("client", f"player.dispel {summon:X}")
            if copy := ctx.player_copy(""):
                ctx.console_on("", f"{copy:X}.dispel {summon:X}")
        if not had_spell:
            ctx.console_on("client", f"player.removespell {summon:X}")
        ctx.unstage()


def scenario_guest_joins_elsewhere(ctx):
    """The guest leaves, goes elsewhere (Riverwood) and joins again: it is brought to the host's player and gets every
    copy, a dead NPC's dead."""
    chicken, session_id, _ = ctx.spawn_host_npc("000FA6D9")
    def copy_is_dead():  # by session id: the guest's copy is a new reference after it joins again
        copy = next((form for form, state in ctx.actors_on("client").items() if state.get("session_id") == session_id), None)
        return copy is not None and bool(ctx.actor_place("client", int(copy))) and ctx.is_dead(ctx.actor_snapshot("client", copy))
    try:
        ctx.console_on("", f"{chicken:X}.kill")
        ctx.wait_for("[client] the chicken's copy is dead", copy_is_dead, 5)
        ctx.disconnect_client()
        before = ctx.player_cell("client")
        ctx.console_on("client", "coc Riverwood")
        ctx.wait_for("[client] is in Riverwood, out of the session",
                     lambda: ctx.player_cell("client") not in (None, before) and ctx.takes_input("client"), 60)
        ctx.rejoin_client()
        ctx.players_together("the guest joined from Riverwood")
        ctx.wait_for("the games agree on every actor", lambda: ctx.check_desync() == [], 5)
        ctx.wait_for("[client] the chicken's copy is dead after joining", copy_is_dead, 5)
    finally:
        if ctx.game_state("client").get("online") is False:
            ctx.rejoin_client()
        ctx.players_together("the guest is back with the host")
        ctx.remove_host_npc(chicken)
