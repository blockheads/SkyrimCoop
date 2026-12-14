"""Actions for the co-op harness."""
import collections
from ..common import (
    ACTIVATE_KEY,
    CLAW_DOOR_CELL,
    CLAW_KEYHOLE,
    CLIENT_NETNS,
    CRAFTING_LIST,
    CRAFTING_LISTS,
    CREATED_ID,
    DOWN_KEY,
    DRAGON_SOULS,
    GOLD,
    KOLBJORN_PLATE,
    MESSAGE_BOX_OK,
    PLATE_SCRIPT,
    SHRINES,
    SOLJUND_FIRE,
    SOLJUND_SCRIPT,
    SOLJUND_TRIGGER,
    SYNCED_QUEST_FLAGS,
    TAB_KEY,
    UP_KEY,
)
from ..checks import Missing, inventory, magic, quests, story
from ..checks.story import expected
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from .inventory import count_now, open_menus
from .magic import reading
from .world import script_state
from ..comparisons import reference_differences
from ..utilities import log


def story_trace(ctx, instance):
    """A drain consumes events. Never lose the distinction between no decisions and no node probe."""
    trace = ctx.player_command(instance, {"cmd": "story_trace"})
    captured = trace.get("captured")
    outcomes = trace.get("outcomes")

    def complete(rows, fields):
        return isinstance(rows, list) and all(
            isinstance(row, list) and len(row) == fields and all(type(n) is int for n in row) for row in rows)

    if (not complete(captured, 4) or "outcomes" not in trace
            or (outcomes is not None and not complete(outcomes, 3))):
        raise Inconclusive(f"[{instance or 'host'}] incomplete story trace")
    return captured, outcomes


def crafting_count(ctx, instance):
    count = ctx.crafting_entries(instance, "entryList.length")
    if type(count) not in (int, float) or count < 0 or not float(count).is_integer():
        raise Inconclusive(f"unreadable crafting list length {count!r}")
    return int(count)


def counts_by_base(references):
    return collections.Counter(r["base"] for i, r in references.items() if i >= CREATED_ID)


def script_frames(ctx, prefix):
    reply = reading(ctx, "", "script_stacks")
    try:
        return story.running_stacks(reply, prefix)
    except Missing as error:
        raise Inconclusive(str(error)) from error


def active_spells(ctx, instance):
    try:
        return set(magic.active_spells(ctx.player_snapshot(instance).get("effects")))
    except Missing as error:
        raise Inconclusive(f"[{instance or 'host'}] {error}") from error


def wait_for_answer(ctx, instance, call, what):
    if type(call) is not int or call <= 0:
        raise Inconclusive(f"no Papyrus call id for {what}")
    reply = until(ctx, f"[{instance or 'host'}] {what} returns",
                  lambda: ctx.player_command(instance, {"cmd": "papyrus_result", "id": call}),
                  story.call_returned, 5)
    return reply["value"]


class StoryActions:
    def global_value(ctx, instance, global_id):
        _game = ctx.game(instance)
        response = _game.rpc({"cmd": "global", "global": global_id}) or {}
        if not response.get("ok"):
            raise Inconclusive(f"[{instance or 'host'}] global {global_id:08X}: {response.get('error', 'no answer')}")
        if type(response.get("value")) not in (int, float):
            raise Inconclusive(f"unreadable global {global_id:X}")
        return response["value"]


    def synced_quest(ctx, instance, quest):
        """What quest sync carries of a quest on that game: flags, stage, done stages, objectives, reference fills by id
        (a created reference by its base: each game has its own id for it) and location fills."""
        state = ctx.quest_snapshot(instance, quest)
        if type(state.get("flags")) is not int or not isinstance(state.get("aliases"), dict):
            raise Inconclusive(f"quest {quest:X} missing flags or alias list")

        def fill(alias, ref):
            if type(ref) is not int:
                raise Inconclusive(f"quest {quest:X} alias {alias} has no reference reading")
            if ref < CREATED_ID:
                return ref
            base = (state.get("bases") or {}).get(alias)
            if type(base) is not int or not base:
                raise Inconclusive(f"quest {quest:X} missing created base for alias {alias}")
            return ("created", base)
        return {"flags": state["flags"] & SYNCED_QUEST_FLAGS, "stage": state["stage"], "done": state["done"],
                "objectives": state["objectives"], "locations": state["locations"],
                "aliases": {alias: fill(alias, ref) for alias, (ref, _) in state["aliases"].items()}}


    def quest_fragments(ctx, instance, quest):
        """Successful native fragment lookups since reset. A missing probe cannot prove a quiet guest."""
        runs = ctx.player_command(instance, {"cmd": "quest_fragments", "quest": quest}).get("runs")
        if type(runs) is not int or runs < 0:
            raise Inconclusive(f"[{instance or 'host'}] missing fragment count for quest {quest:X}")
        return runs


    def reset_quest_fragments(ctx):
        for instance in ("", "client"):
            ctx.player_command(instance, {"cmd": "quest_fragments_reset"})


    def client_quest_matches(ctx, quest, label):
        def journals():
            return dict(guest=ctx.synced_quest("client", quest), host=ctx.synced_quest("", quest))
        return until(ctx, f"[guest] {label} as on the host", journals,
                     lambda rows: quests.journal_problems(rows, synced=True), 5)

    def arrival_story_events(ctx, instance, actor=0x14):
        """Location changes offered to the visitor, including suppressed ones."""
        captured, _ = story_trace(ctx, instance)
        return [event[:3] for event in captured if event[3] == actor]

    def story_event_outcome(ctx, instance, event_id, since):
        """Return None only while the event has no processed result. False is decisive."""
        order = ctx.story_processing_order(instance, {event_id}, since)
        return order[0][1] if order else None

    def story_trace_read(ctx, instance):
        """Location changes and native node decisions since the last read."""
        captured, outcomes = story_trace(ctx, instance)
        if outcomes is None and captured:
            log(f"[{instance or 'host'}] node trace unavailable (32374)")
        return captured, outcomes or []

    def story_processing_order(ctx, instance, event_ids, since):
        """Ordered native finishes for this game's event IDs."""
        trace = ctx.player_command(instance, {"cmd": "engine_events", "since": since})
        if trace.get("truncated") is not False or not isinstance(trace.get("events"), list):
            raise Inconclusive(f"[{instance or 'host'}] incomplete engine events since {since}")
        order = []
        for event in trace["events"]:
            if not isinstance(event, dict) or not event.get("kind"):
                raise Inconclusive("unreadable engine event")
            if event["kind"] != "story_event_processed":
                continue
            if type(event.get("event")) is not int:
                raise Inconclusive("missing processed story event id")
            if event["event"] in event_ids:
                if type(event.get("started_quest")) is not bool:
                    raise Inconclusive(f"unknown quest outcome for {event['event']}")
                order.append((event["event"], event["started_quest"]))
        return order

    def crafting_entries(ctx, instance, path):
        """A crafting menu list's field (CRAFTING_LIST): its entries, the selection."""
        return ctx.menu_var(instance, "Crafting Menu", f"{CRAFTING_LIST}.{path}")


    def open_crafting_station(ctx, instance, station, what):
        """Find a side with the station targeted, then enter its menu and recipe list with E."""
        tag = f"[{instance or 'host'}]"
        for bearing in (0, 90, 180, 270):
            ctx.place_before(instance, station, 90, bearing)
            ctx.face(instance, station)
            if ctx.camera(instance).get("crosshair") == station:
                break
        else:
            raise Inconclusive(f"{tag} no side of the {what} puts the crosshair on it")
        ctx.tap_key(instance, ACTIVATE_KEY)
        until(ctx, f"{tag} the {what}'s menu opens", lambda: open_menus(ctx, instance),
              lambda menus: inventory.menu_state(menus, "Crafting Menu", True), 10)

        def state():
            return ctx.menu_var(instance, "Crafting Menu", f"{CRAFTING_LISTS}.currentState")

        until(ctx, f"{tag} the categories take the keys", state, lambda value: expected(value, 1, "list state"), 5)
        ctx.tap_key(instance, ACTIVATE_KEY)
        until(ctx, f"{tag} the item list takes the keys", state, lambda value: expected(value, 2, "list state"), 5)

    def select_crafting_entry(ctx, instance, target, *, count=None):
        """Each press must move the actual selection before another key can be sent."""
        def selected():
            value = ctx.crafting_entries(instance, "selectedIndex")
            if type(value) not in (int, float) or not float(value).is_integer():
                raise Inconclusive(f"unreadable crafting index {value!r}")
            return int(value)

        if count is None:
            count = crafting_count(ctx, instance)
        at = selected()
        for _ in range(count):
            if at == target:
                return
            ctx.tap_key(instance, DOWN_KEY if at < target else UP_KEY)
            at = until(ctx, f"[{instance or 'host'}] crafting selection moves", selected,
                       lambda value: story.changed(value, at), 3)
        check(ctx, "crafting selection", at, lambda index: expected(index, target, "index"))

    def select_makeable_crafting_entry(ctx, instance):
        """Select the first enabled recipe, skipping greyed entries."""
        count = crafting_count(ctx, instance)
        for index in range(count):
            enabled = ctx.crafting_entries(instance, f"entryList.{index}.enabled")
            if type(enabled) not in (bool, int, float) or enabled not in (0, 1):
                raise Inconclusive(f"no enabled flag for crafting entry {index}")
            if enabled:
                ctx.select_crafting_entry(instance, index, count=count)
                return index
        raise Inconclusive(f"[{instance or 'host'}] none of the {count} recipes can be made")

    def leave_crafting_station(ctx, instance, what):
        """Tab out, answer each box with its first button and wait for the exit animation."""
        tag = f"[{instance or 'host'}]"
        menus = open_menus(ctx, instance)
        for _ in range(6):
            if menus is None:
                raise Inconclusive(f"{tag} cannot read crafting menus")
            if "Crafting Menu" not in menus:
                break
            if "MessageBoxMenu" in menus:
                ctx.presses_box_button(instance, 0)
                menus = until(ctx, f"{tag} the box closes", lambda: open_menus(ctx, instance),
                              lambda row: inventory.menu_state(row, "MessageBoxMenu", False), 3)
            else:
                ctx.tap_key(instance, TAB_KEY)
                menus = until(ctx, f"{tag} the menu closes or asks to quit",
                              lambda: open_menus(ctx, instance), story.crafting_exit, 3)
        until(ctx, f"{tag} stands up from the {what}", lambda: ctx.sit_state(instance, 0x14),
              lambda sit: expected(sit, 0, "sit state"), 30)

    def created_by_base(ctx, instance):
        """The references that game created, counted by base."""
        return counts_by_base(ctx.world_state(instance))


    def client_steam_opens(ctx, url):
        """The client player's Steam opens a steam:// link, as clicking Join on an invite does: with the game running,
        Steam hands it the lobby (GameLobbyJoinRequested_t)."""
        _game = ctx.game('client')
        user = ctx.instance_user(_game=_game)
        if not user:
            raise ctx.failure("the client game shares the host's Steam account: no second account (COOP_CLIENT_USER)")
        result = ctx.sudo("ip", "netns", "exec", CLIENT_NETNS, "sudo", "-u", user, "-H", "env", f"DISPLAY={ctx.game_env(_game=_game)['DISPLAY']}",
                      f"DBUS_SESSION_BUS_ADDRESS=unix:path={ctx.user_bus(user)}", "/usr/games/steam", url)
        if result.returncode:
            raise ctx.failure(f"Steam could not open {url}: {result.stderr.strip()[-200:]}")
        log(f"[guest] Steam opened {url}")


    def steam_accounts(ctx):
        """(host's SteamID64, client's): two accounts, or the scenario cannot run."""
        host_id, guest_id = ctx.steam_status("").get("id"), ctx.steam_status("client").get("id")
        if any(type(user) is not int or user <= 0 for user in (host_id, guest_id)):
            raise ctx.failure(f"a game reports no Steam account (host {host_id}, client {guest_id})")
        if host_id == guest_id:
            raise ctx.failure(f"both games signed into the same Steam account {host_id}: the client needs its own "
                              "(docs/design/testing.md, \"Two Steam accounts\")")
        return host_id, guest_id


    def plate_state(ctx, instance):
        return script_state(ctx, instance, KOLBJORN_PLATE, PLATE_SCRIPT)


    def ref_enabled(ctx, instance, ref):
        _game = ctx.game(instance)
        return (_game.rpc({"cmd": "ref_enabled", "object": ref}) or {}).get("enabled")


    def item_count(ctx, instance, holder, item):
        _game = ctx.game(instance)
        return (_game.rpc({"cmd": "item_count", "object": holder, "item": item}) or {}).get("count")


    def client_on_host(ctx):
        return until(ctx, "host shows the guest's character", lambda: ctx.other_player(ctx.actors_on("")),
                     lambda ref: [] if ref else ["no guest copy"], 15, setup=True)


    def carried_gold(ctx):
        """What each player carries: each game's own player and its copy of the other's, by name."""
        carried = {}
        for name in ("", "client"):
            for who, holder in (("player", 0x14), ("copy", ctx.player_copy(name))):
                if holder is not None:
                    carried[f"{name or 'host'} {who}"] = ctx.item_count(name, holder, GOLD)
        return carried


    def golds(ctx):
        """Owner counts when both copies agree, otherwise None."""
        row = ctx.carried_gold()
        try:
            if not inventory.balances(row):
                return {"": row["host player"], "client": row["client player"]}
        except Missing:
            return None

    def party_gold(ctx, timeout=10):
        return ctx.player_golds(timeout)[""]

    def player_golds(ctx, timeout=10):
        row = until(ctx, "every copy carries its player's gold", ctx.carried_gold, inventory.balances, timeout)
        return {"": row["host player"], "client": row["client player"]}

    def wait_golds(ctx, description, counts, timeout=10):
        """Compare all copies and the requested owners, even when one purse is empty."""
        until(ctx, description, ctx.carried_gold, lambda row: inventory.balances(row)
              + [p for name, count in counts.items()
                 for p in expected(row.get(f"{name or 'host'} player"), count, f"{name or 'host'} gold")], timeout)

    def wait_party_gold(ctx, description, count, timeout=10):
        """Every player carries count gold, the failure naming what each carries."""
        ctx.wait_golds(description, {"": count, "client": count}, timeout)


    def set_party_gold(ctx, count, wait=True):
        """Every player carries count gold: each game's console empties its own player's (a spend is only its own),
        then the host's adds count (income is every player's)."""
        for name in ("", "client"):
            if have := count_now(ctx, name, 0x14, GOLD):
                ctx.console_on(name, f"player.removeitem f {have}")
        ctx.wait_party_gold("every player's gold is empty", 0)
        if count:
            ctx.console_on("", f"player.additem f {count}")
        if wait:
            ctx.wait_party_gold(f"every player carries {count} gold", count)


    def set_golds(ctx, golds, wait=True):
        """Each player back to its own count (a player_golds() snapshot): the host adds the most (every player gains
        it), then each spends down to its own (a spend is only its own)."""
        most = max(golds.values())
        ctx.set_party_gold(most)
        for name, count in golds.items():
            if count < most:
                ctx.console_on(name, f"player.removeitem f {most - count}")
        if wait:
            ctx.wait_golds("every player carries its own gold again", golds)


    def copy_equips(ctx, instance, copy, since):
        """The items that game equipped on the copy itself since that trail number (EquipManager's "Copy X equip Y: ours")."""
        lines, _ = ctx.log_trail(instance, since)
        prefix = f"Copy {copy:X} equip "
        return {int(line["text"][len(prefix):].split(":")[0], 16) for line in lines
                if line["text"].startswith(prefix) and line["text"].endswith(": ours")}


    def boss_trigger_state(ctx, instance):
        return script_state(ctx, instance, SOLJUND_TRIGGER, SOLJUND_SCRIPT)


    def fire_hits(ctx, since):
        """Whom the host's game saw the statue's fire hit (harness engine_events), from event `since` on."""
        events, _ = ctx.engine_events("", since)
        return {e["target"] for e in events if e.get("kind") == "hit" and e.get("source") == SOLJUND_FIRE}


    def claw_door_state(ctx, instance, ref):
        script = "HallofStoriesKeyholeScript" if ref == CLAW_KEYHOLE else "HallofStoriesDiskScript"
        return script_state(ctx, instance, ref, script)


    def before_claw_door(ctx):
        ctx.both_go(CLAW_DOOR_CELL)
        ctx.place_before("", CLAW_KEYHOLE, 450, bearing=90)
        ctx.place_before("client", CLAW_KEYHOLE, 300, bearing=90)


    def ring_looks_alike(ctx, ring):
        """The ring's pose and record on the client are the host's (world_state's pose: its nodes' rotations)."""
        return not reference_differences(ctx.world_state("", [ring])[ring], ctx.world_state("client", [ring])[ring])


    def close_message_box(ctx, instance):
        """Enter the button with the cursor before clicking it."""
        ctx.move_cursor(instance, (MESSAGE_BOX_OK[0], MESSAGE_BOX_OK[1] + 80))
        ctx.move_cursor(instance, MESSAGE_BOX_OK)
        ctx.click(instance)
        until(ctx, f"[{instance or 'host'}] the message box is closed", lambda: open_menus(ctx, instance),
              lambda menus: inventory.menu_state(menus, "MessageBoxMenu", False), 5)

    def word_state(ctx, instance, word):
        form = ctx.player_command(instance, {"cmd": "form", "form": word})
        if any(type(form.get(k)) is not bool for k in ("known", "unlocked")):
            raise Inconclusive(f"[{instance or 'host'}] no word state for {word:X}")
        return form["known"], form["unlocked"]

    def console_teaches_own_word(ctx, instance, word, seconds=5):
        """Only the game issuing the two console commands should learn and unlock the word."""
        other = "" if instance else "client"
        saved = {name: ctx.word_state(name, word) for name in ("", "client")}
        try:
            for name in ("", "client"):
                ctx.player_command(name, {"cmd": "form_known", "form": word, "known": False, "unlocked": False})
            ctx.console_on(instance, f"player.teachword {word:X}")
            ctx.console_on(instance, f"player.unlockword {word:X}")
            until(ctx, f"[{instance or 'host'}] knows and has unlocked word {word:X}",
                  lambda: list(ctx.word_state(instance, word)),
                  lambda row: expected(row, [True, True], "known, unlocked"), seconds)
            frame = ctx.game_frame(other)
            until(ctx, f"[{other or 'host'}] 60 frames run", lambda: ctx.game_frame(other),
                  lambda current: story.frame_progress(current, frame), seconds)
            check(ctx, f"[{other or 'host'}] has neither word nor unlock", list(ctx.word_state(other, word)),
                  lambda row: expected(row, [False, False], "known, unlocked"))
        finally:
            for name, (known, unlocked) in saved.items():
                with cleanup(ctx):
                    ctx.player_command(name, {"cmd": "form_known", "form": word, "known": known, "unlocked": unlocked})

    def expect_word_wall_read(ctx, word, enables=None, seconds=15):
        def seen():
            return {name or "host": dict(known=ctx.word_state(name, word)[0],
                                        enabled=True if enables is None else ctx.ref_enabled(name, enables))
                    for name in ("", "client")}
        until(ctx, f"both players read word {word:X}" + (f" and enable {enables:X}" if enables else ""),
              seen, story.word_wall, seconds)

    def expect_wall_waits(ctx, instance, look_target, word, script="WordWallTriggerScript"):
        until(ctx, f"the host runs {script}'s OnUpdate loop", lambda: ctx.script_stacks_of("", script),
              lambda lines: [] if any(f"{script}.OnUpdate[" in line for line in lines)
              else [f"no OnUpdate in {lines}"], 10)
        sees = ctx.script_answer(instance, "Actor", "HasLOS", [{"form": look_target}], on=0x14, player_action=True)
        check(ctx, f"[{instance or 'host'}] wall waits for another player's look",
              dict(sees=sees, host=ctx.word_state("", word)[0], guest=ctx.word_state("client", word)[0]),
              story.waiting_wall)

    def dragon_souls(ctx, instance):
        return ctx.actor_value(instance, 0x14, DRAGON_SOULS)


    def own_race(ctx, instance):
        """The race of that game's own player, as its game has it."""
        player = ctx.player_snapshot(instance)
        identity = player.get("identity") or {}
        race = identity.get("race")
        if player.get("role") != "own" or identity.get("base") != 7 or type(race) is not int or race <= 0:
            raise Inconclusive(f"[{instance or 'host'}] own player race unavailable")
        return race


    def screen(ctx, instance):
        """What a cutscene does to that game's screen: its enabled controls, image-space modifiers and camera shake."""
        return ctx.player_command(instance, {"cmd": "screen"})


    def script_call(ctx, instance, klass, function, args=(), on=None):
        """That game queues the call as a quest's script would (no player's action behind it). `on`: a form id, or a
        staged handle ("player", "wolf") resolved in that game."""
        request = {"cmd": "papyrus_call", "class": klass, "function": function, "args": list(args)}
        if on is not None:
            request["self"] = ctx.resolve(on, instance or "host")
        ctx.player_command(instance, request)


    def player_script_call(ctx, instance, klass, function, args=(), on=None):
        """That game queues the call as a script its own player's action started (a lever, fishing, a picked line)."""
        request = {"cmd": "papyrus_call", "class": klass, "function": function, "args": list(args), "player_action": True}
        if on is not None:
            request["self"] = ctx.resolve(on, instance or "host")
        ctx.player_command(instance, request)


    def screen_marker(ctx, instance, other):
        """An ordered party shake marks delivery of the preceding calls."""
        until(ctx, f"[{other or 'host'}] no shake before the marker", lambda: ctx.screen(other),
              lambda row: story.shake(row, False), 5, setup=True)
        ctx.script_call(instance, "Game", "ShakeCamera", [None, 0.5, 2.0])
        return until(ctx, f"[{other or 'host'}] the marker's shake arrives", lambda: ctx.screen(other),
                     lambda row: story.shake(row, True), 5)

    def needs_quest(ctx, quest, label, save):
        check(ctx, f"{label} in {save}", ctx.quest_snapshot("", quest),
              lambda row: quests.underway(row, save), setup=True)

    def mirrored_here(ctx, instance, mark, call):
        """That game ran another game's party call `call` (Class.Function) on its own player since `mark`."""
        return any(f"another game's script runs {call} here" in line["text"] for line in ctx.log_trail(instance, mark)[0])


    def hud_messages(ctx, instance):
        """The HUD's latest notifications on that game, the newest last (the harness's hud_messages)."""
        messages = ctx.player_command(instance, {"cmd": "hud_messages"}).get("messages")
        if not isinstance(messages, list):
            raise Inconclusive(f"[{instance or 'host'}] no HUD message list")
        return messages


    def box_button(ctx, instance, index):
        """The open message box's button `index`, in window pixels: the movie centres the box on its stage (the test games'
        1280x720 window) and places each button by its centre (MessageBox.as, reference/plugins/skyrimui)."""
        def at(path):
            value = ctx.menu_var(instance, "MessageBoxMenu", f"_root.MessageMenu.{path}")
            if value is None:
                raise Inconclusive(f"[{instance or 'host'}] the message box has no {path}")
            return value
        return (round(at("_x") + at("Buttons._x") + at(f"Buttons.Button{index}._x")),
                round(at("_y") + at("Buttons._y") + at(f"Buttons.Button{index}._y")))


    def presses_box_button(ctx, instance, index):
        """The player points at the box's button and clicks it (vanilla boxes take the mouse)."""
        button = ctx.box_button(instance, index)
        ctx.move_cursor(instance, (button[0], button[1] + 40))
        ctx.move_cursor(instance, button)
        ctx.click(instance)


    def script_answer(ctx, instance, klass, function, args=(), on=None, player_action=False):
        """That game's script call, as a quest's (or its player's action's), and what it returned."""
        request = {"cmd": "papyrus_call", "class": klass, "function": function, "args": list(args), "player_action": player_action}
        if on is not None:
            request["self"] = on
        call = ctx.player_command(instance, request)["id"]
        return wait_for_answer(ctx, instance, call, f"{klass}.{function}")

    def blessings(ctx, instance):
        return active_spells(ctx, instance) & {blessing for _, blessing in SHRINES.values()}

    def host_quest(ctx, quest):
        state = ctx.quest_snapshot("", quest)
        return state["stage"], set(state["done"])

    def is_current_package(ctx, instance, actor, package):
        """The condition GetIsCurrentPackage on the actor in that game, as a dialogue line reads it."""
        _game = ctx.game(instance)
        return (_game.rpc({"cmd": "is_current_package", "actor": actor, "package": package}) or {}).get("result")


    def actor_on(ctx, instance, actor):
        """That game's world row of the actor, {} if it has none."""
        return ((ctx.game(instance).read_status() or {}).get("world") or {}).get(str(actor)) or {}


    def ai_state(ctx, instance, actor):
        _game = ctx.game(instance)
        return (((_game.read_status() or {}).get("world") or {}).get(str(actor)) or {}).get("ai_state") or {}


    def running_package(ctx, instance, actor):
        _game = ctx.game(instance)
        return ((((_game.read_status() or {}).get("world") or {}).get(str(actor)) or {}).get("ai") or {}).get("running_package", 0)


    def faction_rank(ctx, instance, actor, faction):
        """The condition GetFactionRank on the actor in that game (-1: not a member), as a dialogue line reads it."""
        _game = ctx.game(instance)
        response = _game.rpc({"cmd": "faction_rank", "actor": actor, "faction": faction}) or {}
        if not response.get("ok"):
            raise ctx.failure(f"[{instance or 'host'}] faction_rank {actor:X} {faction:X}: {response.get('error')}")
        return response["result"]


    def container_items(ctx, instance, chest):
        """What the chest holds in that game: {item: count}, none of 0."""
        return {i["item"]: i["count"] for i in ctx.player_command(instance, {"cmd": "container_items", "object": chest})["items"] if i["count"]}
