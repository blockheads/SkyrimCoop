"""The repro loop's verbs (docs/design/repro-mcp.md): the duo's lock, named handles for what a repro stages,
and the recorder that turns a session's calls into a scenario. The MCP server (scripts/coop_mcp.py) calls these;
scenarios can too."""
import contextlib
import inspect
import json
import collections
import math
import os
import re
import subprocess
import sys
import threading
import time
from pathlib import Path

from ..common import BOOT_FILE, CAMERA_STATES, GAME, PACK, ROOT, TEST_HOME, WINDOWS
from ..comparisons import body_problems, describe_world_differences, flatten
from ..duo_lock import IDLE_MINUTES
from ..errors import TestFailure
from ..utilities import log

RECORDINGS = TEST_HOME / "mcp"
SCENE_RADIUS = 4000.0  # units around the host player a scene names and looks at
STAGE_RANGE = 3000.0  # a stage spot further from the host player than this is not in the scene
SETTLE_SECONDS = 8.0  # copies catch up after an arrival
# What `observe` shows of an actor unless asked for everything.
BRIEF_FIELDS = ("identity.name", "placement.position", "placement.cell", "state.dead", "state.bleeding_out",
                "state.sit_sleep", "state.weapon_drawn", "state.knock", "values.health", "ai.combat_target",
                "ai.running_package", "ai.package_target", "ai.follow_target", "ai_state.package", "ai_state.in_combat",
                "animation.event")
# Shown, not compared: a copy runs no AI, and a place is compared as `apart`.
UNCOMPARED = ("ai.", "placement.position", "animation.")


def slug(name):
    """A display name as a handle: "Faendal" -> faendal, "Whiterun Guard" -> whiterun_guard."""
    return re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")


def shared_actors(host, guest, here):
    """The NPCs both games show, nearest `here` first: {name, host, guest, distance}, paired by session id."""
    copies = {row["mod"]["session_id"]: int(form) for form, row in guest.items() if row["mod"]["session_id"] >= 0}
    shared = []
    for form, row in host.items():
        if row.get("player") or not (name := row["identity"].get("name")) or row["mod"]["session_id"] not in copies:
            continue
        shared.append({"name": name, "host": int(form), "guest": copies[row["mod"]["session_id"]],
                       "distance": round(math.dist(row["placement"]["position"][:2], here[:2]))})
    return sorted(shared, key=lambda actor: actor["distance"])


def current_copies(handles, host, guest):
    """Handles with the guest's copy as it is now: a copy's form id changes when its cell reloads, and the old id can
    go to another actor; its session id stays. A copy the guest doesn't show has no id there."""
    copies = {row["mod"]["session_id"]: int(form) for form, row in guest.items() if row.get("role") == "copy"}
    fresh = {}
    for name, ids in handles.items():
        fresh[name] = dict(ids)
        row = host.get(str(ids.get("host")))
        if row and row.get("role") == "own" and not row.get("player") and row["mod"]["session_id"] >= 0:
            fresh[name].pop("guest", None)
            if row["mod"]["session_id"] in copies:
                fresh[name]["guest"] = copies[row["mod"]["session_id"]]
    return fresh


def name_handles(actors):
    """Each actor's handle by its name: the nearest of a name takes it, the next name_2, and so on."""
    named = {}
    for actor in actors:
        base = handle = slug(actor["name"])
        count = 1
        while handle in named:
            count += 1
            handle = f"{base}_{count}"
        named[handle] = actor
    return named


def stand_problems(row):
    """Why a player's snapshot does not show it standing on its feet: a subject `body_problems` does not judge (not a
    player, dead, knocked down, seated, riding, swimming, no pose) is a problem too, then its body's, then ragdoll
    bodies left in the physics world. Empty: it stands."""
    if not row:
        return ["no snapshot"]
    if not row.get("player"):
        return ["not a player: its body is not judged"]
    state, placement = row.get("state") or {}, row.get("placement") or {}
    water = (row.get("mod") or {}).get("water") or {}
    held = [why for why, on in (("dead", state.get("dead")), (f"knock state {state.get('knock')}", state.get("knock")),
                                (f"seated {state.get('sit_sleep')}", state.get("sit_sleep")), ("riding", placement.get("riding")),
                                ("getting on or off", placement.get("getting_on_off")), ("swimming", water.get("swimming"))) if on]
    if held:
        return ["not standing: " + ", ".join(held)]
    if not row.get("pose"):
        return ["body: no pose reading"]
    problems = body_problems(row)
    if in_world := (row.get("ragdoll") or {}).get("in_world"):
        problems.append(f"ragdoll: {in_world} bodies still in the physics world")
    return problems


def brief(row, full=False):
    """An actor's snapshot or a reference's row, flat: the fields a repro reads, places rounded."""
    fields = flatten(row or {})
    if "identity.name" in fields and not full:
        fields = {key: fields[key] for key in BRIEF_FIELDS if key in fields}
    return {key: [round(v) for v in value] if key.endswith("position") and isinstance(value, list) else value
            for key, value in fields.items()}


def changes(before, after):
    """What moved between two flat readings: {field: [was, is]}."""
    return {key: [before.get(key), after.get(key)] for key in sorted(set(before) | set(after))
            if before.get(key) != after.get(key)}


def game_differences(host, guest):
    """Fields a copy should hold as its owner does and doesn't: {field: [host, guest]}."""
    return {key: pair for key, pair in changes(host, guest).items() if not key.startswith(UNCOMPARED)}


def duo_home():
    """The main checkout's build/coop-test, where every worktree's duo lock lives (COOP_DUO_HOME overrides). Kept here, not
    duo_lock.home_of: mcp_reload keeps a running server's duo_lock module, which may predate it."""
    if home := os.environ.get("COOP_DUO_HOME"):
        return Path(home)
    common = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--path-format=absolute", "--git-common-dir"],
                            capture_output=True, text=True).stdout.strip()
    return (Path(common).parent / "build/coop-test").resolve() if common else TEST_HOME


# Windows has no shared queue (duo_lock needs flock): the process that claimed the duo owns it until its duo_stop or
# its end, and no other process may drive or stop those games.
WINDOWS_HOLD = "windows-hold.json"


def windows_holder(home):
    """The live process holding the duo on Windows ({pid, created, what}), or None."""
    import psutil
    try:
        holder = json.loads((Path(home) / WINDOWS_HOLD).read_text())
        if psutil.Process(holder["pid"]).create_time() == holder["created"]:
            return holder
    except (OSError, ValueError, KeyError, TypeError, psutil.Error):
        pass
    return None


def held_here(holder):
    """Whether this process, or one it descends from, is the holder."""
    import psutil
    me = psutil.Process()
    return holder["pid"] in {me.pid, *(parent.pid for parent in me.parents())}


def windows_claim(home, what):
    """Takes the Windows hold, or keeps this process's (or an ancestor's); refused while another process holds it."""
    import psutil
    if holder := windows_holder(home):
        if not held_here(holder):
            raise TestFailure(f"the duo is held by process {holder['pid']} ({holder.get('what')}): one duo at a time "
                              "on Windows, free at its duo_stop or when that process ends")
        return "holder"
    Path(home).mkdir(parents=True, exist_ok=True)
    me = psutil.Process()
    (Path(home) / WINDOWS_HOLD).write_text(json.dumps({"pid": me.pid, "created": me.create_time(), "what": what}))
    return "holder"


def windows_refuse_other(home, doing):
    """Refuses `doing` while a process other than this one (or its ancestors) holds the Windows duo."""
    if (holder := windows_holder(home)) and not held_here(holder):
        raise TestFailure(f"{doing}: not ours, process {holder['pid']} holds the duo ({holder.get('what')})")


class ReproActions:
    # --- The duo's lock (coop_harness/duo_lock.py); on Windows the hold above (no queue) ---

    def duo_lock(ctx, name=None):
        if WINDOWS:
            return None
        if getattr(ctx, "DUO_LOCK", None) is None:
            from ..duo_lock import DuoLock
            stop_env = [f"{k}={v}" for k, v in (PACK["pin_env"].items() if PACK else [("COOP_PACK", "0")])]
            ctx.DUO_LOCK = DuoLock(duo_home(), ROOT, name or os.environ.get("COOP_DUO_NAME") or ROOT.name,
                                   # COOP_PACK as this hold's games run: a waiter's stop must look in our prefixes
                                   stop_command=["env", *stop_env, sys.executable,
                                                 str(ROOT / "scripts/coop_test.py"), "stop"])
        return ctx.DUO_LOCK

    def duo_games_running(ctx):
        return any(ctx.prefix_processes(_game=game) for game in ctx.games)

    def duo_claim(ctx, owner, what, wait_seconds=0, keep_place=False, capped=False):
        """Holds the shared duo (or joins this checkout's hold), waiting up to wait_seconds in the queue. capped: an
        interactive hold, which the first in line takes after its cap (duo_lock.over_cap)."""
        from ..duo_lock import DuoBusy
        if WINDOWS:
            return windows_claim(duo_home(), what)
        if not (lock := ctx.duo_lock(owner)):
            return None
        try:
            # mcp_reload keeps a running server's duo_lock module: one loaded before the cap takes no `capped`.
            extra = {"capped": capped} if "capped" in inspect.signature(lock.acquire).parameters else {}
            return lock.acquire(what, timeout=wait_seconds, keep_place=keep_place, **extra)
        except DuoBusy as error:
            raise ctx.failure(str(error)) from None

    def duo_free(ctx, owner, summary):
        """Stops the duo, checks none of its Skyrims is left and frees the hold with a log line. Only a queue place:
        leaves the queue. Refused otherwise unless this process holds it: never stop a duo someone else started."""
        if WINDOWS:
            try:
                windows_refuse_other(duo_home(), "duo_stop")
            except TestFailure as error:
                raise ctx.failure(str(error)) from None
            ctx.stop_duo()
            (duo_home() / WINDOWS_HOLD).unlink(missing_ok=True)
            return "freed"
        lock = ctx.duo_lock(owner)
        if lock and lock.role == "queued":
            number = lock.poll_place()
            lock.leave()
            return f"left the queue, was number {number}" if number else "left the queue (the place had already lapsed)"
        if lock and lock.role != "holder":
            raise ctx.failure(f"not ours to stop: this session holds no duo ({lock.role or 'none'})")
        if lock and not lock.still_held():  # taken at its cap, or freed by this checkout's stop: the games are not ours
            lock.release()
            return "already freed (its cap, or this checkout's stop); games left alone"
        ctx.stop_duo()
        if left := ctx.our_skyrims():
            raise ctx.failure(f"{len(left)} of our Skyrim processes still running after stop: {left}")
        if lock:
            lock.release(f"{summary}. Stopped, 0 Skyrim processes, freed")
        return "freed"

    def duo_finish(ctx):
        """A command's end: a hold whose games still run goes to a keeper (scripts/duo.py keep), else it is freed."""
        lock = getattr(ctx, "DUO_LOCK", None)
        if not lock or not lock.role:
            return
        if lock.role == "holder" and ctx.duo_games_running():
            if lock.park([sys.executable, str(ROOT / "scripts/duo.py"), "keep"]):
                print("duo: games left running; a keeper holds the duo until `coop_test.py stop` "
                      f"(or {IDLE_MINUTES:.0f} idle minutes)", file=sys.stderr)
                return
        lock.release("Command ended")

    def our_skyrims(ctx):
        """The Skyrim processes running from this checkout's test game folder (another worktree's are theirs)."""
        folder = str(GAME).replace("/", "\\")
        listing = subprocess.run(["ps", "-eo", "pid,args"], capture_output=True, text=True).stdout.splitlines()
        return [line.split(None, 1)[0] for line in listing if "SkyrimSE.exe" in line and folder.lower() in line.lower()]

    # --- Handles: a repro's names for what it staged, per game ---

    def graph_watch(ctx, seconds=60.0, every=0.25, lasting=2.0, limit=10, ids=()):
        """Owner against copy, both read live, for NPCs on both games: the runs apart for `lasting` s or more (`scenario`
        runs this watch over each flow). `ids`: owner form ids; else the first `limit` pairs at each look."""
        wanted = {int(i, 16) if isinstance(i, str) else i for i in ids}
        watch = ctx.graph_watch_start(every, lasting, wanted, limit)
        watch["stop"].wait(seconds)
        watch["stop"].set()
        watch["thread"].join(10)
        apart, start = watch["apart"], watch["started"]
        return {"actors": [f"{owner:X}" for owner in sorted(watch["actors"])], "samples": apart.samples,
                "apart": [{**run, "actor": f"{run['actor']:X}", "at": round(run["at"] - start, 1)} for run in apart.finish(time.time())]}

    def hands_compared(ctx):
        """Each player's hands and worn items against its copy's on the other game: the process's hands and the worn marks
        are separate (docs/bugs-map.md, A copy's hands)."""
        def row(game, form):
            snapshot = ctx.actor_snapshot(game, form) or {}
            return {"hands": (snapshot.get("state") or {}).get("hands"), "worn": sorted(snapshot.get("equipment") or []),
                    "drawn": (snapshot.get("state") or {}).get("weapon_drawn")}
        return {"host": row("", 0x14), "host_copy": row("client", ctx.other_player(ctx.actors_on("client"))),
                "guest": row("client", 0x14), "guest_copy": row("", ctx.other_player(ctx.actors_on("")))}

    def handles(ctx):
        if not hasattr(ctx, "REPRO_HANDLES"):
            ctx.REPRO_HANDLES = {}
        return ctx.REPRO_HANDLES

    def name_handle(ctx, name, ids):
        """Names a staged thing: ids is {"host": form id, "guest": form id} (either may be missing)."""
        ctx.handles()[name] = {game: ids[game] for game in ("host", "guest") if ids.get(game)}
        return ctx.handles()[name]

    def graph_machines(ctx, who, name=""):
        """A handle's state machines on both games, active or not (harness graph_machines): the state each holds and
        the state its next activation enters (`start_override`), for machines whose name holds `name`."""
        def read(game, label):
            reply = ctx.game(game).rpc({"cmd": "graph_machines", "actor": ctx.resolve(who, label), "name": name}) or {}
            return {f"{m['behaviour']}/{m['name']}": {k: m[k] for k in ("active", "state", "start_override", "clone", "template_active", "template_state", "template_start") if k in m}
                    for m in reply.get("machines", [])}
        return {"host": read("", "host"), "guest": read("client", "guest")}

    def graph_machines_watch(ctx, who, name="", seconds=30.0, every=0.05):
        """graph_machines on both games for `seconds`: each change of a machine (appearing, gone, active, state, start
        override), stamped in seconds from the start and in wall-clock time (@, as the animation trace's)."""
        start, last, changes = time.time(), {}, []
        while time.time() - start < seconds:
            for game, machines in ctx.graph_machines(who, name).items():
                for key in set(machines) | {k for (g, k) in last if g == game}:
                    now = machines.get(key)
                    if last.get((game, key)) != now:
                        changes.append(f"{time.time() - start:6.2f} @{time.time():.2f} {game:5} {key.split('/')[-1]}: {now or 'gone'}")
                        last[(game, key)] = now
            time.sleep(every)
        return changes

    def graph_stream(ctx, game, request, timeout=10):
        """A game's graph_stream reply; fails at once when the check is off there (SKYRIMCOOP_GRAPH_CHECK=0)."""
        reply = game.rpc({"cmd": "graph_stream", **request}, timeout=timeout) or {}
        if reply.get("ok") is False:
            raise ctx.failure(f"[{game.name or 'host'}] graph_stream: {reply.get('error')}")
        return reply

    def graph_stream_check(ctx, seconds=60.0):
        """The graph input stream's live check (docs/design/graph-input-stream.md): every streamed copy's graph states,
        hashed after each update by its owner's update index, against its owner's, from both games for `seconds`: the
        host's actors against their copies on the guest, and the guest's player against its copy on the host.
        Fails at the first difference with both games' states then; returns each copy's updates compared."""
        host, guest = ctx.game(""), ctx.game("client")
        owners, copies, pending = {}, {}, []
        compared = collections.Counter()
        started = time.monotonic()

        def states(game, form, update):
            return (game.rpc({"cmd": "graph_stream", "states_at": {"form": form, "update": update}}, timeout=10) or {}).get("states")

        def events(game, form, update):
            return (game.rpc({"cmd": "graph_stream", "states_at": {"form": form, "update": update}}, timeout=10) or {}).get("events")

        def words_apart(host, guest, owner_form, form, update):
            # The variables owner and copy held differently as the update began and as it ended, by name.
            owner = host.rpc({"cmd": "graph_stream", "states_at": {"form": owner_form, "update": update}}, timeout=10) or {}
            copy = guest.rpc({"cmd": "graph_stream", "states_at": {"form": form, "update": update}}, timeout=10) or {}
            names = owner.get("names") or []
            apart = {}
            for when in ("before", "after"):
                ours, theirs = (owner.get("words") or {}).get(when) or [], (copy.get("words") or {}).get(when) or []
                apart[when] = {(names[i] if i < len(names) else str(i)): (f"{ours[i]:08X}", f"{theirs[i]:08X}")
                               for i in range(min(len(ours), len(theirs))) if ours[i] != theirs[i]}
            # The first update whose variables differed (an input the stream missed, or a node that reads the copy).
            ask = {"update": update, "words_from": max(0, update - 300)}
            ours = (host.rpc({"cmd": "graph_stream", "states_at": {**ask, "form": owner_form}}, timeout=20) or {}).get("words_from") or {}
            theirs = (guest.rpc({"cmd": "graph_stream", "states_at": {**ask, "form": form}}, timeout=20) or {}).get("words_from") or {}
            for key in sorted(theirs, key=int):
                if key not in ours:
                    continue
                for when, side in (("before", 0), ("after", 1)):
                    o, c = ours[key][side], theirs[key][side]
                    diff = {(names[i] if i < len(names) else str(i)): (f"{o[i]:08X}", f"{c[i]:08X}") for i in range(min(len(o), len(c))) if o[i] != c[i]}
                    if diff:
                        apart["first apart"] = {"update": key, "when": when, "variables": diff}
                        # Those variables around it, before and after each update, owner then copy.
                        indices = [i for i in range(min(len(o), len(c))) if o[i] != c[i]]
                        around = {}
                        for k in [str(int(key) + d) for d in range(-4, 2)]:
                            if k in ours and k in theirs:
                                around[k] = {(names[i] if i < len(names) else str(i)): [f"{ours[k][0][i]:08X}>{ours[k][1][i]:08X}",
                                                                                       f"{theirs[k][0][i]:08X}>{theirs[k][1][i]:08X}"] for i in indices}
                        apart["around"] = around
                        return apart
            return apart

        def times(host, guest, owner_form, form, update):
            # The first update whose clip times differ (the start of a drift), and the last few.
            ask = {"form": owner_form, "update": update, "times_from": max(0, update - 400)}
            ours = (host.rpc({"cmd": "graph_stream", "states_at": ask}, timeout=10) or {}).get("times") or {}
            theirs = (guest.rpc({"cmd": "graph_stream", "states_at": {**ask, "form": form}}, timeout=10) or {}).get("times") or {}
            apart = [key for key in sorted(theirs, key=int) if key in ours and ours[key] != theirs[key]]
            first = apart[0] if apart else None
            keys = sorted({first, str(update - 1), str(update)} - {None}, key=int)
            return {"first apart": first, **{key: {"owner": ours.get(key), "copy": theirs.get(key)} for key in keys}}

        def steps(host, guest, owner_form, form, update, around):
            # Each side's real steps (58329), dt, force, LOD and countdowns from a few updates before `around`.
            ask = {"form": owner_form, "update": update, "steps_from": max(0, around - 4)}
            ask = {**ask, "handled_from": max(0, around - 4)}
            ours = host.rpc({"cmd": "graph_stream", "states_at": ask}, timeout=10) or {}
            theirs = guest.rpc({"cmd": "graph_stream", "states_at": {**ask, "form": form}}, timeout=10) or {}
            keys = sorted(set(ours.get("steps") or {}) & set(theirs.get("steps") or {}), key=int)
            return {key: {"owner": ours["steps"][key], "copy": theirs["steps"][key],
                          "handled": [(ours.get("handled") or {}).get(key), (theirs.get("handled") or {}).get(key)]}
                    for key in keys if int(key) <= around + 1}

        def handled(game, form, update):
            return (game.rpc({"cmd": "graph_stream", "states_at": {"form": form, "update": update}}, timeout=10) or {}).get("handled")

        def step():
            taken = {game: ctx.graph_stream(game, {"take": True}).get("actors", []) for game in (host, guest)}
            # Each direction: an owner's game and the game its copy is on; actors keyed by direction (session ids repeat).
            for way, (owning, copying) in enumerate(((host, guest), (guest, host))):
                for actor in taken[owning]:
                    if actor["role"] == "owner":
                        owner = owners.setdefault((way, actor["actor"]), {"form": actor["form"], "hashes": {}})
                        owner["hashes"].update({update: value for update, value in actor.get("hashes", [])})
                for actor in taken[copying]:
                    if actor["role"] != "copy":
                        continue
                    copies[(way, actor["actor"])] = {key: actor[key] for key in ("form", "on_stream", "last")}
                    pending.extend(((way, actor["actor"]), actor["form"], update, value) for update, value in actor.get("hashes", []))
            waiting = []
            for actor, form, update, value in pending:
                expected = owners.get(actor, {}).get("hashes", {}).get(update)
                if expected is None:
                    waiting.append((actor, form, update, value))
                elif expected != value:
                    owning, copying = ((host, guest), (guest, host))[actor[0]]
                    owner_form = owners[actor]["form"]
                    owner_states = states(owning, owner_form, update) or []
                    copy_states = states(copying, form, update) or []
                    apart = words_apart(owning, copying, owner_form, form, update)
                    first = int((apart.get("first apart") or {}).get("update", update))
                    raise ctx.failure(f"[{copying.name or 'host'}] copy {form:X} (actor {actor[1]}) left its owner's graph at update {update} after "
                                      f"{compared[actor]} equal: owner only {sorted(set(owner_states) - set(copy_states))}, "
                                      f"copy only {sorted(set(copy_states) - set(owner_states))}; events before (update: "
                                      f"name taken/refused) owner {events(owning, owner_form, update)}, copy "
                                      f"{events(copying, form, update)}; variables apart (owner, copy) "
                                      f"{apart}; steps {steps(owning, copying, owner_form, form, update, first)}; events handled (event <- sender) owner "
                                      f"{handled(owning, owner_form, update)}, copy {handled(copying, form, update)}; clip times "
                                      f"{times(owning, copying, owner_form, form, update)}")
                else:
                    compared[actor] += 1
            pending[:] = waiting
            return time.monotonic() - started >= seconds or None

        ctx.wait_for(f"[both] {seconds:.0f} s of streamed copies' graphs against their owners'", step, seconds + 30,
                     explain=lambda: f"copies {copies}, compared {dict(compared)}")
        # Each copy's updates compared and its owner's in the window: a far owner steps in chunks (63587), not 30 a second.
        side = lambda actor: "" if actor[0] == 0 else "host:"  # a copy on the host is the guest's player's
        shown = lambda actor: f"{side(actor)}{copies.get(actor, {}).get('form', 0):X}"
        return {"compared": {shown(actor): count for actor, count in compared.items()},
                "coverage": {shown(actor): (count, len(owners[actor]["hashes"])) for actor, count in compared.items() if actor in owners},
                "by_owner": {(owners[actor]["form"] if actor[0] == 0 else f"guest:{owners[actor]['form']}"): count
                             for actor, count in compared.items() if actor in owners},
                "owner_updates": {(value["form"] if actor[0] == 0 else f"guest:{value['form']}"): len(value["hashes"]) for actor, value in owners.items()},
                "copies": {shown(actor): value for actor, value in copies.items()},
                "unmatched": len(pending), "owners": len(owners)}

    def name_owner(ctx, name, owner):
        """Names an NPC by its owner's form id on the host (hex string or number) and its copy on the guest: `find`
        names only NPCs near the host."""
        owner = int(owner, 16) if isinstance(owner, str) else owner
        copy_form = next((pair[1] for pair in ctx.copy_pairs().values() if pair[0] == owner), None)
        if copy_form is None:
            raise ctx.failure(f"{owner:X} has no owner on the host with a copy on the guest, both in 3D")
        return ctx.name_handle(name, {"host": owner, "guest": copy_form})

    def resolve(ctx, value, game):
        """A form id in that game for a handle name, "player", or a number (or hex string) as given."""
        game = "guest" if game in ("client", "guest") else "host"
        if isinstance(value, int):
            return value
        if value == "player":
            return 0x14
        if value in ctx.handles():
            ids = ctx.handles()[value]
            if game not in ids:
                raise ctx.failure(f"{value!r} has no form id in the {game}'s game")
            return ids[game]
        try:
            return int(value, 16)
        except (TypeError, ValueError):
            raise ctx.failure(f"unknown handle {value!r} (known: {', '.join(ctx.handles()) or 'none'})") from None

    # --- Retrying from a checkpoint: the host's save, the party loads with it ---

    def checkpoint(ctx, name="mcp-checkpoint"):
        """The host saves the party where it stands (`save <name>`): `retry` comes back here in seconds, not a new duo."""
        path = ctx.save_game("", name)
        ctx.wait_for("the checkpoint and its co-save are written", ctx.saves_written(path), 20)
        ctx.REPRO_CHECKPOINT = name
        return {"saved": name}

    def retry(ctx, name=None):
        """The host loads the checkpoint and the party goes back to it (the guest loads with the host). Waits for both
        games' `game_loaded` event, each showing the other player and taking input; handles follow the new copies."""
        name = name or getattr(ctx, "REPRO_CHECKPOINT", None)
        if not name:
            raise ctx.failure("no checkpoint to retry from: checkpoint first")
        started, games = time.monotonic(), ("", "client")
        since = {game: ctx.engine_events(game)[1] for game in games}
        ctx.console_on("", f"load {name}")
        loaded = lambda game: any(e["kind"] == "game_loaded" for e in ctx.engine_events(game, since[game])[0])
        ctx.wait_for(f"both games load the checkpoint {name}", lambda: all(loaded(game) for game in games), 120)
        ctx.wait_for("each game shows the other player again", ctx.both_see_each_other, 60)
        ctx.wait_for("both games take input", lambda: all(ctx.takes_input(game) for game in games), 30)
        ctx.refresh_handles()
        return {"seconds": round(time.monotonic() - started, 1)}

    # --- The recorder ---

    def record_start(ctx, name):
        RECORDINGS.mkdir(parents=True, exist_ok=True)
        ctx.REPRO_RECORDING = RECORDINGS / f"{time.strftime('%Y%m%d-%H%M%S')}-{name}.jsonl"
        ctx.REPRO_RECORDING.write_text("")
        if save := ctx.booted_save():  # a late save's flow: the test needs the duo booted from it
            ctx.record_call("needs_save", {"save": save}, True)
        if scene := getattr(ctx, "REPRO_PLACE", None):  # the scene it was set in
            ctx.record_call("scene", scene, True)
        for spec in getattr(ctx, "REPRO_SCENE", []):  # the scene as staged so far: the test starts from it too
            ctx.record_call("stage", {"spec": spec}, True)
        return str(ctx.REPRO_RECORDING)

    def booted_save(ctx):
        """The save the running duo was booted from (its boot file), or None."""
        with contextlib.suppress(OSError, ValueError):
            return json.loads((ctx.game("").control / BOOT_FILE).read_text()).get("save")
        return None

    def needs_save(ctx, save):
        """The duo was booted from `save`: a recorded late-save flow starts where it was recorded."""
        if ctx.booted_save() != save:
            raise ctx.failure(f"this flow needs the duo booted from {save}: `coop_test.py duo --save {save} --keep-running`")

    def record_call(ctx, tool, arguments, ok, result=None):
        """One tool call, as the recorder keeps it (the JSON lines a scenario is exported from)."""
        path = getattr(ctx, "REPRO_RECORDING", None)
        if not path:
            return
        entry = {"time": time.time(), "tool": tool, "args": arguments, "ok": ok}
        if result is not None:
            entry["result"] = result
        with path.open("a") as file:
            file.write(json.dumps(entry, default=str) + "\n")

    # --- The world frozen and stepped (TestHarness world_freeze / step, FrameStepper) ---

    def world_clock(ctx, instance):
        reply = ctx.player_command(instance, {"cmd": "world_clock"})
        if not reply or not reply.get("ok"):
            raise ctx.failure(f"[{instance or 'host'}] no world clock: {reply}")
        return reply

    def freeze_world(ctx, frozen=True):
        """Stops (or restarts) the world's update in both games: time, AI, the player, projectiles."""
        for instance in ("", "client"):
            reply = ctx.player_command(instance, {"cmd": "world_freeze", "frozen": frozen})
            if not reply or not reply.get("ok"):
                raise ctx.failure(f"[{instance or 'host'}] world_freeze refused: {reply}")
        return {"host": ctx.world_clock("")["world_frames"], "guest": ctx.world_clock("client")["world_frames"]}

    def step_world(ctx, frames=1, seconds=10.0):
        """In a frozen world, both games run `frames` world updates and freeze again."""
        for instance in ("", "client"):
            reply = ctx.player_command(instance, {"cmd": "step", "frames": frames})
            if not reply or not reply.get("ok"):
                raise ctx.failure(f"[{instance or 'host'}] step refused: {reply}")
        clocks = ctx.wait_for(f"both games ran {frames} frames", lambda: (c := {i: ctx.world_clock(i) for i in ("", "client")})
                              and all(not x["steps_left"] for x in c.values()) and c, seconds)
        return {"host": clocks[""]["world_frames"], "guest": clocks["client"]["world_frames"]}

    # --- stage: one call sets up a scene ---

    def name_players(ctx):
        """The players' handles: host_player and guest_player, in both games."""
        ctx.name_handle("host_player", {"host": 0x14, "guest": ctx.player_copy("client")})
        ctx.name_handle("guest_player", {"guest": 0x14, "host": ctx.player_copy("")})

    def staged(ctx):
        if not hasattr(ctx, "REPRO_STAGED"):
            ctx.REPRO_STAGED = []
        return ctx.REPRO_STAGED

    def stage(ctx, spec):
        """Sets up a scene: {players: {host|guest: {near, gap, bearing}}, npcs: [{name, base | ref, frozen}],
        objects: [{name, base | ref, by}], items: [{who, item, count, equip}]}. Returns the handles."""
        ctx.name_players()
        for index, npc in enumerate(spec.get("npcs", [])):
            spot = ctx.scene_spot(index)
            if "ref" in npc:
                host = int(str(npc["ref"]), 16) if isinstance(npc["ref"], str) else npc["ref"]
                copy = ctx.stage_host_npc(host, spot, frozen=npc.get("frozen", True))
            else:
                base = npc["base"] if isinstance(npc["base"], str) else f"{npc['base']:X}"
                host, _, copy = ctx.spawn_host_npc(base, restrained=npc.get("frozen", True), goal=spot)
                ctx.staged().append(("npc", host))
            frozen_handles = ctx.__dict__.setdefault("FROZEN_HANDLES", set())
            if npc.get("frozen", True):
                ctx.freeze("", host)
                frozen_handles.add(npc["name"])
            else:
                frozen_handles.discard(npc["name"])
            ctx.name_handle(npc["name"], {"host": host, "guest": copy})
        for item in spec.get("items", []):
            game = "client" if item.get("who") in ("guest", "client") else ""
            code = item["item"] if isinstance(item["item"], str) else f"{item['item']:X}"
            before = ctx.staged_item_count(game, code)
            ctx.console_on(game, f"player.additem {code} {item.get('count', 1)}")
            ctx.staged().append(("item", (game, code, before)))  # unstage takes back what is still above `before`
            if item.get("equip"):
                ctx.console_on(game, f"player.equipitem {code}")
        for game, place in spec.get("players", {}).items():
            instance = "client" if game in ("guest", "client") else ""
            ctx.place_before(instance, ctx.resolve(place["near"], game), place.get("gap", 120), place.get("bearing"))
        for thing in spec.get("objects", []):
            if "ref" in thing:  # a plugin's reference: the same id in both games
                ref = int(str(thing["ref"]), 16) if isinstance(thing["ref"], str) else thing["ref"]
                ctx.name_handle(thing["name"], {"host": ref, "guest": ref})
                continue
            ctx.name_handle(thing["name"], ctx.place_object(thing["base"]))
        if not hasattr(ctx, "REPRO_SCENE"):
            ctx.REPRO_SCENE = []
        ctx.REPRO_SCENE.append(spec)  # staged: a recording started later starts from it (a refused spec is not)
        return ctx.handles()

    def staged_item_count(ctx, game, code):
        """How many of a staged item (hex form id) the game's player carries."""
        return ctx.item_count(game, 0x14, int(code, 16)) or 0

    def scene_spot(ctx, index=0, gap=250.0):
        """Where a staged NPC stands: the stage while the party is home, else ahead of the host player on a floor it
        can see (rays). None of that near the players fails: a stage far off is never what a repro means."""
        here = ctx.my_position("")
        spot = ctx.stage_spot()
        if math.dist(spot[:2], here[:2]) <= STAGE_RANGE:
            return spot
        heading = ctx.player_snapshot("")["placement"]["rotation"][2]
        reach = gap + 100.0 * index
        x, y = here[0] + math.sin(heading) * reach, here[1] + math.cos(heading) * reach
        chest = [here[0], here[1], here[2] + 100.0]
        floor = (ctx.player_command("", {"cmd": "ray", "from": [x, y, here[2] + 200.0], "to": [x, y, here[2] - 500.0]}) or {}).get("ray") or {}
        if not floor.get("hit"):
            raise ctx.failure(f"no floor {reach:.0f} units ahead of the host at {[round(v) for v in here]}: turn, or stage elsewhere")
        goal = [x, y, floor["point"][2]]
        sight = (ctx.player_command("", {"cmd": "ray", "from": chest, "to": [x, y, goal[2] + 100.0]}) or {}).get("ray") or {}
        if sight.get("hit"):
            raise ctx.failure(f"something stands between the host and the spot {reach:.0f} units ahead: {sight}")
        return goal

    def twin_in(ctx, instance, before, host_row, seconds=10):
        """The reference new in that game since `before` with the same base, nearest the other game's: its twin."""
        def find():
            fresh = {ref: row for ref, row in ctx.world_state(instance).items() if ref not in before}
            near = sorted((math.dist(row["position"][:2], host_row["position"][:2]), ref) for ref, row in fresh.items()
                          if row.get("base") == host_row.get("base") and math.dist(row["position"][:2], host_row["position"][:2]) < 300)
            return near[0][1] if near else None
        return ctx.wait_for(f"[{instance or 'host'}] a twin of {host_row.get('id', 0):X}", find, seconds)

    def place_object(ctx, base):
        """The host places a new object at its player's feet; returns its id and its twin's in the guest's game."""
        code = base if isinstance(base, str) else f"{base:X}"
        before = {game: set(ctx.world_state(game)) for game in ("", "client")}
        ctx.console_on("", f"player.placeatme {code} 1")
        made = ctx.wait_for("[host] the new object", lambda: set(ctx.world_state("")) - before[""], 5)
        host = next(iter(made))
        ctx.staged().append(("object", host))
        guest = ctx.twin_in("client", before["client"], ctx.world_state("", [host])[host])
        ctx.staged().append(("guest-object", guest))
        return {"host": host, "guest": guest}

    def drop_item(ctx, game, item, name):
        """That game's player gets one `item` and drops it (the harness's plain drop); names it and its twin."""
        instance = "client" if game in ("guest", "client") else ""
        other = "" if instance else "client"
        item = item if isinstance(item, int) else int(item, 16)
        ctx.console_on(instance, f"player.additem {item:X} 1")
        ctx.wait_for(f"[{instance or 'host'}] the player carries {item:X}", lambda: (ctx.item_count(instance, 0x14, item) or 0) > 0, 5)
        before = set(ctx.world_state(other))
        dropped = ctx.player_command(instance, {"cmd": "drop", "item": item, "plain": True})["object"]
        ctx.staged().append(("object" if not instance else "guest-object", dropped))
        row = ctx.wait_for(f"[{instance or 'host'}] the dropped {item:X}", lambda: ctx.world_state(instance, [dropped]).get(dropped), 5)
        twin = ctx.twin_in(other, before, row)
        ctx.staged().append(("object" if other == "" else "guest-object", twin))
        mine, theirs = ("guest", "host") if instance else ("host", "guest")
        return ctx.name_handle(name, {mine: dropped, theirs: twin})

    def wait_rest(ctx, name, game="host", seconds=15):
        """Waits until that game's body of the handle sleeps (at rest)."""
        instance = "client" if game in ("guest", "client") else ""
        ref = ctx.resolve(name, game)
        ctx.wait_for(f"[{instance or 'host'}] {name} rests", lambda: (b := ctx.body_of(instance, ref)) and not b["awake"], seconds)
        position = ctx.body_of(instance, ref)["position"]
        if not hasattr(ctx, "REPRO_RESTS"):
            ctx.REPRO_RESTS = {}
        ctx.REPRO_RESTS[(name, "guest" if instance else "host")] = position
        return {"position": position}

    def line_up_swing(ctx, instance, ref, reach="weapon", lifts=tuple(range(-3, 19, 3)), above=0.0):
        """That game's player aims its melee swing at `ref` so the engine's own swing cast meets it first (the cast
        38628 sweeps: a 12-unit sphere from the eye, docs/re/systems/physics.md, "A swing's hit"). Tries aims from just
        under the body to over it (the sphere meets the floor under a flat object first) and takes the middle of the
        longest run that meets it first: the eye moves a little during the swing. Fails naming what each aim meets."""
        centre = ctx.body_of(instance, ref)["position"]
        centre = [centre[0], centre[1], centre[2] + above]  # a body whose origin sits low (a web's box): its middle

        def aim(lift):
            point, eye = [centre[0], centre[1], centre[2] + lift], None
            # The eye (the first-person camera node) moves as the player turns: aim until it stays.
            for _ in range(5):
                cast = ctx.player_command(instance, {"cmd": "aim_swing", "point": point, "reach": reach}) or {}
                if not cast.get("ok"):
                    raise ctx.failure(f"[{instance or 'host'}] no swing cast: {cast.get('error', 'no answer')}")
                if eye is not None and math.dist(eye, cast["eye"]) < 0.5:
                    break
                eye = cast["eye"]
            if math.dist(cast["eye"], centre) > cast["reach"]:
                raise ctx.failure(f"[{instance or 'host'}] {ref:X} is {math.dist(cast['eye'], centre):.0f} units from the eye, "
                                  f"past the swing's reach {cast['reach']:.0f}: stand closer")
            return cast

        casts = {lift: aim(lift) for lift in lifts}
        firsts = {lift: (cast["hits"][0] if cast["hits"] else None) for lift, cast in casts.items()}
        runs, run = [], []
        for lift in lifts:
            if firsts[lift] and firsts[lift]["ref"] == ref:
                run.append(lift)
            elif run:
                runs.append(run)
                run = []
        if run:
            runs.append(run)
        if not runs:
            tried = "; ".join(f"{lift:+}: " + (f"{hit['ref']:X} layer {hit['layer']}" if hit else "nothing") for lift, hit in firsts.items())
            raise ctx.failure(f"[{instance or 'host'}] no aim puts {ref:X} first in the swing's cast ({tried})")
        best = max(runs, key=len)
        lift = best[len(best) // 2]
        cast = aim(lift)
        return {"lift": lift, "meets": best, "eye": cast["eye"], "direction": cast["direction"]}

    def describe_bodies(ctx, refs, mine):
        """Each game's body of the object (motion, awake, speed), how far apart the games show it, and how near the
        other game's copy of the swinging player stands to it there."""
        games = {"host": "", "guest": "client"}
        bodies = {who: ctx.body_of(games[who], ref) for who, ref in refs.items()}
        parts = [f"{who} motion {b['motion']} {'awake' if b['awake'] else 'asleep'} {math.hypot(*b['velocity']):.2f} units/s"
                 for who, b in bodies.items()]
        parts.append(f"{math.dist(bodies['host']['position'], bodies['guest']['position']):.2f} units apart")
        other = "host" if mine == "guest" else "guest"
        if (copy := ctx.other_player_position(games[other])) is not None:
            parts.append(f"the {mine}'s copy {math.dist(copy[:2], bodies[other]['position'][:2]):.0f} units from the {other}'s")
        return ", ".join(parts)

    def describe_swing(ctx, instance, lined, swings_before, ref):
        """The player's last real swing (the harness's last_swing: the engine's own cast) against its line-up."""
        last = ctx.player_command(instance, {"cmd": "last_swing"})
        if last["count"] == swings_before:
            return f"the swing cast nothing (lined up at {lined['lift']:+} over {ref:X})"
        first = last["hits"][0] if last["hits"] else None
        met = "nothing" if not first else f"{first['ref']:X}" + (" (the target)" if first["ref"] == ref else f" layer {first['layer']}, not {ref:X}")
        turn = math.degrees(math.acos(max(-1.0, min(1.0, sum(a * b for a, b in zip(lined["direction"], last["direction"]))))))
        return (f"the swing's cast met {met} first; its eye {math.dist(lined['eye'], last['eye']):.1f} units and its look "
                f"{turn:.1f} degrees from the line-up's (at {lined['lift']:+} over {ref:X}), reach {last['reach']:.0f}")

    def swing_at(ctx, name, game="guest", moved=1.0, seconds=6, gap=50):
        """That game's player swings its drawn weapon at the handle's object (placed `gap` before it first): the object
        moves off where it rested in both games, by at least `moved` units, and the guest's comes to lie where the
        host's rests. The swing is lined up first (line_up_swing): one swing, which must land."""
        instance = "client" if game in ("guest", "client") else ""
        mine = "guest" if instance else "host"
        refs = {"host": ctx.resolve(name, "host"), "guest": ctx.resolve(name, "guest")}
        games = {"host": "", "guest": "client"}
        where = lambda who: ctx.body_of(games[who], refs[who])["position"]
        ctx.draw(instance)
        # Still and agreeing for a second, by place (the host can keep a resting body awake, creeping under 0.1
        # units/s). A placed object settling, or the host's rolling one played on the guest, would pass for a knock.
        # The player stands before it once it rests: a fresh object can roll far from where it was placed.
        def still_for(second, agree):
            seen = {"since": None, "at": None}
            def check():
                now = {who: where(who) for who in refs}
                if (agree and math.dist(now["host"], now["guest"]) > 1) or seen["at"] is None \
                        or any(math.dist(now[who], seen["at"][who]) > 0.5 for who in refs):
                    seen["since"], seen["at"] = time.monotonic(), now
                    return False
                return time.monotonic() - seen["since"] >= second
            return check
        try:
            ctx.wait_for(f"{name} lies still in both games before the swing", still_for(1.0, True), seconds * 3)
            ctx.place_before(instance, refs[mine], gap)
            ctx.wait_for(f"{name} still lies still with the player before it", still_for(1.0, True), seconds * 3)
            # Keyframed on the other game's frames it is massless: the swing's impulse would be 0 (38628).
            ctx.wait_for(f"[{mine}] {name} is its own to hit (dynamic, not played on the host's frames)",
                         lambda: ctx.body_of(games[mine], refs[mine])["motion"] not in (4, 5), seconds * 3)
        except TestFailure as failure:
            raise ctx.failure(f"{failure}: {ctx.describe_bodies(refs, mine)}") from None
        starts = {who: where(who) for who in refs}
        lined = ctx.line_up_swing(instance, refs[mine])
        swings_before = ctx.player_command(instance, {"cmd": "last_swing"})["count"]
        at_swing = ctx.describe_bodies(refs, mine)
        ctx.attack(instance)
        seen = {"woke": False, "speed": 0.0, "velocity": [0.0, 0.0, 0.0], "off": 0.0}
        def knocked():
            body = ctx.body_of(games[mine], refs[mine])
            speed = math.hypot(*body["velocity"])
            seen["woke"] |= body["awake"]
            if speed > seen["speed"]:
                seen["speed"], seen["velocity"] = speed, body["velocity"]
            seen["off"] = max(seen["off"], math.dist(body["position"], starts[mine]))
            return seen["off"] > moved
        try:
            ctx.wait_for(f"[{mine}] the swing knocks {name}", knocked, 2)
        except TestFailure as failure:
            body = (f"its body {'woke' if seen['woke'] else 'never woke'}, at most {seen['speed']:.1f} units/s "
                    f"({', '.join(f'{v:.1f}' for v in seen['velocity'])}), at most {seen['off']:.2f} units off")
            raise ctx.failure(f"{failure}: {ctx.describe_swing(instance, lined, swings_before, refs[mine])}; {body}; "
                              f"at the swing {at_swing}") from None
        other = "host" if mine == "guest" else "guest"
        ctx.wait_for(f"[{other}] the swing knocks {name}", lambda: math.dist(where(other), starts[other]) > moved, seconds)
        ctx.wait_for(f"{name} comes to lie at one place in both games", still_for(1.0, True), seconds * 3)
        ends = {who: where(who) for who in refs}
        if math.dist(ends["host"], starts["host"]) <= moved:
            raise ctx.failure(f"[host] {name} lies back where it rested before the swing ({math.dist(ends['host'], starts['host']):.1f} units off)")
        return {"moved": {who: round(math.dist(ends[who], starts[who]), 1) for who in refs}}

    def destruction(ctx, instance, ref):
        """That game's destructible: health (-1 undamaged), destroyed flag, stage model (a cut web's), 3D loaded."""
        reply = ctx.player_command(instance, {"cmd": "destruction", "object": ref}) or {}
        if not reply.get("ok"):
            raise ctx.failure(f"[{instance or 'host'}] destruction {ref:X}: {reply}")
        return reply

    def cut(ctx, name, game="host", swings=6, gap=70, above=0.0):
        """That game's player swings its drawn weapon at the handle's destructible (a web), whole to begin with, until its
        own game shows it cut (its stage model, destroyed), lining each swing up first; fails if `swings` do not cut it,
        naming its health after each."""
        instance = "client" if game in ("guest", "client") else ""
        mine = "guest" if instance else "host"
        ref = ctx.resolve(name, mine)
        cut_now = lambda d: d["destroyed"] and d["stage_model"]
        if cut_now(state := ctx.destruction(instance, ref)):
            raise ctx.failure(f"[{mine}] {name} is cut already: {state}")
        ctx.draw(instance)
        ctx.place_before(instance, ref, gap)
        healths = []
        for _ in range(swings):
            ctx.line_up_swing(instance, ref, above=above)
            ctx.attack(instance)
            ctx.wait_for(f"[{mine}] hands settled after the swing", lambda: ctx.hands_settled(instance), 5)
            state = ctx.destruction(instance, ref)
            healths.append(state["health"])
            if cut_now(state):
                return {"swings": len(healths), "healths": healths}
        raise ctx.failure(f"[{mine}] {swings} swings did not cut {name}: health after each {healths}, now {state}")


    def swing_at_moving(ctx, name, game="guest", speed=40.0, knock=40.0, seconds=6, gap=60):
        """That game's player lines its swing up on the handle's resting object, the host sets its object sliding across
        that line at `speed` units/s (harness body_velocity: the console's ApplyHavokImpulse is fixed by the body's
        mass, 22611 -> ScaleGameplayImpulseForce), and while the host's frames move it the
        player swings: in its own game the swing knocks it (its velocity leaves the host's by `knock` units/s; a played
        body keeps its mass, physics-sync.md "One rule"), and both games come to show it at one place."""
        instance = "client" if game in ("guest", "client") else ""
        mine = "guest" if instance else "host"
        refs = {"host": ctx.resolve(name, "host"), "guest": ctx.resolve(name, "guest")}
        games = {"host": "", "guest": "client"}
        body = lambda who: ctx.body_of(games[who], refs[who])
        ctx.draw(instance)
        ctx.place_before(instance, refs[mine], gap)
        lined = ctx.line_up_swing(instance, refs[mine], lifts=(0, 3, 6, 9))
        look = lined["direction"]
        flat = math.hypot(look[0], look[1]) or 1.0
        swings_before = ctx.player_command(instance, {"cmd": "last_swing"})["count"]
        reply = ctx.player_command("", {"cmd": "body_velocity", "target": refs["host"],
                                        "velocity": [-look[1] / flat * speed, look[0] / flat * speed, 0.0]})
        if not reply or not reply.get("ok"):
            raise ctx.failure(f"[host] body_velocity refused: {reply}")
        seen_moving = {}
        def moves():
            seen_moving["speed"] = math.hypot(*body("host")["velocity"])
            return seen_moving["speed"] > 3
        ctx.wait_for(f"[host] {name} moves", moves, seconds)
        # Still moving on the host's frames as the swing starts, or this is swing_at's still case.
        moving = seen_moving["speed"]
        ctx.attack(instance)
        at_swing = ctx.describe_bodies(refs, mine)
        seen = {"apart": 0.0, "motion": None}
        def knocked():
            mine_now, host_now = body(mine), body("host")
            seen["motion"] = mine_now["motion"]
            seen["apart"] = max(seen["apart"], math.dist(mine_now["velocity"], host_now["velocity"]))
            return seen["apart"] > knock
        try:
            ctx.wait_for(f"[{mine}] the swing knocks the moving {name}", knocked, 2)
        except TestFailure as failure:
            raise ctx.failure(f"{failure}: its velocity at most {seen['apart']:.1f} units/s off the host's, motion "
                              f"{seen['motion']}; {ctx.describe_swing(instance, lined, swings_before, refs[mine])}; "
                              f"at the swing {at_swing}") from None
        def one_place():
            host, guest = body("host"), body("guest")
            return not host["awake"] and math.dist(host["position"], guest["position"]) < 1.0
        ctx.wait_for(f"{name} comes to lie at one place in both games", one_place, seconds * 5)
        return {"apart": round(seen["apart"], 1), "moving": round(moving, 1)}

    def knock_to_rest(ctx, name, push=(1.0, 0.0, 0.1), force=3.0, lift=0.0, seconds=10):
        """The host moves the handle's object (ApplyHavokImpulse `push` x `force` on the host's; with `lift`, sets it that
        far up instead, to drop and settle), then guest_gets_rest."""
        ref = ctx.resolve(name, "host")
        start = ctx.body_of("", ref)["position"]
        if lift:
            ctx.console_on("", f"{ref:X}.setpos z {ctx.world_state('', [ref])[ref]['position'][2] + lift:.1f}")
        else:
            ctx.console_on("", f"{ref:X}.applyhavokimpulse {push[0]} {push[1]} {push[2]} {force}")
        ctx.wait_for(f"[host] {name} moves", lambda: math.dist(ctx.body_of("", ref)["position"], start) > 2, seconds)
        return ctx.guest_gets_rest(name, seconds)

    def guest_gets_rest(ctx, name, seconds=10):
        """The host's moving object stops; within 2 s the guest places the host's rest of it (its `BodyService: placed
        the owner's rest` line: no readout tells a placed rest from frames still played) and shows it at the host's
        place, though Havok may keep the host's island awake (physics-sync.md, "One rule": rest from a body's own
        motion). Returns whether the host's stayed awake."""
        refs = {"host": ctx.resolve(name, "host"), "guest": ctx.resolve(name, "guest")}
        body = lambda game, who: ctx.body_of(game, refs[who])
        log = ctx.plugin_log("client")
        logged = log.stat().st_size
        ctx.settled(refs["host"], still_for=0.5, timeout=seconds)
        rest_line = re.compile(rf"BodyService: placed the owner's rest of 0*{refs['guest']:X} body")
        seen = {}
        def rested():
            host, guest = body("", "host"), body("client", "guest")
            with log.open("rb") as file:
                file.seek(logged)
                seen["rest"] = bool(rest_line.search(file.read().decode(errors="replace")))
            seen.update(host_awake=host["awake"], motion=guest["motion"], apart=round(math.dist(host["position"], guest["position"]), 2))
            return seen["rest"] and guest["motion"] != 4 and seen["apart"] < 1.0
        try:
            ctx.wait_for(f"[guest] {name} has the host's rest", rested, 2)
        except TestFailure as failure:
            raise ctx.failure(f"{failure}: {seen}") from None
        return {"host_awake": seen["host_awake"]}

    def unstage(ctx):
        """Removes what stage made (objects, spawned NPCs, out of the follower slot first) in both games and thaws the world."""
        ctx.voice_unwatch()
        with contextlib.suppress(TestFailure):
            ctx.freeze_world(False)
        if getattr(ctx, "LINE_DELAY", 0):
            # Held: off now; a hold that ended leaves the link to its next holder, whose boot clears it.
            with contextlib.suppress(TestFailure):
                ctx.line_delay(0)
            ctx.LINE_DELAY = 0
        held = getattr(ctx, "CLIP_LOADS_HELD", None)
        for instance in held.copy() if isinstance(held, set) else ():
            with contextlib.suppress(TestFailure):
                ctx.hold_clip_loads(instance, False)
        ctx.unpin_world()
        for kind, ref in reversed(ctx.staged()):
            if kind == "item":  # an item stage gave a player: only the surplus still above its count before
                game, code, before = ref
                with contextlib.suppress(TestFailure):
                    surplus = (ctx.staged_item_count(game, code) or 0) - before
                    if surplus > 0:
                        ctx.console_on(game, f"player.removeitem {code} {surplus}")
                continue
            if kind == "put_back":  # clutter a verb moved (moves_and_watches): back where it was
                with contextlib.suppress(TestFailure):
                    ctx.put_back(ref)
                continue
            game = "client" if kind == "guest-object" else ""
            # An item a player picked up is gone already.
            if kind in ("object", "guest-object") and ref not in ctx.world_state(game, [ref]):
                continue
            if kind == "npc":  # recruited by the scene ("Follow me"): its slot freed for the next run
                try:
                    ctx.dismiss_follower(ref)
                except TestFailure as failure:
                    log(f"unstage: {ref:08X} not dismissed, removed all the same: {failure}")
            # A staged NPC gone already (a reload, another session's games): nothing to remove.
            with contextlib.suppress(TestFailure):
                ctx.console_on(game, f"{ref:X}.disable")
                ctx.console_on(game, f"{ref:X}.markfordelete")
        ctx.staged().clear()
        getattr(ctx, "FROZEN_HANDLES", set()).clear()
        ctx.handles().clear()
        ctx.REPRO_SCENE = []

    # --- scene: a place with the world held still, checked where the repro starts ---

    def pin_world(ctx):
        """Holds the world for a repro that plays: the host's clock stopped (so schedules stay) and its weather forced;
        the guest follows. `world_freeze` is the frame-level tool: it stops the players too."""
        if getattr(ctx, "REPRO_PIN", None) is None:
            ctx.REPRO_PIN = ctx.calendar("")["scale"]
        ctx.console_on("", f"fw {ctx.game_state('').get('weather'):X}")
        ctx.console_on("", "set timescale to 0")
        ctx.wait_for("[guest] its clock stops with the host's", lambda: abs(ctx.calendar("client").get("scale", 1)) < 0.001, 5)

    def unpin_world(ctx):
        if (scale := getattr(ctx, "REPRO_PIN", None)) is not None:
            ctx.console_on("", f"set timescale to {scale:g}")
            ctx.REPRO_PIN = None

    def scene_start(ctx):
        """Where the two games stand once copies had time to catch up: the clock and weather must agree; what else
        differs lasts, {key: message}, and is the scene's own start: real bugs, shown, not this repro's."""
        ctx.wait_for("the guest follows the host's weather and calendar", lambda: not ctx.world_sync_problems(), SETTLE_SECONDS)
        ended = time.monotonic() + SETTLE_SECONDS
        while (differ := ctx.lasting_desyncs()) and time.monotonic() < ended:
            time.sleep(0.2)
        return differ

    def scene(ctx, save=None, at=None, pin=True):
        """Starts a repro: on the duo booted from `save`, the party goes to `at` (a console line such as coc Riverwood)
        and the world is pinned. What differs here is returned as `disagree`; from now on only new differences fail
        (`expect agree`, the runner's end check), as a baseline's known world differences don't. Names the NPCs around."""
        if save:
            ctx.needs_save(save)
        if at:
            ctx.go_far("", at)
            ctx.arrives_with_party("client")
        ctx.name_players()
        if pin:
            ctx.pin_world()
        differ = ctx.scene_start()
        ctx.SCENE_KNOWN = set(differ)
        # The place's own world differences too (a river's fish, a mill's logs): only new ones fail the end check.
        ctx.SCENE_KNOWN_WORLD = {(label, field) for label, fields in ctx.check_world().items() for field in fields}
        ctx.REPRO_PLACE = {"save": save, "at": at, "pin": pin}
        named = ctx.name_nearby()
        return {"cell": ctx.player_cell(""), "time": ctx.calendar("").get("hour"), "named": named, "disagree": list(differ.values())}

    def forget_scene(ctx):
        """Back at the blank baseline: a recording starts from there, and nothing is known to differ."""
        ctx.REPRO_PLACE, ctx.SCENE_KNOWN, ctx.REPRO_SEEN, ctx.REPRO_SCENE = None, set(), {}, []
        ctx.SCENE_KNOWN_WORLD = set()

    def worlds(ctx):
        return tuple((ctx.game(instance).read_status() or {}).get("world") or {} for instance in ("", "client"))

    def nearby_shared(ctx):
        host, guest = ctx.worlds()
        return [actor for actor in shared_actors(host, guest, ctx.my_position("")) if actor["distance"] <= SCENE_RADIUS]

    def name_nearby(ctx):
        """Handles for the NPCs around, by name: {handle: distance}."""
        named = name_handles(ctx.nearby_shared())
        for handle, actor in named.items():
            ctx.name_handle(handle, actor)
        return {handle: actor["distance"] for handle, actor in named.items()}

    def find(ctx, name, handle=None):
        """Names the nearest NPC both games show whose name holds `name`: replays by name, as ids differ between runs.
        Waits up to 10 s for one: an NPC just placed reaches the guest a moment later."""
        seen = []

        def shared():
            seen[:] = ctx.nearby_shared()
            return next((actor for actor in seen if name.lower() in actor["name"].lower()), None)
        try:
            match = ctx.wait_for(f"both games show a {name!r} near the host", shared, 10)
        except TestFailure:
            raise ctx.failure(f"no {name!r} near the host: {sorted({actor['name'] for actor in seen})}")
        handle = handle or slug(match["name"])
        ctx.name_handle(handle, match)
        return {"handle": handle, "name": match["name"], "distance": match["distance"]}

    def remove(ctx, handle):
        """The host deletes a staged NPC it placed (a handle), as `disable` and `markfordelete`; nothing if unnamed."""
        if handle not in ctx.handles() or "host" not in ctx.handles()[handle]:
            return
        form = ctx.resolve(handle, "host")
        ctx.console_on("", f"{form:08X}.disable")
        ctx.console_on("", f"{form:08X}.markfordelete")

    # --- watch: what is going on, without a throwaway script ---

    def look(ctx, instance):
        """That game around its player: cell, menus, what the player is doing, the actors near it, nearest first."""
        status = ctx.game(instance).read_status() or {}
        world = status.get("world") or {}
        me = world.get("20") or {}
        here = (me.get("placement") or {}).get("position") or [0.0, 0.0, 0.0]
        around = []
        for form, row in world.items():
            place = row["placement"]["position"]
            if form != "20" and math.dist(place[:2], here[:2]) <= SCENE_RADIUS:
                around.append({"name": row["identity"].get("name"), "id": f"{int(form):X}", "role": row.get("role"),
                               "distance": round(math.dist(place[:2], here[:2])), "dead": row["state"].get("dead"),
                               "package": f"{row['ai'].get('running_package') or 0:X}",
                               "combat_target": f"{row['ai'].get('combat_target') or 0:X}"})
        return {"cell": (me.get("placement") or {}).get("cell"), "position": [round(v) for v in here],
                "menus": sorted(set(status.get("menus") or []) - {"HUD Menu"}), "health": (me.get("values") or {}).get("health"),
                "character_state": (status.get("player") or {}).get("character_state"),
                "camera": ctx.camera_body_or_gap(instance),
                "nearby": sorted(around, key=lambda actor: actor["distance"])[:12]}

    def camera_body(ctx, instance):
        """The camera state's name and the player's roots ("third", "first", null if missing), what of each can draw
        (EngineReads::GetBody). "why_unseen": the third-person root's states that rule out drawing (empty if none);
        "suspects": what could put it out of view without ruling it out (displaced, partly faded)."""
        body = ctx.body_view(ctx.camera(instance))
        if body is None:
            raise ctx.failure(f"[{instance}] the camera readout has no player_body (an older build?)")
        return body

    def body_view(ctx, view):
        """`camera_body` from a harness `camera` response; None without its player_body."""
        if "player_body" not in (view or {}):
            return None
        state = view.get("state")
        body = view["player_body"]
        third = body.get("third")
        why = ["no root"] if not third else [reason for reason, bad in (
            ("hidden", third["hidden"] or third["hidden_above"]), ("culled", third["culled"]),
            ("not in the scene", not third["in_scene"]), ("no shape shown", not third["shown"]),
            ("faded out", third["current_fade"] == 0)) if bad]
        suspects = [] if not third else [reason for reason, bad in (
            ("away from the player", third["offset"] > 100),
            ("bound away", third["bound_offset"] > third["bound_radius"] + 100),
            ("partly faded", 0 < third["current_fade"] < 1)) if bad]
        return {"state": CAMERA_STATES[state] if isinstance(state, int) and state < len(CAMERA_STATES) else state,
                **body, "why_unseen": why, "suspects": suspects}

    def camera_body_or_gap(ctx, instance):
        """`camera_body`, or {"unavailable": why} when the camera cannot be read (a load, no camera, an older build)."""
        try:
            view = ctx.game(instance).rpc({"cmd": "camera"}) or {}
        except (OSError, TimeoutError) as error:
            return {"unavailable": str(error)}
        if not view.get("ok"):
            return {"unavailable": view.get("error", "no answer")}
        body = ctx.body_view(view)
        return body if body is not None else {"unavailable": "no player_body (an older build?)"}

    def body_after(ctx, instance, how, rounds=1, command="", first=False):
        """That game's player dies and respawns (`how` "respawn") or travels by `command` (`how` "travel"), `rounds`
        times, from first person with `first`; after each, the body as `camera_body` reads it in third person. Lists
        the rounds whose body drew nothing."""
        empty, last = [], {}
        commands = command.split(";")
        for round_ in range(rounds):
            command = commands[round_ % len(commands)].strip()
            if first and ctx.camera_body(instance).get("state") != "first person":
                ctx.hold_key(instance, "f", 0.1)
                ctx.wait_for("first person", lambda: ctx.camera_body(instance).get("state") == "first person", 5)
            if how == "respawn":
                ctx.console_on(instance, "player.kill")
                ctx.wait_for("the player is down", lambda: ctx.death_state(instance).get("down"), 10)
                ctx.wait_for("the player respawns", lambda: not ctx.death_state(instance).get("down"), 60)
            else:
                ctx.travel(instance, lambda: ctx.console_on(instance, command), ctx.player_cell(instance))
            if ctx.camera_body(instance).get("state") != "third person":
                ctx.hold_key(instance, "f", 0.1)
            ctx.wait_for("third person", lambda: ctx.camera_body(instance).get("state") == "third person", 5)
            time.sleep(1.0)
            last = ctx.camera_body(instance)
            if last["why_unseen"]:
                empty.append({"round": round_, **last})
        return {"rounds": rounds, "empty": empty, "last": last}

    def pov_through_door(ctx, instance, door, delay=0.0):
        """That game's player opens `door` (a form id) and presses the POV key `delay` seconds after; the roots are
        read all through (`camera_body`). Returns each change seen, (seconds, state...) with gaps as "unavailable", and the
        body once arrived."""
        seen, stop, started = [], threading.Event(), time.monotonic()

        def sample():
            while not stop.is_set():
                body = ctx.camera_body_or_gap(instance)
                row = (("unavailable", body["unavailable"]) if "unavailable" in body else
                       (body["state"], (body.get("first") or {}).get("hidden"), tuple(body["why_unseen"])))
                if not seen or seen[-1][1:] != row:
                    seen.append((round(time.monotonic() - started, 2), *row))
                time.sleep(0.03)

        watcher = threading.Thread(target=sample, daemon=True)
        watcher.start()
        try:
            def go():
                ctx.activate_on(instance, door)
                time.sleep(delay)
                ctx.hold_key(instance, "f", 0.1)
            ctx.travel(instance, go, ctx.player_cell(instance))
            time.sleep(1.0)
        finally:
            stop.set()
            watcher.join()
        return {"seen": seen, "arrived": ctx.camera_body(instance)}

    def refresh_handles(ctx):
        """Follows the copies of what the handles name (`current_copies`); a repro's reads and verbs start with this."""
        ctx.handles().update(current_copies(ctx.handles(), *ctx.worlds()))
        if "host_player" in ctx.handles():  # a player's copy is new after a death and respawn
            with contextlib.suppress(TestFailure):
                ctx.name_players()

    def read_handle(ctx, name, full=False):
        """Each game's flat reading of a handle: an actor's snapshot, or a reference's row."""
        shown = {}
        for game, instance in (("host", ""), ("guest", "client")):
            if ref := ctx.handles().get(name, {}).get(game):
                row = ctx.actor_row(instance, ref) or ctx.world_state(instance, [ref]).get(ref)
                shown[game] = brief(row, full)
        return shown

    def watch(ctx, names, full=False):
        """What changed in each handle since the last look ({field: [was, is]}; everything the first time), how far
        apart the two games have it, and which fields they hold differently."""
        if not hasattr(ctx, "REPRO_SEEN"):
            ctx.REPRO_SEEN = {}
        ctx.refresh_handles()
        seen = {}
        for name in names:
            if name not in ctx.handles():
                raise ctx.failure(f"unknown handle {name!r} (known: {', '.join(ctx.handles()) or 'none'})")
            shown, before = ctx.read_handle(name, full), ctx.REPRO_SEEN.get(name)
            entry = {game: changes(before[game], row) if before and game in before else row for game, row in shown.items()}
            if len(shown) == 2:
                entry["differs"] = game_differences(shown["host"], shown["guest"])
                places = [row.get("placement.position") or row.get("position") for row in shown.values()]
                if all(places):
                    entry["apart"] = round(math.dist(places[0], places[1]))
            ctx.REPRO_SEEN[name] = shown
            seen[name] = entry
        return seen

    def spec_step(ctx, step):
        """One shared-spec step (Code/tests/specs, scenarios/specs.run_step): a session of these exports as a spec."""
        from ..scenarios import specs
        return specs.run_step(ctx, {"name": "repro", "steps": [step]}, 0, step)

    def record_export(ctx, name, doc, tags=("recorded",)):
        """The recording as scenarios/recorded/<name>.py, and as Code/tests/specs/<name>.json when it is all spec steps."""
        entries = [json.loads(line) for line in ctx.REPRO_RECORDING.read_text().splitlines() if line]
        module = name.replace("-", "_")
        path = ROOT / "scripts/coop_harness/scenarios/recorded" / f"{module}.py"
        path.write_text(export_scenario(entries, name, doc, tags, recorded=ctx.REPRO_RECORDING.name))
        written = {"scenario": str(path)}
        if spec := export_spec(entries, name, doc, tags):
            spec_path = ROOT / "Code/tests/specs" / f"{name}.json"
            spec_path.write_text(json.dumps(spec, indent=2) + "\n")
            written["spec"] = str(spec_path)
        else:  # out of Code/tests/specs: every file there is a test
            draft, written["leftovers"] = spec_draft(entries, name, doc)
            draft_path = RECORDINGS / f"{name}.spec-draft.json"
            draft_path.write_text(json.dumps(draft, indent=2) + "\n")
            written["spec_draft"] = str(draft_path)
        return written

    # --- observe and expect ---

    def observe_one(ctx, name):
        """What each game shows of a handle: an actor's status entry, or a reference's world-state row."""
        shown = {}
        for game, instance in (("host", ""), ("guest", "client")):
            ref = ctx.handles().get(name, {}).get(game)
            if not ref:
                continue
            actor = ctx.actors_on(instance).get(str(ref))
            if actor is None and ref == 0x14:
                actor = ctx.local_player(instance)
            if actor is None:  # this game's own actors (the host's NPCs)
                actor = (ctx.local_player(instance).get("local_actors") or {}).get(str(ref))
            shown[game] = actor if actor is not None else ctx.world_state(instance, [ref]).get(ref)
        return shown

    def reference_follows(ctx, name, field, seconds=300.0, within=5.0):
        """Handle `name`'s reference field (dotted: graph.IsLoaded) changes on the host within `seconds`, then the
        guest's takes the host's value within `within` seconds: a world object's state following what drives it."""
        def read(instance, game):
            ref = ctx.handles().get(name, {}).get(game)
            value = ctx.world_state(instance, [ref]).get(ref) or {}
            for key in field.split("."):
                value = value.get(key) if isinstance(value, dict) else None
            return value
        start = read("", "host")
        ctx.wait_for(f"[host] {name}'s {field} changes from {start}", lambda: read("", "host") != start, seconds)
        ctx.wait_for(f"[client] {name}'s {field} follows the host's ({read('', 'host')})",
                     lambda: read("client", "guest") == read("", "host"), within)

    def sky(ctx, instance, region=0):
        """That game's sky (the harness's sky command): weather, last (fading out), pct, override, default, region,
        allowed (the region's list holds the weather), region_weather (the given region's own, else the player's)."""
        reply = ctx.player_command(instance, {"cmd": "sky", "region": region}) or {}
        if not reply.get("ok"):
            raise ctx.failure(f"[{instance or 'host'}] no sky: {reply}")
        return reply

    def weather_given(ctx):
        """Each game's sky and the weather the host gives the guest's region (HostWeather::WeatherFor): the host's when
        forced (an override, or set by a script or the console and the region not read since), in the host's region or none, else that region's own in the host's game (the host's if it has none)."""
        host, guest = ctx.sky(""), ctx.sky("client")
        forced = host["override"] or (host.get("set") == host["weather"] and not host["region"])
        same = forced or not guest["region"] or guest["region"] == host["region"]
        want = host["weather"] if same else (ctx.sky("", region=guest["region"])["region_weather"] or host["weather"])
        return {"host": host, "guest": guest, "want": want}

    def expect(ctx, name, check, within=5.0, game=None, value=None, of=None, field=None, seconds=0.0):
        """The correct behaviour, checked now: "same_place" (the two games within `within` units), "at" (that game's
        place within `within` of `value`), "at_rest_of" (that game's place within `within` of where the `of` game's body
        rested, as wait_rest saw it, all through `seconds`), "steady" (`game`'s body of `name` never jumped in a frame after its player moved
        it, from moves_and_watches' trace), "stage" (quest `name` at stage value[0] in both games), "items" (container `name`
        holds the same in both games), "crosshair" (that game's player, or each, faces `name` in first person and the engine's
        crosshair takes it within `seconds`), "actor" (`field` of the snapshot equals `value` in `game` or both, within `seconds`;
        value "set": anything but nothing; no value: the two games equal), "faces" (actor `name`'s body faces handle `of`
        within `within` degrees, in `game` or both, within `seconds`), "dialogue" (the menus agreed), "agree" (no desync of
        `name`, or anywhere with name "all"), "graph" (owner's and copy's graphs read live for `seconds`: never apart for
        `within` seconds or more, no gap between readings of both as long, and the owner entering a state named like `field`
        at least `value` times, or with no `field` its graph changing that often: a quiet run proves nothing), "stream"
        (the graph input stream's live check for `seconds`: every streamed copy's graph states equal its owner's at each
        update; at least `value` copies, default 1, compared on 9 in 10 of their owner's updates and 4 a second; with
        `name`, its copy among them), "guest_npcs" (the guest shows no NPC of its own, all
        through `seconds`), "props" (every copy holds its owner's props within `seconds`, at least `value` owners holding one), "stolen" (item `name`,
        hex: `game`'s player holds at least value [n] of it owned by `of`, hex: ExtraOwnership), "party_tag" (item `name`, hex: each
        game's player carries it and every stack is named "[Q] ...", within `seconds`), "trespass" (each player trespasses in its
        own game as the host's does there, both `value` if given, within `seconds`: the cell's flags, owner and friendship
        it read)."""
        if check == "faces":
            return ctx.expect_faces(name, of, game, within, seconds)
        if check == "items":  # within `seconds`: a change reaches the other game a few frames later
            def read():
                return {g: ctx.container_items(i, ctx.resolve(name, g)) for g, i in (("host", ""), ("guest", "client"))}
            held = read()
            if seconds and held["host"] != held["guest"]:
                try:
                    ctx.wait_for(f"{name}: holds the same in both games", lambda: (h := read())["host"] == h["guest"], seconds)
                except TestFailure:
                    pass
                held = read()
            if held["host"] != held["guest"]:
                raise ctx.failure(f"{name}: holds differently: " + ctx.item_differences(held["host"], held["guest"], "host", "guest"))
            return {"items": len(held["host"])}
        if check == "object":  # reference `name`'s graph: variable `field` reads `value` in both games (no field: all agree)
            def graphs():
                return {g: (ctx.world_state(i, [ctx.resolve(name, i)]).get(ctx.resolve(name, i)) or {}).get("graph") or {}
                        for g, i in (("host", ""), ("guest", "client"))}
            def holds(read):  # a graph read in both games, the field in both
                if not all(read.values()):
                    return False
                return all(field in read[g] and read[g][field] == value for g in read) if field else read["host"] == read["guest"]
            with contextlib.suppress(TestFailure):
                ctx.wait_for(f"{name}: its graph agrees", lambda: holds(graphs()), seconds or 5)
            read = graphs()
            if not holds(read):
                if not all(read.values()):
                    raise ctx.failure(f"{name}: no graph read in {[g for g in read if not read[g]]}")
                shown = {g: read[g].get(field) for g in read} if field else {k: (read["host"].get(k), read["guest"].get(k))
                        for k in set(read["host"]) | set(read["guest"]) if read["host"].get(k) != read["guest"].get(k)}
                raise ctx.failure(f"{name}: its graph {'variable ' + field + ' is ' if field else 'differs: '}{shown}"
                                  f"{', not ' + repr(value) + ' in both games' if field else ''}")
            return {"graph": read["host"]}
        if check == "trespass":  # each player's own game: trespassing (IsTrespassing 18909) as the host's is, `value` if given
            def states():
                return {g: ctx.crime_command(i, "trespass_state", actor=0x14) for g, i in (("host", ""), ("guest", "client"))}
            def holds(s):
                return s["host"]["trespass"] == s["guest"]["trespass"] and (value is None or s["host"]["trespass"] == value)
            with contextlib.suppress(TestFailure):
                ctx.wait_for("each player trespasses as the host's world says", lambda: holds(states()), seconds or 5)
            read = states()
            if not holds(read):
                raise ctx.failure(f"trespassing: host {read['host']['trespass']}, guest {read['guest']['trespass']}; "
                                  f"the rule's inputs: host {read['host']}, guest {read['guest']}")
            return {"trespass": read["host"]["trespass"]}
        if check == "bounty":  # `name` a crime faction (hex id): the host's bounty there at least value[0], the guest's the same
            def rows():
                return {g: sum(ctx.party_bounty()[g].get(f"{int(name, 16):X}", [0, 0])) for g in ("host", "guest")}
            try:
                ctx.wait_for(f"{name}: the party's bounty", lambda: rows()["host"] >= value[0] and rows()["host"] == rows()["guest"],
                             seconds or 5)
            except TestFailure:
                raise ctx.failure(f"{name}: the bounty is {rows()}, not at least {value[0]} in both games") from None
            return {"bounty": rows()}
        if check == "stolen":  # item `name` (hex): `game`'s player holds at least value [n] of it owned by `of` (hex)
            instance = "client" if game in ("guest", "client") else ""
            item, owner = int(name, 16), int(of, 16)
            def stolen():  # each stack's ExtraOwnership and ExtraCount, as item_stacks reads them (the engine's stolen mark)
                stacks = ctx.game(instance).rpc({"cmd": "item_stacks", "object": 0x14}).get("stacks") or []
                return sum(s.get("count", 1) for s in stacks if s.get("item") == item and s.get("owner") == owner)
            want = (value or [1])[0]
            try:
                ctx.wait_for(f"[{game or 'host'}] the player's {name} is {of}'s", lambda: stolen() >= want, seconds or 5)
            except TestFailure:
                raise ctx.failure(f"[{game or 'host'}] the player holds {stolen()} of {name} owned by {of}, not {want}") from None
            return {"stolen": stolen()}
        if check == "party_tag":  # item `name` (hex): each game's player carries it, every stack named "[Q] ..." (the menus' name)
            item = int(name, 16)
            def names():  # each game's stacks' names; what no stack with extra data holds reads as the form's name ("")
                read = {}
                for g, i in (("host", ""), ("guest", "client")):
                    stacks = [s for s in ctx.game(i).rpc({"cmd": "item_stacks", "object": 0x14}).get("stacks") or [] if s.get("item") == item]
                    plain = (ctx.item_count(i, 0x14, item) or 0) - sum(s.get("count", 1) for s in stacks)
                    read[g] = [s.get("name", "") for s in stacks] + [""] * max(0, plain)
                return read
            def tagged(read):
                return all(read[g] and all(n.startswith("[Q] ") for n in read[g]) for g in read)
            with contextlib.suppress(TestFailure):
                ctx.wait_for(f"{name}: every player carries it as a party item", lambda: tagged(names()), seconds or 5)
            if not tagged(read := names()):
                raise ctx.failure(f"{name}: not every player's stack is tagged [Q]: {read}")
            return {"party_tag": read}
        if check == "wears":  # player `name` (host/guest) wears what the `of` player wears in its own game (armor and
            # clothing), each in its own game, within `seconds`; value [hex ids]: only those
            def worn(who):
                instance = "client" if who in ("guest", "client") else ""
                stacks = ctx.game(instance).rpc({"cmd": "item_stacks", "object": 0x14}).get("stacks") or []
                return {s["item"] for s in stacks if s.get("worn") or s.get("worn_left")}
            wanted = {int(v, 16) if isinstance(v, str) else int(v) for v in value} if value else worn(of)
            try:
                ctx.wait_for(f"[{name}] its player wears {', '.join(f'{i:X}' for i in sorted(wanted))}", lambda: wanted <= worn(name), seconds or 5)
            except TestFailure:
                raise ctx.failure(f"[{name}] its player wears {', '.join(f'{i:X}' for i in sorted(worn(name)))}, lacking "
                                  f"{', '.join(f'{i:X}' for i in sorted(wanted - worn(name)))}") from None
            return {"wears": sorted(f"{i:X}" for i in wanted)}
        if check == "eye":  # `name` a player: the eye its own game shows is the one the other game's NPCs give its copy
            def agree():  # and shows `value` when given
                seen = ctx.eyes(name)
                same = seen["host"]["shows"] == seen["guest"]["shows"]
                return seen if same and (value is None or seen["host"]["shows"] == value) else None
            try:
                ctx.wait_for(f"{name}: one eye in both games", agree, seconds or 2)
            except TestFailure:
                raise ctx.failure(f"{name}: the eye differs: {ctx.eyes(name)}") from None
            return {"eye": ctx.eyes(name)}
        if check == "weather":  # the guest holds the weather the host gives its region (weather.md), within `seconds`;
            # value true: and shows it, its region's list holding it, once the engine's fades ran (minutes at timescale 20)
            def fits():
                seen = ctx.weather_given()
                held = seen["guest"]["override"] == seen["want"]
                shown = seen["guest"]["weather"] == seen["want"] and not seen["guest"]["last"]
                return seen if held and (not value or (shown and seen["guest"]["allowed"])) else None
            try:
                ctx.wait_for("[guest] holds the weather the host gives its region", fits, seconds or 10)
            except TestFailure:
                seen = ctx.weather_given()
                raise ctx.failure(f"[guest] holds {seen['guest']['override']:X}, shows {seen['guest']['weather']:X} "
                                  f"(fading out {seen['guest']['last']:X} at {seen['guest']['pct']:.2f}) in region "
                                  f"{seen['guest']['region']:X} (allowed there: {seen['guest']['allowed']}), the host gives "
                                  f"{seen['want']:X}; host {seen['host']['weather']:X} in region {seen['host']['region']:X}") from None
            return ctx.weather_given()
        if check == "weather_fading":  # the guest's weather fades into the one the host gives it (not cut), out of value [id] if given
            seen = ctx.weather_given()
            guest = seen["guest"]
            if guest["override"] != seen["want"] or guest["weather"] != seen["want"] or not guest["last"] or guest["pct"] >= 1.0:
                raise ctx.failure(f"[guest] not fading into {seen['want']:X}: holds {guest['override']:X}, shows "
                                  f"{guest['weather']:X}, fading out {guest['last']:X} at {guest['pct']:.2f}")
            if value and guest["last"] != int(str(value[0]), 16):
                raise ctx.failure(f"[guest] fades out of {guest['last']:X}, not {value[0]}")
            return seen
        if check == "weather_fade":  # every change of `game`'s weather in `seconds` fades from the one before, at least value [n] (0: any)
            instance = "" if game in ("host", "") else "client"
            changes, cuts, before, unheld = 0, [], ctx.sky(instance), 0
            given = {before["override"], before["weather"]} - {0}  # a guest's: what the host gave it
            # Fades shorter than a read at a high time scale: cuts are judged at a normal one only.
            judge_cuts = ctx.calendar("").get("scale", 20) <= 100
            end = time.monotonic() + (seconds or 20)
            want = (value or [1])[0]
            while time.monotonic() < end and (not want or changes < want):  # value [0]: watched all through
                now = ctx.sky(instance)
                given.add(now["override"])
                # A guest's held weather lapsed: gone on consecutive reads (mid-fade the engine may drop it for a frame,
                # held again the next by GuestEngine::HoldWeather; no change starts mid-fade, 26231)
                unheld = unheld + 1 if instance and not now["override"] else 0
                if unheld >= 3:
                    cuts.append(f"its held weather lapsed (showing {now['weather']:X})")
                    break
                if now["weather"] != before["weather"]:
                    changes += 1
                    if judge_cuts and now["last"] != before["weather"]:
                        cuts.append(f"{before['weather']:X} -> {now['weather']:X} (fading out {now['last']:X}, at {now['pct']:.2f})")
                    # A guest shows only weathers the host gave it: never its own game's roll (an expired override)
                    if instance and now["weather"] not in given:
                        cuts.append(f"{before['weather']:X} -> {now['weather']:X}, its own roll: given {sorted(given)}")
                before = now
                time.sleep(0.05)
            if cuts:
                raise ctx.failure(f"[{game or 'host'}] weather cut, not faded: {'; '.join(cuts)}")
            if changes < (value or [1])[0]:
                raise ctx.failure(f"[{game or 'host'}] its weather changed {changes} times in {seconds or 20} s, not {(value or [1])[0]}")
            return {"changes": changes, "sky": ctx.sky(instance)}
        if check == "actor":
            return ctx.expect_actor(name, field, game, value, seconds)
        if check == "stands":  # `name`'s body in `game` (or each) stands on its feet, its ragdoll out of the world
            return ctx.expect_stands(name, game, seconds)
        if check == "skeleton":  # `name`'s skeleton in `game` (or each) is where the actor is, read for `seconds`
            return ctx.expect_skeleton(name, game, within, seconds)
        if check == "crosshair":
            return ctx.expect_crosshair(name, game, seconds or 2.0)
        if check == "stays":
            return ctx.expect_actor(name, field, game, value, seconds, stays=True)
        if check == "player":  # `game`'s (or each) player_state `field` (favorite_spells, damage, ...) equals `value`
            return ctx.expect_player(field, game, value, seconds, within)
        if check == "kept":  # the host's kept record of the guest: `field` (own.favorite_items, ...) equals `value`
            return ctx.expect_kept(field, value, seconds)
        if check == "stream":
            seconds = seconds or 60.0
            result = ctx.graph_stream_check(seconds)

            def needed(owner_updates):
                # Most of its owner's updates (the copy runs a little behind), and an owner that stepped: 4 a second at
                # least, a far graph's longest chunks (fAnimInterpMaxTime 0.25 s).
                return max(int(4 * seconds), int(0.9 * owner_updates))

            if name:
                owner = ctx.resolve(name, "host")
                compared, owner_updates = result["by_owner"].get(owner, 0), result["owner_updates"].get(owner, 0)
                if compared < needed(owner_updates):
                    raise ctx.failure(f"{name}: its copy's graph compared on {compared} of its owner's {owner_updates} updates, "
                                      f"{needed(owner_updates)} needed (on its owner's stream: {result['copies']})")
            if (through := sum(count >= needed(updates) for count, updates in result["coverage"].values())) < (value or 1):
                raise ctx.failure(f"{through} copies compared through the window, {value or 1} needed (compared, owner's "
                                  f"updates): {result['coverage']}")
            return {"copies": len(result["compared"]), "least": min(result["compared"].values(), default=0)}
        if check == "graph":
            owner, seconds = ctx.resolve(name, "host"), seconds or 60.0
            watch = ctx.graph_watch_start(0.25, within, {owner}, None, field, strict=True)
            watch["stop"].wait(seconds)
            watch["stop"].set()
            watch["thread"].join(10)
            if error := watch["state"]["error"]:
                raise ctx.failure(f"{name}: the graph watch stopped: {error}")
            first, last, reads = watch["seen"].get(owner, (0.0, 0.0, 0))
            failed = watch["failed"].get(owner, 0)
            # Read through the interval (a second's slack), once a second at least: a pair lost early is no pass.
            if reads < max(1.0, seconds) or last - first < seconds - 1.0:
                raise ctx.failure(f"{name}: owner and copy both read {reads} times over {last - first:.1f} of {seconds:g} s "
                                  f"({failed} failed)")
            if (gap := watch["gaps"].get(owner, 0.0)) >= within:
                raise ctx.failure(f"{name}: {gap:.1f} s without a reading of both graphs ({failed} failed): a run apart could hide there")
            changed, entered = watch["changes"].get(owner, 0), watch["entered"].get(owner, 0)
            if field and entered < int(value or 1):
                raise ctx.failure(f"{name}: the owner entered {field} {entered} times, fewer than {int(value or 1)}: nothing to follow")
            if not field and value and changed < int(value):
                raise ctx.failure(f"{name}: the owner's graph changed {changed} times, fewer than {int(value)}: nothing to follow")
            if runs := watch["apart"].finish(time.time()):
                raise ctx.failure(f"{name}: owner and copy graphs apart for {within:g} s or more: " + " | ".join(
                    f"{run['seconds']:.1f} s, owner {run.get('owner_only')}, copy {run.get('copy_only')}" for run in runs[:3]))
            return {"samples": watch["apart"].samples, "owner_changes": changed, **({"entered": entered} if field else {}), "failed": failed}
        if check == "dialogue":
            if problems := ctx.check_dialogue_trace():
                raise ctx.failure("the menus differ in a conversation: " + " | ".join(problems[:6]))
            return {"agree": True}
        if check == "guest_npcs":
            return ctx.expect_no_guest_npcs(seconds)
        if check == "props":
            return ctx.expect_props(value or 1, seconds or 10.0)
        if check == "agree":
            ids = [f"{ref:08X}" for ref in ctx.handles().get(name, {}).values()]
            problems = [p for p in ctx.check_desync(known=getattr(ctx, "SCENE_KNOWN", ())) if name == "all" or any(ref in p for ref in ids)]
            # The world check too (state, pose, open state), as a scenario's end compares it.
            # A placed reference's label starts with its id, a created one's names it as "(<id> on <game>)"
            # (comparisons.reference_label).
            refs = list(ctx.handles().get(name, {}).values())
            def named(label):
                return label.startswith(tuple(f"{ref:X} " for ref in refs)) or any(f"({ref:X} on " in label for ref in refs)
            world = {label: fields for label, fields in ctx.check_world(getattr(ctx, "SCENE_KNOWN_WORLD", set())).items()
                     if name == "all" or named(label)}
            problems += describe_world_differences(world, 8)
            if problems:
                raise ctx.failure(f"{name}: the games disagree: " + " | ".join(problems[:8]))
            return {"agree": True}
        if check == "stage":  # `name` a quest's editor id, `value` [stage]: both games at it
            stages = {}
            for label, instance in (("host", ""), ("guest", "client")):
                printed = " ".join(ctx.console_on(instance, f"getstage {name}") or [])
                found = re.search(r">>\s*(-?[\d.]+)", printed)
                stages[label] = float(found.group(1)) if found else None
            if any(stage != float(value[0]) for stage in stages.values()):
                raise ctx.failure(f"{name}: not at stage {value[0]:g} in both games: {stages}")
            return {"stages": stages}
        shown = ctx.observe_one(name)
        if check == "steady":
            game = "guest" if game in ("guest", "client") else "host"
            snaps = getattr(ctx, "REPRO_SNAPS", {}).get((name, game))
            if snaps is None:
                raise ctx.failure(f"{name}: no trace of the {game}'s (moves_and_watches first)")
            if snaps:
                raise ctx.failure(f"{name}: the {game}'s jumps after its player moved it: {snaps} (s in, units)")
            return {"snaps": 0}
        if check == "at_rest_of":
            game = "guest" if game in ("guest", "client") else "host"
            other = "guest" if of in ("guest", "client") else "host"
            rest = getattr(ctx, "REPRO_RESTS", {}).get((name, other))
            if rest is None:
                raise ctx.failure(f"{name}: no rest seen in the {other}'s game (wait_rest first)")
            ended = time.monotonic() + seconds  # with `seconds`: stays there all that time
            while True:
                body = ctx.body_of("client" if game == "guest" else "", ctx.resolve(name, game))
                place = body and body["position"]
                if place is None or math.dist(place, rest) > within:
                    off = f"{math.dist(place, rest):.1f}" if place else "?"
                    raise ctx.failure(f"{name}: the {game}'s is not where the {other}'s rested at {[round(v) for v in rest]}: "
                                      f"at {[round(v) for v in place] if place else None}, {off} off (at most {within})")
                if time.monotonic() >= ended:
                    return {"off": round(math.dist(place, rest), 2)}
                time.sleep(0.1)
        if check == "same_place":
            places = {g: where(row) for g, row in shown.items() if row}
            if len(places) < 2 or None in places.values():
                raise ctx.failure(f"{name}: not shown in both games ({sorted(places)})")
            apart = math.dist(places["host"], places["guest"])
            if apart > within:
                raise ctx.failure(f"{name}: the guest's is {apart:.1f} units from the host's (at most {within}): "
                                  f"host {[round(v) for v in places['host']]}, guest {[round(v) for v in places['guest']]}")
            return {"apart": round(apart, 2)}
        if check == "at":
            place = where(shown.get(game or "host") or {})
            if seconds and (place is None or math.dist(place, value) > within):
                # Gets there within `seconds` (a trip the host sends, a countdown first).
                def there():
                    nonlocal place
                    place = where(ctx.observe_one(name).get(game or "host") or {})
                    return place is not None and math.dist(place, value) <= within
                ctx.wait_for(f"{name} within {within} of {value}", there, seconds,
                             explain=lambda: f"in the {game or 'host'}'s game at {place}")
            if place is None or math.dist(place, value) > within:
                raise ctx.failure(f"{name}: in the {game or 'host'}'s game at {place}, not within {within} of {value}")
            return {"at": place}
        raise ctx.failure(f"unknown check {check!r}")


    def expect_crosshair(ctx, name, game, seconds=2.0):
        """In `game` (or each), the player faces `name` in first person and the crosshair takes it (CrosshairPickData,
        written by PickCrosshairReference 40620): what a player needs for its name and Activate prompt."""
        games = [("guest", "client")] if game in ("guest", "client") else [("host", "")] if game else [("host", ""), ("guest", "client")]
        ctx.refresh_handles()
        taken = {}
        for label, instance in games:
            ref = ctx.resolve(name, label)
            camera = lambda: ctx.player_command(instance, {"cmd": "camera"})
            if camera().get("state") in (8, 9):  # third person: the view key, as a player
                ctx.hold_key(instance, "f", 0.1)
                ctx.wait_for(f"[{label}] first person", lambda: camera().get("state") == 0, 5)
            ctx.act(instance, {"name": f"aims at {name}", "ready": ["takes_input"], "turn": {"face": ref, "rate": 180},
                               "until": ["aimed"], "seconds": 3})
            with contextlib.suppress(TestFailure):
                ctx.wait_for(f"[{label}] the crosshair on {name}", lambda: camera().get("crosshair") == ref, seconds)
            seen = camera()
            if seen.get("crosshair") != ref:
                looking = seen.get("looking") or {}
                hit = f"{looking.get('ref') or 0:X} at {looking.get('distance', 0):.0f} units" if looking.get("hit") else "nothing"
                raise ctx.failure(f"[{label}] the crosshair is on {seen.get('crosshair') or 0:X}, not {name} ({ref:X}); "
                                  f"the camera's ray hits {hit}")
            taken[label] = f"{ref:X}"
        return {"crosshair": taken}

    def expect_faces(ctx, name, of, game, within, seconds=0.0):
        """Actor `name`'s heading points at `of` within `within` degrees in each game asked, within `seconds`."""
        games = [("guest", "client")] if game in ("guest", "client") else [("host", "")] if game else [("host", ""), ("guest", "client")]
        def off():
            ctx.refresh_handles()
            angles = {}
            for label, instance in games:
                row = flatten(ctx.actor_row(instance, ctx.resolve(name, label)))
                other = flatten(ctx.actor_row(instance, ctx.resolve(of, label)))
                here, there = row.get("placement.position"), other.get("placement.position")
                heading = (row.get("placement.rotation") or [0, 0, None])[2]
                if not here or not there or heading is None:
                    angles[label] = None
                    continue
                angles[label] = round(facing_off(here, heading, there), 1)
            return angles
        ended = time.monotonic() + seconds
        wrong = lambda angles: any(a is None or a > within for a in angles.values())
        while wrong(got := off()):
            if time.monotonic() >= ended:
                raise ctx.failure(f"{name}: its body is {got} degrees off facing {of}, expected within {within:g}")
            time.sleep(0.2)
        return {"degrees_off": got}

    def expect_stands(ctx, name, game, seconds=0.0):
        """`name`, a player, stands on its feet as a person sees it in `game` (or each) within `seconds` (stand_problems)."""
        games = [("guest", "client")] if game in ("guest", "client") else [("host", "")] if game else [("host", ""), ("guest", "client")]
        ctx.refresh_handles()
        def problems():
            found = {}
            for label, instance in games:
                if wrong := stand_problems(ctx.actor_row(instance, ctx.resolve(name, label))):
                    found[label] = wrong
            return found
        if seconds and problems():
            try:
                ctx.wait_for(f"{name}: stands on its feet", lambda: not problems(), seconds)
            except TestFailure:
                pass
        if found := problems():
            raise ctx.failure(f"{name}: does not stand: " + " | ".join(f"[{label}] {'; '.join(p)}" for label, p in found.items()))
        return {"stands": [label for label, _ in games]}

    def expect_skeleton(ctx, name, game, within=5.0, seconds=0.0):
        """`name`'s skeleton follows the actor in `game` (or each): all through `seconds` (default 1), each of its feet within
        `within` units (at least 60: a stride) of its reference, seen from above. A skeleton the ragdoll driver holds stays
        where it was while its actor moves on (kill-moves.md, "A victim half cut short")."""
        from ..objects import AnimTrace
        games = [("guest", "client")] if game in ("guest", "client") else [("host", "")] if game else [("host", ""), ("guest", "client")]
        reach = max(within, 60.0)
        ctx.refresh_handles()
        trace = AnimTrace(ctx, f"skeleton-{name}", {instance: {ctx.resolve(name, label): "actor"} for label, instance in games}, video=False)
        with trace:
            started = time.monotonic()
            ctx.wait_for(f"{name}: read for {seconds or 1.0:g} s", lambda: time.monotonic() - started >= (seconds or 1.0), (seconds or 1.0) + 2)
            trace.take()
        worst = {}
        for label, instance in games:
            samples = [e for e in trace.entries if e["game"] == instance and e["kind"] == "pos"]
            # Both feet in every reading, across the whole window.
            read = [e for e in samples if len(e.get("feet") or []) == 2]
            span = (read[-1]["time"] - read[0]["time"]) if read else 0.0
            if not read or len(read) < len(samples) or span < 0.8 * (seconds or 1.0):
                raise ctx.failure(f"[{label}] {name}: its feet not read all through ({len(read)} of {len(samples)} readings, {span:.1f} s)")
            worst[label] = max(math.dist(foot[:2], e["pos"][:2]) for e in read for foot in e["feet"])
        if wrong := {label: gap for label, gap in worst.items() if gap > reach}:
            raise ctx.failure(f"{name}: its skeleton is apart from the actor: " +
                              ", ".join(f"[{label}] a foot {gap:.1f} units off" for label, gap in wrong.items()) + f" (a stride {reach:g})")
        return {"feet_off": {label: round(gap, 1) for label, gap in worst.items()}}

    def expect_actor(ctx, name, field, game, value, seconds=0.0, stays=False):
        """`field` of a handle's snapshot (ai.follow_target, state.dead) as expected within `seconds`, or, with `stays`,
        all through them (read every 0.2 s); see `expect`."""
        games = [("guest", "client")] if game in ("guest", "client") else [("host", "")] if game else [("host", ""), ("guest", "client")]
        ctx.refresh_handles()
        read = lambda: {label: flatten(ctx.actor_row(instance, ctx.resolve(name, label))).get(field) for label, instance in games}
        # A handle as the value of a target field (ai.combat_target, ai_state.head_track): that handle in each game.
        target = isinstance(value, str) and value != "set" and (value == "player" or value in ctx.handles())
        def as_target(label, instance):
            form = ctx.resolve(value, label)
            session = flatten(ctx.actor_row(instance, form)).get("mod.session_id")
            return (form, f"session {session}", [f"session {session}"])
        targets = {label: as_target(label, instance) for label, instance in games} if target else {}
        # The worn equipment list has no order: compared sorted. Others keep theirs (state.hands is [left, right]).
        unordered = lambda seen: sorted(seen) if field == "equipment" and isinstance(seen, list) else seen
        def wrong(got):
            if value is None:
                return len(set(repr(unordered(seen)) for seen in got.values())) > 1
            if target:
                return any(seen not in targets[label] for label, seen in got.items())
            if value == "set":
                return not all(got.values())
            # A float field (an engine rate reads 2.4999998): equal within a thousandth of the value.
            if isinstance(value, float):
                return any(not isinstance(seen, (int, float)) or abs(seen - value) > 1e-3 * max(1.0, abs(value))
                           for seen in got.values())
            return any(seen != value for seen in got.values())
        ended, started = time.monotonic() + seconds, time.monotonic()
        expected = 'the same in both' if value is None else repr(value)
        if stays:  # the first reading, every 0.2 s, and one at the deadline
            while True:
                if wrong(got := read()):
                    raise ctx.failure(f"{name}: {field} became {got} {time.monotonic() - started:.1f} s in, expected {expected} "
                                      f"all through {seconds:g} s")
                if time.monotonic() >= ended:
                    return {field: got}
                time.sleep(min(0.2, max(0.0, ended - time.monotonic())))
                ctx.refresh_handles()
        while wrong(got := read()):
            if time.monotonic() >= ended:
                raise ctx.failure(f"{name}: {field} is {got}, expected {expected}")
            time.sleep(0.2)
        return {field: got}


    def expect_player(ctx, field, game, value, seconds=0.0, within=0.0):
        """`field` of that game's player_state (its own state its save keeps: favorites, damage, timed effects, power
        cooldowns, trainings, first person) equals `value` within `seconds`; in both games with no `game`. Numbers
        (and lists of them, as damage) agree within `within`."""
        games = [("guest", "client")] if game in ("guest", "client") else [("host", "")] if game else [("host", ""), ("guest", "client")]
        read = lambda: {label: ctx.player_command(instance, {"cmd": "player_state"}).get(field) for label, instance in games}
        number = lambda v: isinstance(v, (int, float)) and not isinstance(v, bool)
        def agrees(seen):
            if number(value) and number(seen):
                return abs(seen - value) <= within
            if isinstance(value, list) and isinstance(seen, list) and len(seen) == len(value) and all(map(number, value)):
                return all(number(a) and abs(a - b) <= within for a, b in zip(seen, value))
            return seen == value
        ended = time.monotonic() + seconds
        while (got := read()) and not all(agrees(seen) for seen in got.values()):
            if time.monotonic() >= ended:
                raise ctx.failure(f"player_state {field} is {got}, expected {value!r}")
            time.sleep(0.2)
        return {field: got}

    def expect_kept(ctx, field, value, seconds=0.0):
        """`field` of the guest's character record as the host keeps it for its saves (harness `records`, flattened)
        equals `value` within `seconds`."""
        key = ctx.player_record("client")["key"]
        read = lambda: flatten(ctx.kept_records("").get(key, {})).get(field)
        ended = time.monotonic() + seconds
        while (got := read()) != value:
            if time.monotonic() >= ended:
                raise ctx.failure(f"the host keeps the guest's {field} as {got!r}, expected {value!r}")
            time.sleep(0.2)
        return {field: got}

    def expect_no_guest_npcs(ctx, seconds=0.0):
        """The host owns every NPC: no loaded actor on the guest is its own but its player, read every 0.5 s through
        `seconds` (copy-contract.md, "A guest's own NPCs")."""
        ended, started = time.monotonic() + seconds, time.monotonic()
        while True:
            world = (ctx.game("client").read_status() or {}).get("world") or {}
            own = sorted(f"{(row.get('identity') or {}).get('name') or '?'} {int(form_id):08X}"
                         for form_id, row in world.items() if row.get("role") == "own" and not row.get("player"))
            if own:
                raise ctx.failure(f"the guest runs NPCs of its own, {time.monotonic() - started:.1f} s in: {', '.join(own)}")
            if time.monotonic() >= ended:
                return {"guest_npcs": 0, "loaded": len(world)}
            time.sleep(min(0.5, max(0.0, ended - time.monotonic())))

    def expect_commanded(ctx, name, by, seconds=10.0):
        """Actor `name` is commanded by `by` (handles) in both games within `seconds`: a summon's caster, each game's
        actor for it (the harness's `commanded`, MiddleProcess 0x218)."""
        games = (("host", ""), ("guest", "client"))
        wanted = {game: ctx.resolve(by, game) for game, _ in games}
        def read():
            return {game: ctx.player_command(instance, {"cmd": "commanded", "actor": ctx.resolve(name, game)})["commander"]
                    for game, instance in games}
        ctx.wait_for(f"[both] {name} is commanded by {by}", lambda: read() == wanted, seconds)
        return {"commander": wanted}

    def expect_props(ctx, least=1, seconds=10.0):
        """Every copy with 3D holds its owner's props (state.anim_objects, ANIO and drawn) within `seconds`, at least
        `least` owners holding one compared (docs/re/systems/animation-objects.md)."""
        ended = time.monotonic() + seconds
        while True:
            props_apart, compared = props_differences(ctx.game("").read_status(), ctx.game("client").read_status())
            if not props_apart and compared >= least:
                log(f"copies hold their owners' props: {compared} owners holding one compared")
                return {"compared": compared}
            if time.monotonic() >= ended:
                if props_apart:
                    raise ctx.failure("copies hold other props than their owners (owner, copy): " +
                                      " | ".join(f"{who} {held}" for who, held in sorted(props_apart.items())))
                raise ctx.failure(f"{compared} owners holding props compared, {least} needed: nothing was shown")
            time.sleep(0.5)


def props_differences(host_status, guest_status):
    """({name: (owner's props, copy's)} for each host-owned actor whose guest copy (with 3D) holds others, owners holding
    props compared): state.anim_objects of the two games' snapshots, matched by session id."""
    host = (host_status or {}).get("world") or {}
    guest = (guest_status or {}).get("world") or {}
    copies = {(row.get("mod") or {}).get("session_id"): row for row in guest.values() if row.get("role") == "copy"}
    apart, compared = {}, 0
    for form_id, own in host.items():
        copy = copies.get((own.get("mod") or {}).get("session_id")) if own.get("role") == "own" else None
        if not copy or not (copy.get("placement") or {}).get("has_3d"):
            continue
        held = sorted(map(tuple, (own.get("state") or {}).get("anim_objects") or []))
        shown = sorted(map(tuple, (copy.get("state") or {}).get("anim_objects") or []))
        compared += bool(held)
        if held != shown:
            apart[f"{(own.get('identity') or {}).get('name') or '?'} {int(form_id):08X}"] = (held, shown)
    return apart, compared


def facing_off(here, heading, there):
    """Degrees between a heading (radians, 0 north, clockwise: the engine's angle z) and the bearing from here to there."""
    bearing = math.atan2(there[0] - here[0], there[1] - here[1])
    return abs((math.degrees(bearing - heading) + 180) % 360 - 180)


def where(row):
    """A shown thing's place: an actor's actual or position, a reference's position."""
    if not row:
        return None
    return row.get("actual") or row.get("position")


# Recorded tool -> its scenario line; None: not part of the test (looking, the duo, the recorder).
_INSTANCE = {"host": "", "guest": "client", "client": "client", "": ""}


# Verbs that only read: left out of an exported scenario.
READ_VERBS = {"witness", "witness_mood", "party_bounty", "bounty_total"}

# Harness commands that only read: left out of an exported scenario.
_READS = {"status", "dialogue", "camera", "world_clock", "counters", "papyrus_result", "path_request", "path_probe", "screen", "item_count"}


def _lines(say):
    """Dialogue lines as `pick` takes them: a number is an index."""
    return [int(line) if str(line).isdigit() else line for line in say]


def _line(tool, args):
    game = repr(_INSTANCE.get(args.get("game", "host"), ""))
    match tool:
        case "scene":
            return f"ctx.scene(save={args.get('save') or None!r}, at={args.get('at') or None!r}, pin={args.get('pin', True)!r})"
        case "find":
            return f"ctx.find({args['name']!r}, {args.get('handle') or None!r})"
        case "go_to":
            return f"ctx.go_to({game}, {args['target']!r}, {args.get('within', 100.0)!r}, {args.get('straight', False)!r}, {args.get('by_input', False)!r})"
        case "talk":
            return f"ctx.talk({game}, {args['target']!r}, {_lines(args.get('say') or [])!r})"
        case "use":
            return f"ctx.use({game}, {args['target']!r})"
        case "take":
            return f"ctx.take({game}, {args['target']!r})"
        case "pick_lock":
            return f"ctx.pick_lock({game}, {args['target']!r})"
        case "pickpocket":
            return f"ctx.pickpocket({game}, {args['target']!r}, {args['item']!r}, {args.get('caught', False)!r})"
        case "fight":
            return f"ctx.fight({game}, {args['target']!r}, {args.get('hits', 30)!r}, {args.get('until_dead', True)!r})"
        case "world_freeze":
            return f"ctx.freeze_world({args.get('frozen', True)!r})"
        case "step":
            return f"ctx.step_world({args.get('frames', 1)!r})"
        case "stage":
            return f"ctx.stage({args['spec']!r})"
        case "name_handle":
            return f"ctx.name_handle({args['name']!r}, {{'host': {args.get('host', 0)!r}, 'guest': {args.get('guest', 0)!r}}})"
        case "needs_save":
            return f"ctx.needs_save({args['save']!r})"
        case "console":
            if re.match(r"(\S+\.)?(get|is)\w*\b", args["line"], re.I):  # a read: looking, not part of the test
                return None
            return f"ctx.console_on({game}, {args['line']!r})"
        case "harness":
            if args["request"].get("cmd") in _READS:
                return None
            return f"ctx.player_command({game}, {args['request']!r})"
        case "act":
            return f"ctx.act({game}, {args['spec']!r})"
        case "press":
            return f"ctx.hold_key({game}, {args['key']!r}, {args.get('seconds', 0.1)!r})"
        case "mouse":
            return f"ctx.mouse_on({game}, {args.get('action', 'click')!r}, {args.get('button', 1)!r})"
        case "expect":
            extra = "".join(f", {key}={args[key]!r}" for key in ("within", "game", "value", "of", "field", "seconds") if args.get(key) not in (None, ""))
            return f"ctx.expect({args['name']!r}, {args['check']!r}{extra})"
        case "drop":
            return f"ctx.drop_item({args['game']!r}, {args['item']!r}, {args['name']!r})"
        case "wait_rest":
            return f"ctx.wait_rest({args['name']!r}, {args.get('game', 'host')!r})"
        case "arrives_with_party":
            return f"ctx.arrives_with_party({game}, {args.get('within', 3000.0)!r})"
        case "travel":
            return f"ctx.go_far({game}, {args['command']!r})"
        case "solo_move":
            return f"ctx.solo_move({game}, {args['x']!r}, {args['y']!r})"
        case "leave_dialogue":
            return "ctx.close_dialogues()"
        case "equip":
            return f"ctx.equip_weapon({game}, {int(args.get('item') or '0', 16)!r})"
        case "kill_move_exchange":
            first = f", {_INSTANCE.get(args['first'], '')!r}" if args.get("first") else ""
            return f"ctx.kill_move_exchange({{g: ctx.other_player(ctx.actors_on(g)) for g in ('', 'client')}}{first})"
        case "menu":
            return f"ctx.menu({game}, {args['name']!r}, {args.get('show', True)!r})"
        case "spec_step":
            return f"ctx.spec_step({args['step']!r})"
        case "checkpoint":
            return f"ctx.checkpoint({args.get('name', 'mcp-checkpoint')!r})"
        case "retry":
            return f"ctx.retry({args.get('name') or None!r})"
        case "verb":
            if args["name"] in READ_VERBS:
                return None
            verb_args = {**(args.get("args") or {})}
            if "instance" in verb_args:
                verb_args["instance"] = _INSTANCE.get(verb_args["instance"], verb_args["instance"])
            return f"ctx.{args['name']}(" + ", ".join(f"{key}={value!r}" for key, value in verb_args.items()) + ")"
        case "together":
            body = [line for lane in args["lanes"] if (line := _called(lane["call"], lane.get("args") or {}))]
            if not body:
                return None
            return "ctx.together([\n" + "".join(f"    lambda: {line},\n" for line in body) + f"], sync={args.get('sync', 'frame')!r})"
        case "rounds":
            body = [line for name, given in ((args.get("reset"), args.get("reset_args")), (args["call"], args.get("args")))
                    if name and (line := _called(name, given or {}))]
            if not body:
                return None
            return f"for _ in range({args.get('count', 10)!r}):\n" + "\n".join(f"    {line}" for line in body)
    return None


# Tools that only look or run the duo: never part of a test (a name in `rounds` that is neither these nor a replayed
# tool is a Session verb).
LOOKS = {"jitter", "smoothness", "wire_cost", "duo_start", "vanilla_start", "duo_wait", "duo_stop", "status", "look", "terrain", "observe", "why", "press_to_motion", "profile",
         "counters", "network", "job_wait", "quest_walk", "screenshot", "record_export", "record_start", "unstage",
         "scene_reset", "verbs", "rounds", "trace_start", "trace_read", "trace_mark", "trace_stop", "log", "mcp_reload", "kill_move_check"}


def _called(name, args):
    """A call `rounds` repeats as its scenario line: a replayed tool's, else a verb's."""
    if (line := _line(name, args)) or name in LOOKS:
        return line
    return _line("verb", {"name": name, "args": args})


CHECKING_VERBS = ("pick_lock", "storm_call")


def _is_expect(entry):
    """A check, kept even when it failed (a failing expect is the bug): the tool, a verb that checks what it did
    (pick_lock), or an expect* verb through `verb`."""
    name = entry["args"].get("name", "") if entry["tool"] == "verb" else entry["tool"]
    return name.startswith("expect") or name in CHECKING_VERBS


def _replayed(entry):
    """A call's arguments as it ran: `rounds` replays the rounds it ran (it may have stopped at `until`)."""
    ran = (entry.get("result") or {}).get("ran") if isinstance(entry.get("result"), dict) else None
    return {**entry["args"], "count": ran} if entry["tool"] == "rounds" and ran is not None else entry["args"]


def export_scenario(entries, name, doc, tags, recorded=None):
    """A recorded session as a scenario module: its calls in order (failed ones left out, except expects: a failing
    expect is the bug), in a try that unstages and thaws the world. `recorded` (the session's file) stamps it."""
    lines = [line for entry in entries if entry["ok"] or _is_expect(entry)
             if (line := _line(entry["tool"], _replayed(entry)))]
    if not lines:
        raise ValueError("nothing recorded to replay")
    if any(re.search(r"'(host|guest)_player'", line) for line in lines):  # named by scene_reset, which isn't recorded
        lines.insert(0, "ctx.name_players()")
    body = "\n".join("\n".join(f"        {part}" for part in line.split("\n")) for line in lines)
    if any(entry["tool"] == "needs_save" for entry in entries):  # the runner's saved-story fixture
        tags = [*tags, "late-save"]
    if any(entry["tool"] == "scene" and (entry["args"].get("save") or entry["args"].get("at")) for entry in entries):
        tags = [*tags, "scene"]  # away from the baseline: the flow checks its own start (registry.py)
    stamp = f"# recorded: {recorded or 'unnamed session'}, {len(entries)} calls (scripts/check_scenarios.py)\n"
    return (f'"""{doc}\n\nRecorded with the repro MCP (docs/design/repro-mcp.md)."""\n{stamp}'
            f"NAME = {name!r}\nTAGS = {sorted(set(tags))!r}\nDOC = {doc!r}\n\n\n"
            f"def run(ctx):\n    try:\n{body}\n    finally:\n        ctx.unstage()\n")


def export_spec(entries, name, doc, tags):
    """A recorded session made only of spec steps, as a shared spec (Code/tests/specs): None when a call isn't one."""
    replayed = [entry for entry in entries if _line(entry["tool"], entry["args"])]
    if not replayed or any(entry["tool"] != "spec_step" for entry in replayed):
        return None
    return {"name": name, "doc": doc, "tags": sorted(set(tags)), "steps": [entry["args"]["step"] for entry in replayed]}


def _spec_steps(tool, args):
    """A recorded call as shared-spec steps, None when it has none (the fake has no walking, talking or menus)."""
    match tool:
        case "spec_step":
            return [args["step"]]
        case "stage":
            spec = args["spec"]
            if spec.get("players") or spec.get("objects"):
                return None
            steps = [{"do": "stage_npc", "ref": npc["ref"], "as": npc["name"]} if "ref" in npc else
                     {"do": "spawn_npc", "base": npc["base"], "as": npc["name"]} for npc in spec.get("npcs", [])]
            steps += [{"do": "add_items", "game": item.get("who", "host"), "ref": "0x14", "item": f"0x{item['item']}"
                       if isinstance(item["item"], str) else hex(item["item"]), "count": item.get("count", 1)} for item in spec.get("items", [])]
            return steps
        case "expect" if args.get("check") == "agree":
            return [{"expect": "actors agree"}]
    return None


def spec_draft(entries, name, doc):
    """As much of a recording as the shared specs can say, and a line for each call they can't: step 2 of the bug-fix
    flow starts from this; a flow on the fake is written by hand from what is left."""
    steps, leftovers = [], []
    for entry in entries:
        if not (entry["ok"] or _is_expect(entry)) or not (line := _line(entry["tool"], _replayed(entry))):
            continue
        if (mapped := _spec_steps(entry["tool"], entry["args"])) is None:
            leftovers.append(f"no spec step: {line}")
        else:
            steps += mapped
    return {"name": name, "doc": doc, "steps": steps}, leftovers


class PressTiming:
    """Frames and ms from a real key press to the player's own motion: our games through the animation trace, the
    vanilla stand-in through its player_trace (red flag 3's measurement, kept as a verb)."""

    def press_to_motion(ctx, instance, key="w", presses=5, hold=0.5, vanilla=False):
        env, window = ctx.game_window(instance)
        pressed_at = []
        def press_all(between):
            for _ in range(presses):
                between()
                subprocess.run(["xdotool", "windowfocus", window], env=env, check=True, stderr=subprocess.DEVNULL)
                subprocess.run(["xdotool", "keydown", key], env=env, check=True, stderr=subprocess.DEVNULL)
                pressed_at.append(time.time())
                time.sleep(hold)
                subprocess.run(["xdotool", "keyup", key], env=env, check=True, stderr=subprocess.DEVNULL)
        if vanilla:
            game = ctx.game(instance)
            switch, trace = game.control / "player_trace.on", game.control / "player_trace.txt"
            trace.unlink(missing_ok=True)
            switch.write_text("")
            time.sleep(0.6)  # the stand-in checks the switch every 250 ms
            press_all(lambda: time.sleep(1.0))
            time.sleep(1.0)
            switch.unlink(missing_ok=True)
            points = [(int(us) / 1e6, (float(x), float(y))) for us, x, y, _, _ in
                      (line.split() for line in trace.read_text().splitlines())]
        else:
            from ..objects import AnimTrace
            with AnimTrace(ctx, f"press-{instance or 'host'}", {instance: {0x14: "me"}}, video=False) as recorded:
                press_all(lambda: (f := ctx.game_frame(instance)) and ctx.wait_for(
                    "standing still", lambda: ctx.game_frame(instance) > f + 50, 5))
                frame = ctx.game_frame(instance)
                ctx.wait_for("a last second", lambda: ctx.game_frame(instance) > frame + 60, 5)
            points = [(e["time"], tuple(e["pos"][:2])) for e in recorded.entries if e["kind"] == "pos" and e["who"] == "me"]
        rows = []
        for pressed in pressed_at:
            before = [p for p in points if p[0] <= pressed]
            after = [p for p in points if p[0] > pressed]
            if not before or not after:
                continue
            moved = next((i for i, p in enumerate(after) if math.dist(p[1], before[-1][1]) > 0.5), None)
            rows.append({"frames": None if moved is None else moved + 1,
                         "ms": None if moved is None else round((after[moved][0] - pressed) * 1000)})
        return rows


class RefSteps:
    """How references move frame by frame, on our games or the vanilla stand-in: walking or stepped by position
    writes (owners-move-without-walking's vanilla control)."""

    def ref_steps(ctx, refs, seconds=12.0, instance="", vanilla=False, arrive=None):
        """How each reference in `refs` (form IDs) moved over the next `seconds`, frame by frame, on that game: the
        distance, the frames it moved in, and its jumps (over 10 units in one frame, under 200: no teleport). A walk
        moves a little every frame; an actor stepped by the virtual path follower jumps every few hundred ms.
        vanilla=True reads the vanilla stand-in's ref_trace (vanilla_start), else the animation trace. With `arrive`
        (a cell) the trace starts first, then the party (or the stand-in's player) goes there by coc."""
        def go():
            if arrive and vanilla:
                ctx.console_on(instance, f"coc {arrive}")
            elif arrive:
                ctx.both_go(arrive)
        if vanilla:
            game = ctx.game(instance)
            switch, trace = game.control / "ref_trace.on", game.control / "ref_trace.txt"
            trace.unlink(missing_ok=True)
            def rows():
                lines = trace.read_text().splitlines() if trace.exists() else []
                return [line.split() for line in lines[:-1]]  # the last line may be half written
            try:
                switch.write_text(" ".join(f"{ref:X}" for ref in refs))
                go()
                ctx.wait_for("[vanilla] the stand-in traces the references", lambda: rows(), 60)
                first = int(rows()[0][0])
                ctx.wait_for(f"[vanilla] {seconds}s traced", lambda: int(rows()[-1][0]) - first >= seconds * 1e6, seconds + 10)
            finally:
                switch.unlink(missing_ok=True)
            points = collections.defaultdict(list)
            for us, ref, x, y, _ in rows():
                if int(us) - first <= seconds * 1e6:
                    points[int(ref, 16)].append((float(x), float(y)))
        else:
            from ..objects import AnimTrace
            with AnimTrace(ctx, f"ref-steps-{instance or 'host'}", {instance: {ref: f"{ref:X}" for ref in refs}},
                           video=False) as recorded:
                go()
                started = time.monotonic()
                ctx.wait_for(f"{seconds}s traced", lambda: time.monotonic() - started >= seconds, seconds + 5)
            points = collections.defaultdict(list)
            for e in recorded.entries:
                if e["kind"] == "pos" and e.get("game", instance) == instance:
                    points[int(e["who"], 16)].append(tuple(e["pos"][:2]))
        result = {}
        for ref, places in points.items():
            steps = [math.dist(a, b) for a, b in zip(places, places[1:])]
            steps = [s for s in steps if s < 200.0]
            result[f"{ref:08X}"] = {"travelled": round(sum(steps)), "frames": len(steps),
                                    "moving_frames": sum(s > 0.05 for s in steps),
                                    "jumps": sum(10.0 < s for s in steps),
                                    "biggest": round(max(steps, default=0.0), 1)}
        return result
