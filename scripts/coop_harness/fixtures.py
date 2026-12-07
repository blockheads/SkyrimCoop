"""Fixtures for the co-op harness."""
import json
import math
import time
from .errors import TestFailure
from .comparisons import distance, is_close, near
from .common import (
    CLEAR_WEATHER,
    CREATED_ID,
    ESCAPE_KEY,
    FORM_DISABLED,
    GOLD,
    HOME_CELL,
    HOME_FILE,
    HOME_TOLERANCE,
    PASSIVE_MENUS,
    PACK,
    PLAYER_VALUES,
    TEST_ITEMS,
)
from .utilities import (
    atomic_write,
    log,
)


class Fixtures:
    def world_sync_problems(ctx):
        host, guest = ctx.game_state(""), ctx.game_state("client")
        problems = []
        # The guest holds the weather the host gives its region (weather.md), the host's own where they share one.
        if host.get("weather") and (sky := ctx.weather_given())["guest"]["override"] != sky["want"]:
            problems.append(f"weather: guest holds {sky['guest']['override']:X} in region {sky['guest']['region']:X}, "
                            f"the host gives it {sky['want']:X}")
        if not ctx.same_calendar() or not is_close(host.get("time", {}).get("hour"), guest.get("time", {}).get("hour"), 0.05):
            problems.append(ctx.calendars("calendar differs"))
        return problems

    def reset_world(ctx, home):
        world = home["world"]
        if world.get("live"):
            ctx.wait_for("baseline: the guest follows the live story world", lambda: not ctx.world_sync_problems(), 10)
            return
        # The host's placed references enabled or disabled as at the baseline (a flow's disable left behind agrees in
        # both games, so the world comparison cannot see it); the guest follows the host's.
        for ref, then in ctx.refs_off_baseline("", world):
            ctx.console_on("", f"{ref:X}.{'disable' if then else 'enable'}")
        # Always: a status read just after a load still shows the hour from before it.
        ctx.console_on("", f"fw {world['weather']:X}")
        for field, global_name in (("year", "gameyear"), ("month", "gamemonth"), ("day", "gameday"),
                                   ("hour", "gamehour"), ("scale", "timescale")):
            ctx.console_on("", f"set {global_name} to {world['time'][field]:.8f}")

    def record_world_home(ctx, preserve_current=False):
        # Saved stories keep their weather and hour; empty test worlds use clear noon. The guest follows normal sync.
        time_ = ctx.calendar("")
        weather = ctx.game_state("").get("weather") if preserve_current else CLEAR_WEATHER
        world = {"weather": weather, "time": {key: time_[key] for key in ("year", "month", "day", "hour", "scale")},
                 "raw_days_at_record": time_.get("raw_days")}
        if preserve_current:
            world["live"] = True
        else:
            world["time"]["hour"] = 12.0
            world["disabled"] = {str(ref): now for ref, now in ctx.disabled_refs("").items()}
        ctx.reset_world({"world": world})
        ctx.wait_for("baseline: the guest follows the host's weather and calendar", lambda: not ctx.world_sync_problems(), 10)
        return world

    def disabled_refs(ctx, instance):
        """That game's placed references in its loaded cells: {id: disabled}."""
        return {ref: bool(row.get("flags", 0) & FORM_DISABLED) for ref, row in ctx.world_state(instance).items() if ref < CREATED_ID}

    def refs_off_baseline(ctx, instance, world):
        """[(id, disabled at the baseline)] for the placed references loaded both then and now whose state differs."""
        recorded = world.get("disabled")
        if not isinstance(recorded, dict):  # a baseline recorded before states were
            return []
        return [(ref, recorded[str(ref)]) for ref, now in ctx.disabled_refs(instance).items()
                if str(ref) in recorded and recorded[str(ref)] != now]

    def apply_session_inis(ctx, instance):
        """The camera and subtitle INIs, once per game process: a game started again mid-batch has none."""
        try:
            pid = json.loads((ctx.game(instance).control / "rpc.json").read_text()).get("pid")
        except (OSError, ValueError):
            pid = None
        done = ctx.__dict__.setdefault("session_ini_pids", {})
        if pid is not None and done.get(instance) == pid:
            return
        done[instance] = pid
        ctx.console_on(instance, 'setini "fAutoVanityModeDelay:Camera" 1000000')
        ctx.console_on(instance, 'setini "bDialogueSubtitles:Interface" 1')
        ctx.console_on(instance, 'setini "bGeneralSubtitles:Interface" 1')

    def save_home(ctx, cell_name=HOME_CELL):
        """Records the world fixture and each player's placement, equipment, level and maximum values."""
        populated = cell_name is None
        world = ctx.record_world_home(preserve_current=populated)
        for name in ("", "client"):
            ctx.apply_session_inis(name)
            me = ctx.player_snapshot(name)
            placement = me.get("placement") or {}
            if not placement.get("position"):
                raise ctx.failure(f"{name or 'host'}: no player snapshot to record the baseline from")
            home = {"position": placement["position"], "heading": placement["rotation"][2],
                    "equipment": sorted(i for i in me.get("equipment", []) if i not in TEST_ITEMS),
                    "level": ctx.game_state(name).get("level"), "cell": placement.get("cell"), "cell_name": cell_name,
                    "values": {value: me.get("values", {}).get(f"max_{value}") for value in PLAYER_VALUES},
                    "world": world,
                    # Keep placed plugin residents (< CREATED_ID) in pack QASmoke; drop spawned FF actors.
                    "npcs": (sorted(ctx.owned_npcs(name)) if populated
                             else sorted(a for a in ctx.owned_npcs(name) if a < CREATED_ID) if PACK else []),
                    "copies": (sorted(ctx.remote_npcs(ctx.actors_on(name))) if populated
                               else sorted(a for a in ctx.remote_npcs(ctx.actors_on(name)) if a < CREATED_ID) if PACK else []),
                    "items": ctx.carried_items(name),
                    # The voice slot (a shout or power), which unequip_all clears.
                    "voice": ctx.player_record(name)["magic"]["shout"]}
            atomic_write(ctx.game(name).control / HOME_FILE, json.dumps(home) + "\n")
        log("Recorded both players' baseline (home.json)")

    def carried_items(ctx, instance):
        """What that game's player and its copy of the other player carry: {"player"/"copy": {item id (str): count}}."""
        carried = {}
        for who, holder in (("player", 0x14), ("copy", ctx.player_copy(instance))):
            if holder is not None:
                carried[who] = {str(item): count for item, count in ctx.container_items(instance, holder).items()}
        return carried

    def items_apart(ctx, game, home):
        """How the carried items differ from the baseline's (a flow's item left behind, or one it took)."""
        problems = []
        for who, now in ctx.carried_items(game).items():
            then = home["items"].get(who, {})
            if apart := {item: (then.get(item, 0), now.get(item, 0)) for item in set(then) | set(now)
                         if then.get(item, 0) != now.get(item, 0)}:
                problems.append(f"{game or 'host'}: its {who} carries " + ", ".join(
                    f"{int(item):08X} {now_count} (baseline {then_count})" for item, (then_count, now_count) in sorted(apart.items())))
        return problems

    def load_home(ctx, instance):
        _game = ctx.game(instance)
        try:
            return json.loads((_game.control / HOME_FILE).read_text())
        except (OSError, ValueError):
            return None

    def upgrade_home(ctx):
        homes = {name: ctx.load_home(name) for name in ("", "client")}
        if all(home and home.get("world") and home.get("values") for home in homes.values()):
            return
        if not all(homes.values()):
            raise ctx.failure("no player baseline: start duo --keep-running first")
        world = ctx.record_world_home()
        for name, home in homes.items():
            me = ctx.player_snapshot(name)
            home.update(world=world, cell=me.get("placement", {}).get("cell"), cell_name=HOME_CELL,
                        values={value: me.get("values", {}).get(f"max_{value}") for value in PLAYER_VALUES})
            atomic_write(ctx.game(name).control / HOME_FILE, json.dumps(home) + "\n")
        log("Upgraded home.json with the world fixture and player values")

    def owned_npcs(ctx, instance):
        return [int(a) for a in ctx.local_player(instance).get("local_actors", {})]

    def baseline_npc_additions(ctx, actors, home, field):
        """Story saves and modpacks can load placed plugin actors; new FF actors still need cleanup."""
        allow_placed = bool(home["world"].get("live") or PACK)
        return sorted(actor for actor in set(actors) - set(home.get(field, []))
                      if not allow_placed or actor >= CREATED_ID)

    def foreign_in_hands(ctx, state, home):
        """Something in the hands that the baseline does not wear (a test's sword or spell)."""
        return any(item and item not in home["equipment"] for item in state.get("hands") or [])

    def reset_player(ctx, instance, home):
        _game = ctx.game()
        me = ctx.player_snapshot(instance)
        state = me.get("state") or {}
        _game = ctx.game(instance)
        ctx.apply_session_inis(instance)
        _game.rpc({"cmd": "first_person"})
        for button in sorted(ctx.game(instance).held_buttons):
            ctx.release(instance, button)
        for source in (0, 1):
            _game.rpc({"cmd": "interrupt", "caster": 0x14, "source": source})
        # A menu a flow left open (the Journal, a container) takes every key: Esc closes it, as a player's would.
        for _ in range(3):
            if not (open_menus := ctx.menus(instance) - PASSIVE_MENUS):
                break
            ctx.tap_key(instance, ESCAPE_KEY)
            try:
                ctx.wait_for(f"[{instance or 'host'}] Esc closes {sorted(open_menus)}",
                             lambda: ctx.menus(instance) - PASSIVE_MENUS != open_menus, 2)
            except TestFailure:
                pass
        if state.get("sneaking"):
            ctx.sneak(instance, False)
        if state.get("weapon_drawn") or state.get("weapon_state"):
            # The sheathe action, as a player's: that is what copies replay (setting the engine flag
            # directly leaves them drawn).
            ctx.sheathe(instance)
        # Items a flow gave or took, back to the baseline's: the copy in the other game follows its owner.
        if (then := home.get("items", {}).get("player")) is not None:
            now = {str(item): count for item, count in ctx.container_items(instance, 0x14).items()}
            for item in (set(then) | set(now)) - {str(GOLD)}:  # gold: reset_golds
                if change := then.get(item, 0) - now.get(item, 0):
                    verb = "additem" if change > 0 else "removeitem"
                    ctx.run_console(f"player.{verb} {int(item):08X} {abs(change)}", _game=_game)
        voice = home.get("voice", "0:0")
        if (sorted(me.get("equipment", [])) != home["equipment"] or ctx.foreign_in_hands(state, home)
                or ctx.player_record(instance)["magic"]["shout"] != voice):
            # Not the console's unequipall: a guest's goes to the host (no reference function in the engine's table).
            _game.rpc({"cmd": "unequip_all"})
            for item in home["equipment"]:
                ctx.run_console(f"player.equipitem {item:08X}", _game=_game)
            if voice != "0:0":
                mod, base = voice.split(":")
                if mod != "0":
                    raise ctx.failure(f"{instance or 'host'}: cannot restore the baseline's plugin shout {voice}")
                ctx.run_console(f"player.equipshout {base}", _game=_game)
        if home.get("level") and ctx.game_state(instance).get("level") != home["level"]:
            ctx.run_console(f"player.setlevel {home['level']}", _game=_game)
        values = me.get("values") or {}
        for value in PLAYER_VALUES:
            target = home.get("values", {}).get(value)
            if target is not None and not is_close(values.get(f"max_{value}"), target, 0.5):
                ctx.run_console(f"player.setav {value} {target:g}", _game=_game)
            if values.get(value, 0) < (target if target is not None else values.get(f"max_{value}", 0)) - 0.5:
                ctx.run_console(f"player.restoreav {value} 100000", _game=_game)
        # A failed flow's invisible player (actor value 54) is unseen by the next flow's witnesses.
        if (_game.rpc({"cmd": "skill", "actor": 0x14, "index": 54}) or {}).get("level"):
            ctx.run_console("player.setav invisibility 0", _game=_game)
        if (me.get("ai") or {}).get("combat_target") or (me.get("ai_state") or {}).get("in_combat"):
            ctx.run_console("player.stopcombat", _game=_game)
        position = (me.get("placement") or {}).get("position")
        goal = home["position"]
        if not position or distance(position, goal) > HOME_TOLERANCE:
            # On the floor a ray finds there, in one placement (a setpos per axis passes through elsewhere on the way).
            ctx.put_player(instance, goal)
        rotation = (me.get("placement") or {}).get("rotation")
        if not rotation or len(rotation) < 3 or not near(rotation[2], home["heading"], 0.04, angle=True):
            ctx.run_console(f"player.setangle z {math.degrees(home['heading']) % 360:.0f}", _game=_game)
        if not rotation or len(rotation) < 1 or abs(rotation[0]) > 0.04:
            ctx.run_console("player.setangle x 0", _game=_game)

    def message_box_state(ctx, instance):
        if "MessageBoxMenu" not in (ctx.menus(instance) or ()):
            return None
        text = ctx.menu_var(instance, "MessageBoxMenu", "_root.MessageMenu.MessageText.text") or ""
        has_button0 = ctx.menu_var(instance, "MessageBoxMenu", "_root.MessageMenu.Buttons.Button0._x") is not None
        has_button1 = ctx.menu_var(instance, "MessageBoxMenu", "_root.MessageMenu.Buttons.Button1._x") is not None
        return (text, has_button0, has_button1)

    def dismiss_pack_popups(ctx, limit=8):
        """Dismiss single-button startup notices in pack mode before baseline checks."""
        if not PACK:
            return
        patterns = PACK.get("startup_notices") or ()
        for name in ("", "client"):
            for _ in range(limit):
                before = ctx.message_box_state(name)
                if before is None:
                    break
                text, has_button0, has_button1 = before
                if not has_button0 or has_button1:
                    log(f"[{name or 'host'}] leaving MessageBoxMenu open (not a single-button notice): {text[:80]!r}")
                    break
                if patterns and not any(pattern in text for pattern in patterns):
                    log(f"[{name or 'host'}] leaving unmatched MessageBoxMenu open: {text[:80]!r}")
                    break
                ctx.presses_box_button(name, 0)
                ctx.wait_for(f"[{name or 'host'}] startup MessageBoxMenu closes or advances",
                             lambda name=name, before=before: ctx.message_box_state(name) != before, 2.0)

    def reset_baseline(ctx):
        if ctx.game_state("client").get("online") is False:
            ctx.rejoin_client()
        home = ctx.load_home("")
        # A conversation still running on an NPC about to go would be removed under it (the guest crash in 37541,
        # 2026-10-29): the play path for that is placed-speaker-deleted-mid-conversation, not the baseline.
        if any(ctx.dialogue(name).get("speaker") for name in ("", "client")):
            ctx.close_dialogues()
        ctx.dismiss_pack_popups()
        # Home first: the NPCs around wherever a scenario left the party are the world's, not the scenario's.
        for name in ("", "client"):
            place = ctx.load_home(name)
            if place.get("cell") and ctx.player_cell(name) != place["cell"]:
                if not place.get("cell_name"):
                    raise ctx.failure("baseline cell differs and has no coc name; boot duo with --cell")
                ctx.console_on(name, f"coc {place['cell_name']}")
                ctx.wait_for(f"[{name or 'guest'}] back in the baseline cell",
                         lambda name=name, place=place: ctx.player_cell(name) == place["cell"], 60)
                ctx.wait_for(f"[{name or 'host'}] the baseline cell's fade is over",
                         lambda name=name: "Fader Menu" not in ctx.menus(name), 15)
        for name in ("", "client"):
            for npc in ctx.baseline_npc_additions(ctx.owned_npcs(name), ctx.load_home(name), "npcs"):
                if npc >= CREATED_ID:
                    ctx.console_on(name, f"{npc:08X}.disable")
                    ctx.console_on(name, f"{npc:08X}.markfordelete")
                else:  # a plugin's NPC (staged, or one that walked in) goes back where the game placed it, never deleted
                    ctx.player_command(name, {"cmd": "move_actor", "actor": npc, "home": True})
        ctx.await_respawns()
        ctx.reset_golds()
        for name in ("", "client"):
            ctx.reset_player(name, ctx.load_home(name))
        ctx.reset_world(home)

    def reset_golds(ctx):
        """Each player's gold back to the baseline's at once: income is every player's, a spend only its own
        (inventory-changes.md, "Gold"), so one game's additem would give the other game's player as much."""
        carried = {name: (ctx.load_home(name) or {}).get("items", {}).get("player") for name in ("", "client")}
        if any(items is None for items in carried.values()):  # a baseline recorded before items were
            return
        golds = {name: int(items.get(str(GOLD), 0)) for name, items in carried.items()}
        if any(ctx.item_count(name, 0x14, GOLD) != count for name, count in golds.items()):
            ctx.set_golds(golds)

    def await_respawns(ctx):
        """A player a flow left down respawns beside the standing one once the party is out of combat (HostDeath's
        kRecoverySeconds, 10 s); the engine saves no game meanwhile (CanSaveGame 35734). A wipe waits for a load."""
        deaths = {name: ctx.death_state(name) for name in ("", "client")}
        if missing := [name or "host" for name, death in deaths.items() if "down" not in death]:
            raise ctx.failure(f"no death state from {missing}")
        wipe = lambda: ctx.failure("a wipe: every player is down, and only a save load brings them back")
        if all(death["down"] for death in deaths.values()):
            raise wipe()
        if not any(death["down"] for death in deaths.values()):
            return
        # Nobody may fight a standing player (HostDeath::StandingPlayerFights): the players, and every host NPC in a
        # fight, the baseline's own too.
        for name, death in deaths.items():
            if not death["down"]:
                ctx.console_on(name, "player.stopcombat")
        for npc in ctx.owned_npcs(""):
            if (ctx.host_world(npc).get("ai") or {}).get("combat_target"):
                ctx.console_on("", f"{npc:X}.stopcombat")
        def respawned():
            now = [ctx.death_state(name).get("down") for name in deaths]
            if all(now):
                raise wipe()
            return all(down is False for down in now)
        ctx.wait_for("the downed players respawn", respawned, 30,
                     explain=lambda: {name or "host": ctx.death_state(name) for name in deaths})

    def check_baseline(ctx):
        """What differs from the baseline in either game (empty: a scenario can start)."""
        problems = []
        world = ctx.load_home("")["world"]
        if world.get("live"):
            problems.extend(ctx.world_sync_problems())
        for name in ("", "client"):
            game = name or "host"
            home = ctx.load_home(name)
            me = ctx.player_snapshot(name)
            state = me.get("state") or {}
            values = me.get("values") or {}
            current = ctx.game_state(name)
            # The guest's held weather: what it shows may still be fading toward it (minutes, weather.md).
            weather = ctx.sky(name)["override"] if name else current.get("weather")
            if not world.get("live") and weather != world["weather"]:
                problems.append(f"{game}: weather {weather}, baseline {world['weather']}")
            for field in ("year", "month", "day", "hour", "scale"):
                if not world.get("live") and not is_close(current.get("time", {}).get(field), world["time"][field], 0.05):
                    problems.append(f"{game}: calendar {field} {current.get('time', {}).get(field)}, baseline {world['time'][field]}")
            if home.get("cell") and ctx.player_cell(name) != home["cell"]:
                problems.append(f"{game}: not in the baseline cell {home['cell']:X}")
            if ctx.death_state(name).get("down"):
                problems.append(f"{game}: player down")
            if any(state.get("casting") or []):
                problems.append(f"{game}: player still casting {state['casting']}")
            if ctx.foreign_in_hands(state, home):
                problems.append(f"{game}: player holds {state['hands']} in the hands")
            if state.get("weapon_drawn"):
                problems.append(f"{game}: player's hands are raised")
            if (voice := ctx.player_record(name)["magic"]["shout"]) != home.get("voice", voice):
                problems.append(f"{game}: player's voice {voice}, baseline {home['voice']}")
            if sorted(me.get("equipment", [])) != home["equipment"]:
                problems.append(f"{game}: player wears {sorted(me.get('equipment', []))}, baseline {home['equipment']}")
            for value in PLAYER_VALUES:
                if (target := home.get("values", {}).get(value)) is not None and not is_close(values.get(f"max_{value}"), target, 0.5):
                    problems.append(f"{game}: maximum {value} {values.get(f'max_{value}')}, baseline {target}")
                if values.get(value, 0) < values.get(f"max_{value}", 0) - 1:
                    problems.append(f"{game}: player {value} {values.get(value):.0f} of {values.get(f'max_{value}'):.0f}")
            if (me.get("ai") or {}).get("combat_target"):
                problems.append(f"{game}: player in combat with {me['ai']['combat_target']:08X}")
            elif (me.get("ai_state") or {}).get("in_combat"):
                problems.append(f"{game}: player in combat")
            if not ctx.takes_input(name):
                problems.append(f"{game}: menus {sorted(ctx.menus(name))} (or a kill cam) take the input")
            if home.get("level") and ctx.game_state(name).get("level") != home["level"]:
                problems.append(f"{game}: player level {ctx.game_state(name).get('level')}, baseline {home['level']}")
            position = (me.get("placement") or {}).get("position")
            if not position or distance(position, home["position"]) > HOME_TOLERANCE:
                problems.append(f"{game}: player at {[round(v) for v in position or []]}, "
                                f"baseline {[round(v) for v in home['position']]}")
            if npcs := ctx.baseline_npc_additions(ctx.owned_npcs(name), home, "npcs"):
                problems.append(f"{game}: still owns NPCs {[f'{n:08X}' for n in npcs]}")
            actors = ctx.actors_on(name)
            if ctx.other_player(actors) is None:
                problems.append(f"{game}: does not show the other player")
            if copies := ctx.baseline_npc_additions(ctx.remote_npcs(actors), home, "copies"):
                problems.append(f"{game}: still shows NPC copies {[f'{n:08X}' for n in copies]}")
            if "items" in home:  # a home.json recorded before items were: none to compare
                problems.extend(ctx.items_apart(name, home))
            if not world.get("live"):
                problems.extend(f"{game}: {ref:X} {'enabled' if then else 'disabled'}, baseline {'disabled' if then else 'enabled'}"
                                for ref, then in ctx.refs_off_baseline(name, world))
        if not problems:
            problems = ctx.check_desync(samples=1)
        return problems

    def settle_baseline(ctx, timeout=8.0):
        """Apply the baseline once, then wait for the commanded state; report anything left different."""
        try:
            ctx.reset_baseline()
            deadline = time.monotonic() + timeout
            while True:
                problems = ctx.check_baseline()
                if not problems or time.monotonic() >= deadline:
                    return problems
                ctx.check_for_crash()
                time.sleep(0.1)
        except TestFailure as error:  # e.g. a game that crashed: the scenario before it is to blame
            return [f"reset failed: {error}"]
