"""Scripts, quests, crafting and gold on the two games."""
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
    SYNCED_QUEST_FLAGS,
    TAB_KEY,
    UP_KEY,
)
from ..checks import Missing, crafting, inventory, magic, quests, story
from ..checks.story import expected
from ..errors import Inconclusive, TestFailure
from ..evidence import check, require_reading, until
from .inventory import bags, count_now, open_menus, purses, wait_menu
from .magic import reading
from .world import script_state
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


STATION_PITCHES = (40, 30)  # degrees below level, after the look at the station's foot


def crafting_count(ctx, instance):
    count = ctx.crafting_entries(instance, "entryList.length")
    if type(count) not in (int, float) or count < 0 or not float(count).is_integer():
        raise Inconclusive(f"unreadable crafting list length {count!r}")
    return int(count)


def script_frames(ctx, prefix):
    reply = reading(ctx, "", "script_stacks")
    with require_reading():
        return story.running_stacks(reply, prefix)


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

    def story_event_outcome(ctx, instance, event_id, since):
        """Return None only while the event has no processed result. False is decisive."""
        order = ctx.story_processing_order(instance, {event_id}, since)
        return order[0][1] if order else None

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
        """Stand on the floor beside the station and look it over until the crosshair is on it, then enter its menu
        and recipe list with E."""
        tag = f"[{instance or 'host'}]"
        foot = (ctx.world_state(instance, [station]).get(station) or {}).get("position")
        if not isinstance(foot, list) or len(foot) != 3:
            raise Inconclusive(f"{tag} cannot read where the {what} stands ({foot!r})")
        seen = {}

        def targeted(view):
            # The engine picks the crosshair's reference in a later frame than the turn.
            try:
                ctx.wait_for(f"{tag} the crosshair on the {what}", lambda: ctx.camera(instance).get("crosshair") == station, 2)
                return True
            except TestFailure:
                seen[view] = ctx.camera_report(instance)
                return False

        def found():
            for bearing in (0, 90, 180, 270):
                placed = ctx.place_before(instance, station, 90, bearing)
                with require_reading():
                    on_it = crafting.beside(placed.get("position") or (), foot)
                if on_it:
                    seen[bearing] = on_it[0]
                    continue
                ctx.face(instance, station)
                if targeted(f"{bearing} at its foot"):
                    return True
                # A forge's origin is the floor its smith stands on, a pick's length from the eye. Its body is higher.
                for pitch in STATION_PITCHES:
                    ctx.turn_to(instance, pitch=pitch, rate=180, seconds=3, name=f"looks up the {what}")
                    if targeted(f"{bearing} looking {pitch} down"):
                        return True
            return False

        if not found():
            views = "; ".join(f"{view}: {reading}" for view, reading in seen.items())
            raise Inconclusive(f"{tag} no view of the {what} puts the crosshair on it (from each side: {views})")
        ctx.tap_key(instance, ACTIVATE_KEY)
        wait_menu(ctx, instance, "Crafting Menu", True, 10, description=f"{tag} the {what}'s menu opens")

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
                menus = wait_menu(ctx, instance, "MessageBoxMenu", False, 3, description=f"{tag} the box closes")
            else:
                ctx.tap_key(instance, TAB_KEY)
                menus = until(ctx, f"{tag} the menu closes or asks to quit",
                              lambda: open_menus(ctx, instance), story.crafting_exit, 3)
        until(ctx, f"{tag} stands up from the {what}", lambda: ctx.sit_state(instance, 0x14),
              lambda sit: expected(sit, 0, "sit state"), 30)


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
        """One native purse per owner and the host's record of the guest."""
        return bags(ctx, GOLD)

    def golds(ctx):
        """Owner counts when the guest record agrees, otherwise None."""
        row = ctx.carried_gold()
        try:
            if not inventory.balances(row):
                return {"": row["host"], "client": row["guest"]}
        except Missing:
            return None

    def party_gold(ctx, timeout=10):
        return ctx.player_golds(timeout)[""]

    def player_golds(ctx, timeout=10):
        return purses(ctx, timeout)

    def wait_golds(ctx, description, counts, timeout=10):
        until(ctx, description, ctx.carried_gold, lambda row: inventory.balances(row, counts), timeout)

    def set_party_gold(ctx, count):
        """Every player carries `count` gold of its own."""
        ctx.set_golds({"": count, "client": count})

    def set_golds(ctx, golds, wait=True):
        """Each player's own count, as player_golds() gives it. Console gold stays with the player whose game adds it:
        only the story's gold reaches everyone."""
        for name in golds:
            if have := count_now(ctx, name, 0x14, GOLD):
                ctx.console_on(name, f"player.removeitem f {have}")
        ctx.wait_golds("every player's purse is empty", dict.fromkeys(golds, 0))
        for name, count in golds.items():
            if count:
                ctx.console_on(name, f"player.additem f {count}")
        if wait:
            ctx.wait_golds("every player carries its own gold", golds)


    def fire_hits(ctx, since):
        """Whom the host's game saw the statue's fire hit (harness engine_events), from event `since` on."""
        events, _ = ctx.engine_events("", since)
        return {e["target"] for e in events if e.get("kind") == "hit" and e.get("source") == SOLJUND_FIRE}


    def before_claw_door(ctx):
        ctx.both_go(CLAW_DOOR_CELL)
        ctx.place_before("", CLAW_KEYHOLE, 450, bearing=90)
        ctx.place_before("client", CLAW_KEYHOLE, 300, bearing=90)


    def close_message_box(ctx, instance):
        """Enter the button with the cursor before clicking it."""
        ctx.move_cursor(instance, (MESSAGE_BOX_OK[0], MESSAGE_BOX_OK[1] + 80))
        ctx.move_cursor(instance, MESSAGE_BOX_OK)
        ctx.click(instance)
        wait_menu(ctx, instance, "MessageBoxMenu", False, 5,
                  description=f"[{instance or 'host'}] the message box is closed")

    def word_state(ctx, instance, word):
        form = ctx.player_command(instance, {"cmd": "form", "form": word})
        if any(type(form.get(k)) is not bool for k in ("known", "unlocked")):
            raise Inconclusive(f"[{instance or 'host'}] no word state for {word:X}")
        return form["known"], form["unlocked"]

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
        """A host quest's party shake marks delivery of the preceding calls."""
        if instance not in ("host", "") or other not in ("guest", "client"):
            raise ValueError("Only the host can send a party shake to the guest")
        until(ctx, f"[{other or 'host'}] no shake before the marker", lambda: ctx.screen(other),
              lambda row: story.shake(row, False), 5, setup=True)
        ctx.script_call(instance, "Game", "ShakeCamera", [None, 0.5, 2.0])
        return until(ctx, f"[{other or 'host'}] the marker's shake arrives", lambda: ctx.screen(other),
                     lambda row: story.shake(row, True), 5)

    def needs_quest(ctx, quest, label, save):
        check(ctx, f"{label} in {save}", ctx.quest_snapshot("", quest),
              lambda row: quests.underway(row, save), setup=True)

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
