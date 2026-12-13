"""Scenarios dialogue for the co-op harness."""
import math
import time

from . import visit_exit
from .dialogue_witness import guest_recruits, says_guest_line
from ..common import (
    ACTIVATE_KEY,
    AMREN,
    BANNERED_MARE,
    BEGGARS_QUEST,
    BRENUIN,
    CARRY_WEIGHT,
    CLAW_FOUND_LINES,
    CLAW_TOPIC,
    DO_NOTHING_PACKAGE,
    ESCAPE_KEY,
    GIFT_OF_CHARITY,
    GIVE_COIN_INFO,
    GIVE_COIN_TOPIC,
    GOLD,
    GOLDEN_CLAW,
    GOLDEN_CLAW_QUEST,
    HOME_CELL,
    HULDA,
    HULDA_COLLEGE_LINES,
    HULDA_COLLEGE_TOPIC,
    LUCAN,
    LUCAN_TROUBLE_TOPIC,
    LYDIA,
    NORD_RACE,
    NO_CLAW_LINE,
    ONE_HANDED_SKILL,
    ONMUND,
    ONMUND_FEW_NORDS,
    ONMUND_GREETINGS,
    ONMUND_NOT_A_NORD,
    PERSUADE_ACHIEVEMENT_STATS,
    ROOT,
    SPEECH_SKILL,
    STEED_ABILITY,
    TAB_KEY,
    TRAINING_MENU,
    TRAINING_TOPIC,
    UNGRIEN,
    UNGRIEN_PERSUADE_TOPIC,
    UNGRIEN_TOPIC,
    WEAPON_SHEATHED,
)
from ..errors import TestFailure
from ..objects import AnimTrace
from ..comparisons import distance
from ..utilities import log

PLAYER = 0x14

LUCAN_SHOP = 0x7F6BB  # "What have you got for sale?"
CLIP_TOPICS = 6  # topics asked before Lucan is taken to have no gesture to give
CLIP_DELAY = 1.0  # seconds a copy's clip may start after its owner's: 99% of saved starts were within 0.85
BLENDED_CLIPS = ("MT_Walk", "MT_Run", "MT_Turn", "Sneak_")  # a blender's children: variables weigh them, none is started
COUNTER_ARMS = "AnimObjectCounterRightToArm"  # a shopkeeper at a counter crossing their arms: no action starts it
COUNTER_CROSSED = "AnimObjectCounterIdleArmsLoopRight"


def scenario_copy_ends_voice_line(ctx):
    """The host player talks to its NPC: she greets him, and the client's copy plays the same line
    (NotifyDialogue) with the same subtitle (NotifySubtitle) and ends it, as the host's NPC does. SpeakSound only queues a line; the engine's
    voice upkeep in Character::UpdateAI starts and ends it (Actor::UpdateSoundCallback,
    Character::UpdateVoiceTimer), which copies run from HookUpdateAI. A copy holds a package, its owner's
    (AiStateService) or the engine's do-nothing one (HookCheckForNewPackage): an actor without one gets no
    UpdateAI once its 3D is far enough from the camera to fade (Character::ShouldOnlyCheckPackage)."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    try:
        ctx.wait_for(f"[client] copy {copy:08X} holds its owner's package or the do-nothing one",
                 lambda: ctx.package_type("client", copy) == DO_NOTHING_PACKAGE
                 or (ctx.package_type("client", copy) not in (None, -1)
                     and ctx.ai_state("client", copy).get("package") == ctx.ai_state("", npc).get("package")), 5)
        ctx.place_before("", npc, 100)
        ctx.activate_on("", npc)
        ctx.wait_for("[host] NPC's line plays", lambda: ctx.line_playing("", npc), 10)
        ctx.wait_for(f"[client] copy {copy:08X}'s line plays", lambda: ctx.line_playing("client", copy), 5)
        text = ctx.wait_for("[host] NPC's subtitle shows", lambda: ctx.subtitle("", npc), 5)
        ctx.wait_for(f"[client] copy {copy:08X} shows the same subtitle", lambda: ctx.subtitle("client", copy) == text, 5)
        ctx.wait_for("[host] NPC's line ends", lambda: ctx.line_over("", npc), 30)
        ctx.wait_for(f"[client] copy {copy:08X}'s line ends", lambda: ctx.line_over("client", copy), 5)
    finally:
        ctx.close_dialogues()
    ctx.hold()


def scenario_copy_answers_its_ai_procedure(ctx):
    # hand-written: the engine path is read (GetCurrentAIProcedure 21521) and it needs no play: a console line on each copy.
    """A condition asks a player's copy GetCurrentAIProcedure, as a script or a dialogue line can. The copy holds a do-nothing
    package of ours: with no procedure type the engine indexes its table at -1 and the game crashes (actor-ai-and-copies.md)."""
    for game in ("client", ""):
        copy = ctx.wait_for(f"[{game or 'host'}] the other player's copy is here", lambda: ctx.other_player(ctx.actors_on(game)), 10)
        printed = ctx.console_on(game, f"{copy:08X}.GetCurrentAIProcedure")
        if not any("Procedure >>" in line for line in printed):
            raise ctx.failure(f"[{game or 'host'}] copy {copy:08X} gave no procedure: {printed}")


def scenario_released_copy_takes_up_its_ai(ctx):
    # hand-written: the engine path is read in IDA, and a copy on its own do-nothing package needs a harness control.
    """The guest leaves while its copy of a game's own NPC holds its do-nothing package. Released, the NPC is the guest's own
    again and picks a package of its own, rather than standing frozen on one nothing ever ends (actor-ai-and-copies.md)."""
    ctx.both_go("Lucan's shop", f"player.moveto {LUCAN:X}")
    ctx.wait_for(f"[client] Lucan {LUCAN:X} is a copy here", lambda: ctx.actor_on("client", LUCAN).get("role") == "copy", 30)
    package_type = lambda: (ctx.actor_on("client", LUCAN).get("mod") or {}).get("package_type")
    def holds_do_nothing():  # the owner's next AI state puts its package back: ask until it shows
        ctx.player_command("client", {"cmd": "copy_do_nothing", "actor": LUCAN})
        return package_type() == 27
    ctx.wait_for(f"[client] copy {LUCAN:X} holds the do-nothing package", holds_do_nothing, 10)
    ctx.disconnect_client()
    try:
        ctx.wait_for(f"[client] {LUCAN:X}, released, picks a package of its own", lambda: package_type() not in (27, None), 10)
    finally:
        ctx.joins_with_world("joins again, as a player does")  # with the host's save: a running game's rejoin keeps its own world
        ctx.both_go("the blank cell", "coc QASmoke")  # the end's comparison is of the session, not of this shop (bugs.md, After a guest rejoins)


def scenario_copy_unloads_with_stored_package(ctx):
    # hand-written: the engine path is read in IDA (ExtraDataList::SaveGame 12094, 42528); the pair needs a harness control.
    """A guest's copy of a game NPC that is not persistent holds a package an interrupt one stored (ExtraPackage and its
    ExtraPackageData, as dialogue, an alarm or a flee leaves them), then its do-nothing one, while a quest alias holds
    it. Keep the pair whole: a save of the NPC's changes reads the data's package from ExtraPackage unchecked, and a
    guest crashed so coming to Riverwood (actor-ai-and-copies.md, "A copy's stored package"). The party leaves: the
    guest holds the copy for the session, as one more owner beside the alias (PromoteReference). The alias lets go
    with its cell unloaded (DemoteReference): the copy stays held, in its cell, persistent, where a raw persistence flag
    was cleared and the copy unloaded under its hold (copy-lifecycle.md, "A held copy and a quest alias"). Its changes
    are written as a save writes them while the pair is on it (held, measured 2026-12-05, it carries neither)."""
    ctx.both_go("Riverwood", "coc Riverwood")
    def candidates():
        world = (ctx.game("client").read_status() or {}).get("world") or {}
        return [int(k) for k, a in world.items() if a.get("role") == "copy" and int(k) < 0xFF000000
                and ((a.get("mod") or {}).get("runtime") or {}).get("persistent") is False]
    npcs = ctx.wait_for("[client] a copy of a game NPC that is not persistent", candidates, 30)
    runtime = lambda npc: (ctx.actor_on("client", npc).get("mod") or {}).get("runtime") or {}
    # One with a running package whose data is stored (not every package has data, or is stored: flag 0x800).
    copy = next((npc for npc in npcs if (ctx.game("client").rpc({"cmd": "store_package_in_extra", "actor": npc}) or {}).get("ok")), None)
    if copy is None:
        raise ctx.failure(f"[client] none of {[f'{n:X}' for n in npcs]} stored a package with its data")
    ctx.player_command("client", {"cmd": "copy_do_nothing", "actor": copy})  # its InitiateDoNothingPackage runs now
    ctx.player_command("client", {"cmd": "promote_reference", "ref": copy, "owner": PLAYER})  # as a quest alias fills
    ctx.wait_for(f"[client] copy {copy:X} reads as held", lambda: runtime(copy).get("persistent"), 5)
    extras = runtime(copy)
    log(f"[client] copy {copy:X}: ExtraPackage {extras.get('extra_package')}, ExtraPackageData {extras.get('extra_package_data')}, "
        f"changes {extras.get('changes', 0):08X}")
    if not (extras.get("extra_package") and extras.get("extra_package_data")):
        raise ctx.failure(f"[client] copy {copy:X} on its do-nothing package lost its stored pair: {extras}")
    # The save that crashed, with the pair on it: its changes written as a save does (FormState::Save; ExtraDataList::
    # SaveGame 12094 -> 42528 reads the data's package from ExtraPackage).
    saved = ctx.game("client").rpc({"cmd": "form_save", "form": copy}) or {}
    if not saved.get("ok"):
        raise ctx.failure(f"[client] copy {copy:X}'s changes were not saved: {saved}")
    ctx.both_go("the blank cell", "coc QASmoke")
    ctx.console_on("client", "pcb")  # Riverwood's cells unload now, not when the buffer next fills
    held = ctx.wait_for(f"[client] {copy:X} is held with its cell unloaded", lambda: (lambda p: p if p.get("copy") and p.get("persistent")
                        and not p.get("cell_attached") else None)(ctx.actor_place("client", copy)), 10)
    ctx.player_command("client", {"cmd": "demote_reference", "ref": copy, "owner": PLAYER})  # the alias clears
    place = ctx.actor_place("client", copy)
    if not (place.get("copy") and place.get("persistent") and place.get("cell") == held["cell"]):
        raise ctx.failure(f"[client] copy {copy:X} let go by the alias is no longer held: {place} (before {held})")
    if place.get("extra_package_data") and not place.get("extra_package"):
        raise ctx.failure(f"[client] copy {copy:X} kept ExtraPackageData without its ExtraPackage (its save reads a null package)")


def scenario_npc_clips_match(ctx):
    """At Lucan's in Riverwood every NPC, Lucan unrestrained in conversation with the host until his copy takes an idle,
    has each clip's file before its copy starts it (harness trace `clips`), as its owner does. Names the clips skipped.
    The talk is quest-gold-turn-in-guest's teleport and activation, from behind him and with him unrestrained."""
    started = not ctx.quest_running("", GOLDEN_CLAW_QUEST)
    ctx.both_go("Lucan's shop", f"player.moveto {LUCAN:X}")
    try:
        # His topics are this quest's: a run before this one left it stopped.
        if started:
            ctx.console_on("", "resetquest MS13")
            ctx.console_on("", "startquest MS13")
            ctx.wait_for("[host] MS13 runs", lambda: ctx.quest_running("", GOLDEN_CLAW_QUEST), 10)
        ctx.wait_for(f"[host] Lucan {LUCAN:X} is here", lambda: ctx.host_npc_state(LUCAN).get("session_id", -1) >= 0, 30)
        owners = {int(i): s["session_id"] for i, s in ctx.local_player("").get("local_actors", {}).items() if s.get("session_id", -1) >= 0}
        names = {i: f"{i:X}" for i in owners}
        copies = {ctx.copy_of("client", sid): names[i] for i, sid in owners.items()}
        log(f"watching {sorted(names.values())}")
        lucan = names[LUCAN]
        lucan_copy = next(copy for copy, name in copies.items() if name == lucan)
        with AnimTrace(ctx, "npc-clips", {"": names, "client": copies}) as trace:
            def yaw():
                trace.take()
                return next((e["yaw"] for e in reversed(trace.entries) if e["game"] == "" and e["who"] == lucan and e["kind"] == "pos"), None)
            # As a player found it: teleported behind him and talked, the other game looking on.
            behind = (math.degrees(ctx.wait_for("[host] Lucan's heading is read", yaw, 10)) + 180) % 360
            ctx.place_before("", LUCAN, 110, behind)
            ctx.place_before("client", lucan_copy, 200, (behind + 180) % 360)
            # Standing he gestures as he speaks; leaning on his counter he gives none, and mid sit-down he opens no menu
            # (dev's plugin too). Moved to where he is, he leaves the counter.
            def sits():
                return ctx.actor_state("", LUCAN).get("state", {}).get("sit_sleep")
            ctx.wait_for("[host] Lucan stands or sits, not between the two", lambda: sits() in (0, 3), 30)
            if sits() == 3:
                ctx.console_on("", f"{LUCAN:X}.moveto {LUCAN:X}")
                ctx.wait_for("[host] Lucan stands", lambda: sits() == 0, 10)
            ctx.activate_on("", LUCAN)
            def unopened():  # why his menu stayed shut: his state, and what the host's conversation holds
                state, talk = ctx.actor_state("", LUCAN).get("state", {}), ctx.dialogue("")
                return (f"Lucan sit state {state.get('sit_sleep')}, AI {ctx.ai_state('', LUCAN)}; the host's dialogue: "
                        f"menu {talk.get('menu')}, speaker {talk.get('speaker')}, {dict((k, v) for k, v in talk.items() if k not in ('menu', 'speaker', 'swf'))}")
            ctx.wait_for("[host] the menu opens on Lucan", lambda: ctx.talking_to("", LUCAN), 15, explain=unopened)
            talking = time.time()
            def owner_idle():
                # The trace up to this moment: a gesture at his line's end is recorded a frame after the line is over.
                asked = time.time()
                while time.time() < asked + 5:
                    trace.take()
                    if any(e["game"] == "" and e["time"] >= asked for e in reversed(trace.entries)):
                        break
                # One he keeps: an action a frame after it replaces it, and a copy's trace shows a frame's last action.
                acts = [e for e in trace.entries if e["game"] == "" and e["who"] == lucan and e["kind"] == "action"]
                return next((e for i, e in enumerate(acts) if is_clip_action(e, talking) and e["time"] < asked - 0.2
                             and not any(0 <= later["time"] - e["time"] < 0.2 for later in acts[i + 1:])), None)
            # Past his greeting he stands silent: asking him things makes him speak, and a line brings its gesture.
            for _ in range(CLIP_TOPICS):
                if owner_idle():
                    break
                if not ctx.talking_to("", LUCAN):
                    ctx.activate_on("", LUCAN)
                    ctx.wait_for("[host] the menu opens on Lucan again", lambda: ctx.talking_to("", LUCAN), 15)
                # His last line can end the talk, and a run before this one may have asked everything: his greeting
                # brings a line and a gesture too.
                ctx.wait_for("[host] Lucan's menu takes a pick or closes",
                             lambda: ctx.menu_takes_pick("") or not ctx.talking_to("", LUCAN), 30)
                if not ctx.talking_to("", LUCAN):
                    continue
                # His shop is no line: it opens the barter menu over the conversation.
                shown = ctx.topics_shown("")
                asks = [topic for topic in shown if topic != LUCAN_SHOP]
                if not shown:
                    ctx.wait_for("[host] Lucan finishes his greeting", lambda: ctx.line_over("", LUCAN), 60)
                    ctx.close_dialogues()
                    continue
                if not asks:  # everything else is asked
                    break
                ctx.pick_with_keys("", asks[0])
                ctx.wait_for("[host] Lucan answers", lambda: ctx.line_playing("", LUCAN) or not ctx.talking_to("", LUCAN), 15)
                ctx.wait_for("[host] Lucan finishes", lambda: ctx.line_over("", LUCAN), 60)
            idle = ctx.wait_for("[host] Lucan performs an idle in conversation", owner_idle, 5)
            def copy_idle():
                trace.take()
                return next((e for e in trace.entries if e["game"] == "client" and e["who"] == lucan and is_clip_action(e, talking)
                             and e["idle"] == idle["idle"]), None)
            taken = ctx.wait_for(f"[client] Lucan's copy takes {idle['event']}", copy_idle, 10)
            def copy_clips_after():
                trace.take()
                return any(e["game"] == "client" and e["who"] == lucan and e["kind"] == "clips" and e["time"] >= taken["time"] for e in trace.entries)
            ctx.wait_for("[client] the copy's clips change with it", copy_clips_after, 10)
            through = watch_through(ctx, trace, taken["time"])
        played = sum(len(e["detail"]) for e in trace.entries if e["kind"] == "clips" and e["game"] == "client")
        if skipped := skipped_clips(trace):
            raise ctx.failure(f"{len(skipped)} of {played} clips started without their files: " + " | ".join(skipped[:6]))
        log(f"[client] all {played} clips read had their files")
        require_clips_match(ctx, trace, through=through)
    finally:
        ctx.wait_for("[host] Lucan finishes his line", lambda: ctx.line_over("", LUCAN), 60)
        ctx.close_dialogues()
        # What he was asked moved his quest on: the next run starts it again.
        ctx.console_on("", "stopquest MS13")
        ctx.both_go(HOME_CELL)


def counter_pair(host, guest, after=None):
    """The same continuing owner can acquire a different copy form after the guest loads."""
    owner = next((row for row in host if row["role"] == "owner" and row["form"] == LUCAN), None)
    if not owner or not owner["on_stream"] or (after and owner["actor"] != after["actor"]):
        return None
    floor = after["last"] if after else 0
    copies = [row for row in guest if row["role"] == "copy" and row["actor"] == owner["actor"]]
    if len(copies) == 1 and copies[0]["on_stream"] and min(owner["last"], copies[0]["last"]) > floor:
        return owner, copies[0]


def rejoin_at_counter(ctx):
    def rows(game):
        return ctx.graph_stream(game, {})["actors"]

    owner, copy = ctx.wait_for("Lucan already plays on both games",
                               lambda: counter_pair(rows(ctx.host), rows(ctx.guest)), 30)
    visit = ctx.player_command("guest", {"cmd": "status"})["session"]
    guest = ctx.player_command("guest", {"cmd": "character"})
    identity = ctx.wait_for("one matching visiting character on the host", lambda: visit_exit.guest_id(
        ctx.player_command("host", {"cmd": "save_records"}), guest), 15)

    # Finish both watches before changing worlds. A trace holds references to the watched graphs.
    with AnimTrace(ctx, "counter-before", {"": {LUCAN: "Lucan"}, "client": {copy["form"]: "Lucan"}},
                   video=False) as trace:
        def at_counter():
            trace.take()
            return all(any(e["game"] == who and e["kind"] == "clips" and
                           any("AnimObjectCounter" in clip for clip in e["clips"]) for e in trace.entries)
                       for who in ("", "client"))

        ctx.wait_for("both games show Lucan at his counter before leaving", at_counter, 60)

    mark = ctx.log_mark("guest")
    ctx.player_command("guest", {"cmd": "disconnect"})
    visit_exit.wait_status(ctx, "guest", "the visit ends back in solo play",
                           lambda s: visit_exit.departed(s, visit, menu=False), 195, closed_since=mark)
    ctx.wait_for("the original copy's graph channel retires",
                 lambda: all(row["actor"] != owner["actor"] for row in rows(ctx.guest)), 10)

    with AnimTrace(ctx, "counter-alone", {"": {LUCAN: "Lucan"}}, video=False) as trace:
        def crossed():
            trace.take()
            latest = next((e for e in reversed(trace.entries) if e["kind"] == "clips"), None)
            return latest and latest["clips"] == [COUNTER_CROSSED]

        ctx.wait_for("Lucan has his arms crossed while the guest is away", crossed, 120)

    before = next((row for row in rows(ctx.host) if row["role"] == "owner" and row["actor"] == owner["actor"]), None)
    if not before or before["last"] <= owner["last"]:
        raise ctx.failure(f"Lucan's owner graph stopped or changed during the visit: {owner} -> {before}")
    command, _ = visit_exit.selection(visit["port"], None, (identity, guest))
    joined = ctx.start_session(command, _game=ctx.guest)
    if joined["world"] != visit["world"] or joined["port"] != visit["port"]:
        raise ctx.failure(f"The guest did not reload the same host world: {visit} -> {joined}")
    visit_exit.wait_status(ctx, "guest", "the transferred world is ready",
                           lambda s: visit_exit.playing(s, joined, guest=True))
    _, current = ctx.wait_for("Lucan's new copy plays past the pre-join update",
                              lambda: counter_pair(rows(ctx.host), rows(ctx.guest), after=before), 30)
    log(f"Lucan graph {before['actor']} advanced from {before['last']} to {current['last']} on {current['form']:X}")
    return current["form"]


def scenario_npc_counter_copy_falls_back_in(ctx):
    """Leave a working copy, rejoin while Lucan leans at his counter, then follow two arm crossings."""
    ctx.console_on("", "set gamehour to 12")
    ctx.both_go("Lucan's shop", f"player.moveto {LUCAN:X}")
    # Only travel home together once the guest has actually rejoined.
    copy = rejoin_at_counter(ctx)
    try:
        with AnimTrace(ctx, "npc-counter", {"": {LUCAN: "Lucan"}, "client": {copy: "Lucan"}}) as trace:
            def facing():
                trace.take()
                return next((e for e in reversed(trace.entries) if e["game"] == "" and e["kind"] == "pos"), None)

            pose = ctx.wait_for("Lucan's current heading", facing, 10)
            heading = math.degrees(pose["yaw"]) % 360
            ctx.place_before("", LUCAN, 170, heading)
            ctx.place_before("client", copy, 170, heading)
            # Sample real post-load inputs as well as watching the visible clip transitions.
            ctx.expect(LUCAN, "stream", seconds=5)

            def crossings(game, needed):
                trace.take()
                starts = [at for at, clip in clip_starts(trace, game, "Lucan") if clip == COUNTER_ARMS]
                return starts if len(starts) >= needed else None

            ctx.wait_for("[host] Lucan crosses his arms", lambda: crossings("", 1), 90)
            starts = ctx.wait_for("[host] Lucan crosses his arms again", lambda: crossings("", 2), 90)
            ctx.wait_for("[guest] his copy crosses its arms twice", lambda: crossings("client", 2), CLIP_DELAY * 3)
            through = watch_through(ctx, trace, starts[1])
        require_clips_match(ctx, trace, starts[0], through)
    finally:
        ctx.both_go(HOME_CELL)


def watch_through(ctx, trace, moment):
    """Keeps the trace on until both games have been watched a clip's delay past that moment. Returns that time."""
    through = moment + CLIP_DELAY + 0.1
    def watched():
        trace.take()
        return watched_until(trace) >= through
    ctx.wait_for("[both] a clip's delay is watched", watched, CLIP_DELAY * 5)
    return through


def watched_until(trace):
    """The last moment both games' traces cover, by anything they recorded (a place each frame), clips or not."""
    ends = [max((e["time"] for e in trace.entries if e["game"] == game), default=0.0) for game in ("", "client")]
    return min(ends)


def require_clips_match(ctx, trace, since=0.0, through=None):
    """Fails naming every clip one game started and the other did not, within the delay, from `since`; and if the trace
    does not reach `through`, the last moment that must be compared."""
    if through is not None and watched_until(trace) < through:
        raise ctx.failure(f"the trace stops {through - watched_until(trace):.1f}s short of the last clip's comparison")
    different, blended = clip_mismatches(trace, since=since)
    if blended:
        log(f"not compared, blended by variables: {blended} clip starts")
    if different:
        raise ctx.failure(f"{len(different)} clips differ between the games: " + " | ".join(different[:8]))
    log("every clip started in both games")


def clip_starts(trace, game, who):
    """(time, clip) for each clip that actor's graph started: one new in the list, or one whose start moved on (time less
    local time), which a loop's does by whole lengths. Whatever was playing when the trace began started earlier."""
    starts, before = [], None
    for entry in trace.entries:
        if entry["kind"] != "clips" or entry["game"] != game or entry["who"] != who:
            continue
        detail = entry.get("detail") or {}
        now = {clip: entry["time"] - (detail.get(clip) or {}).get("local_time", 0.0) for clip in entry["clips"]}
        if before is not None:
            for clip, began in now.items():
                local = (detail.get(clip) or {}).get("local_time", 0.0)
                length = (detail.get(clip) or {}).get("duration", 0.0)
                moved = began - before.get(clip, began)
                # A loop's start moves on by whole lengths, less what its blends slowed it (the same in both games).
                loops = length > 0 and abs(moved - round(moved / length) * length) < max(0.25, 0.05 * moved)
                if clip not in before or (moved > 0.3 and local < 0.5 and not loops):
                    starts.append((entry["time"], clip))
        before = now
    return starts


def clip_mismatches(trace, delay=CLIP_DELAY, since=0.0):
    """([each clip only one game started], blended clip starts left out) for the actors both games traced, from `since`."""
    different, blended = [], 0
    for who in sorted({e["who"] for e in trace.entries if e["kind"] == "clips"}):
        owner, copy = clip_starts(trace, "", who), clip_starts(trace, "client", who)
        owner_clips = [e["time"] for e in trace.entries if e["kind"] == "clips" and e["game"] == "" and e["who"] == who]
        copy_clips = [e["time"] for e in trace.entries if e["kind"] == "clips" and e["game"] == "client" and e["who"] == who]
        if not owner_clips or not copy_clips:
            continue
        # Clips are recorded when they change: how long each game was watched is in everything it recorded.
        first = max(owner_clips[0], copy_clips[0], since)
        owner_end = max(e["time"] for e in trace.entries if e["game"] == "" and e.get("who") == who)
        copy_end = max(e["time"] for e in trace.entries if e["game"] == "client" and e.get("who") == who)
        blended += sum(s[1].startswith(BLENDED_CLIPS) for s in owner + copy)
        owner = [s for s in owner if not s[1].startswith(BLENDED_CLIPS)]
        copy = [s for s in copy if not s[1].startswith(BLENDED_CLIPS)]
        taken = set()
        for at, clip in owner:
            match = next((i for i, (when, name) in enumerate(copy) if i not in taken and name == clip and at - 0.2 <= when <= at + delay), None)
            if match is not None:
                taken.add(match)
            elif first <= at <= copy_end - delay:
                different.append(f"{who} host {clip} at {at - first:.1f}s")
        different += [f"{who} guest {clip} at {at - first:.1f}s" for i, (at, clip) in enumerate(copy)
                      if i not in taken and first + delay <= at <= owner_end]
    return different, blended


def is_clip_action(entry, since):
    """An action that starts an idle or a gesture, after `since` (a move or a stop starts none of its own)."""
    event = entry.get("event", "")
    return (entry["kind"] == "action" and entry["time"] >= since and event.startswith(("Idle", "Dialogue", "MotionDriven"))
            and not event.startswith("IdleStop"))


def skipped_clips(trace):
    """Every clip a game started without its file: it reads as over at once (the engine's 0.01333 s), and the graph runs on."""
    return [f"[{e['game'] or 'host'}] {e['who']}: {clip}" for e in trace.entries if e["kind"] == "clips"
            for clip, state in e["detail"].items() if not state["loaded"] and state["at_end"]]


def scenario_dialogue_nobody_moves(ctx):
    """The client talks to its copy while the host stands 1500 units off: the host's player is the one talking
    (its game runs the conversation from where it stands, without its menu), and neither player is moved for it.
    The client's menu lists the options and stays open; its Tab, the last one out, ends it."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    try:
        # The client first, on her side away from the host's line (QASmoke's only one with floor), its copy with it.
        ctx.place_before("client", copy, 110, 270)
        guest = ctx.player_copy("")
        ctx.wait_for(f"[host] the client's copy {guest:08X} follows it to her", lambda: distance(
            ((ctx.actor_state("", guest).get("placement") or {}).get("position") or [1e9, 1e9])[:2],
            ctx.my_position("client")[:2]) < 50, 10)
        ctx.place_before("", npc, 1500, 90)
        spots = {name: ctx.my_position(name) for name in ("", "client")}
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[host] the player talks to {npc:08X} in the background", lambda: ctx.in_conversation("", npc), 10)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[client] the menu lists options",
                 lambda: ctx.talking_to("client", copy) and ctx.dialogue("client").get("options"), 10)
        for name in ("", "client"):
            if distance(ctx.my_position(name)[:2], spots[name][:2]) > 5:
                raise ctx.failure(f"[{name or 'host'}] the player was moved for the conversation")
        ctx.hold()
        ctx.tap_key("client", TAB_KEY)
        ctx.wait_for("[client] the menu closes", lambda: ctx.menu_closed("client"), 10)
        ctx.wait_for("[host] its conversation ends", lambda: not ctx.in_conversation("", npc), 10)
    finally:
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)

def scenario_dialogue_join_by_talking(ctx):
    """The host talks to its NPC with the client 2000 units off: the client stays out of it (no menu) and reads
    her line on its screen (relayed with the engine's force flag, so at any distance). Coming up to her copy and
    talking to it, the client joins: its menu opens on the copy, the host's conversation goes on."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    try:
        ctx.place_before("client", copy, 2000, 90)
        ctx.place_before("", npc, 110)
        ctx.activate_on("", npc)
        ctx.wait_for(f"[host] the player talks to {npc:08X}", lambda: ctx.talking_to("", npc), 10)
        ctx.wait_for(f"[client] the HUD shows copy {copy:08X}'s line", lambda: ctx.subtitle_on_screen("client") == copy, 10)
        ctx.place_before("client", copy, 110, 90)
        if ctx.dialogue("client").get("menu"):
            raise ctx.failure("[client] near her copy, the menu opened without talking to it")
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] talking to copy {copy:08X} joins", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[client] the menu lists options", lambda: ctx.talking_to("client", copy) and ctx.dialogue("client").get("options"), 10)
        if not ctx.talking_to("", npc):
            raise ctx.failure("[host] the client joining ended the host's conversation")
        ctx.hold()
    finally:
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)

def scenario_dialogue_host_in_background(ctx, *, _game=None):
    """The client talks to its copy with the host 800 units off: the host's game runs the conversation in the
    background (no menu, its player not turned, free to move) and shows her line on its HUD, while the client's
    menu opens. The host walks off and the conversation waits for a pick; walking back and talking to her, the
    host joins: its menu opens on the conversation under way. Then the
    host leaves it (Tab ends it for both), the client talks again, and a pick in the host's background
    conversation says her line: the follower line ends it for both."""
    _game = ctx.game(_game)
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    try:
        ctx.place_before("", npc, 800, 90)
        ctx.place_before("client", copy, 110)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[host] the player talks to {npc:08X} in the background", lambda: ctx.in_conversation("", npc), 10, _game=_game)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10, _game=_game)
        ctx.wait_for("[host] the conversation lists options", lambda: ctx.dialogue("").get("options"), 10, _game=_game)
        if ctx.dialogue("").get("menu"):
            raise ctx.failure("[host] 800 units off, the dialogue menu opened")
        ctx.wait_for(f"[host] the HUD shows {npc:08X}'s line", lambda: ctx.subtitle_on_screen("") == npc, 10, _game=_game)
        start = ctx.my_position("")
        # Straight away from her: checked placement may not put the host on the asked bearing.
        her = ((ctx.game("").read_status() or {}).get("player") or {}).get("local_actors", {}).get(str(npc), {}).get("position") or start
        away = math.degrees(math.atan2(start[0] - her[0], start[1] - her[1])) % 360
        ctx.console_on("", f"player.setangle z {away:.0f}")
        ctx.press("", "forward")  # the host takes input: no menu
        try:
            ctx.wait_for("[host] walks away from her", lambda: distance(ctx.my_position("")[:2], start[:2]) > 200, 10, _game=_game)
        except TestFailure:
            player = (ctx.game("").read_status() or {}).get("player") or {}
            log(f"[host] started at {[round(v) for v in start]}, now at {[round(v) for v in player.get('position', [])]}, "
                f"turned {player.get('rotation')}, NPC at {(player.get('local_actors') or {}).get(str(npc), {}).get('position')}")
            raise
        finally:
            ctx.release("", "forward")
        # Waiting for a pick, with no menu: the conversation stays (600 frames, about 10 s).
        frame = ctx.game_frame("")
        def waited():
            if not ctx.in_conversation("", npc) or not ctx.talking_to("client", copy):
                raise ctx.failure("[host] waiting for a pick without the menu, the conversation ended")
            return ctx.game_frame("") > frame + 600
        ctx.wait_for("[host] the conversation waits for a pick", waited, 30, _game=_game)
        ctx.face("", npc)
        ctx.press("", "forward")
        try:
            ctx.wait_for("[host] walks back to her", lambda: distance(ctx.my_position("")[:2], start[:2]) < 300, 10, _game=_game)
        finally:
            ctx.release("", "forward")
        if ctx.dialogue("").get("menu"):
            raise ctx.failure("[host] near her, the menu opened without talking to her")
        ctx.activate_on("", npc)
        ctx.wait_for(f"[host] talking to {npc:08X} joins: the menu opens", lambda: ctx.talking_to("", npc), 10, _game=_game)
        ctx.wait_for("[host] the menu lists options", lambda: ctx.dialogue("").get("options"), 10, _game=_game)
        ctx.hold()
        ctx.close_dialogues()

        ctx.place_before("", npc, 800, 90)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[host] the player talks to {npc:08X} in the background", lambda: ctx.in_conversation("", npc), 10, _game=_game)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10, _game=_game)
        guest_recruits(ctx, npc, copy)
        if not ctx.takes_input(""):
            raise ctx.failure(f"[host] after the conversation, a menu is open: {(_game.read_status() or {}).get('menus')}")
    finally:
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)

def scenario_dialogue_options_are_the_hosts(ctx):
    """Every menu shows the host's list, judged for the host's player: Brenuin offers "Here. Have a gold piece." only
    to a player carrying gold. Every player carries 10: the client talks to him (the host's game in the background) and
    its menu lists the coin. The client picks it: the host's game says Brenuin's answer, its script runs for the client
    (party-model.md, rule 2) and takes one coin from the guest's gold only (a spend is its spender's,
    inventory-changes.md "Gold"); the chat on both games names who said it. With no gold, nobody's menu lists the coin."""
    start_golds = ctx.player_golds()
    npc, _, copy = ctx.spawn_host_npc(BRENUIN, restrained=True)
    try:
        # The coin's line comes back 4 hours after it is said (an earlier run said it).
        ctx.console_on("", "set gamehour to gamehour + 5")
        ctx.set_party_gold(10)
        names = [name for name, host in ctx.session_players("").items() if not host]
        if len(names) != 1:
            raise ctx.failure(f"[host] lists {names} as the other players, the scenario needs the client alone")
        ctx.place_before("", npc, 110)
        ctx.place_before("client", copy, 110)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for(f"[host] the player talks to {npc:08X} in the background", lambda: ctx.in_conversation("", npc), 10)
        ctx.wait_for("[host] its list has the coin", lambda: ctx.lists_topic("", GIVE_COIN_TOPIC), 30)
        ctx.client_shows_hosts_list("with the coin")
        text = next(o["text"] for o in ctx.dialogue("client")["options"] if o["topic"] == GIVE_COIN_TOPIC)
        ctx.pick_with_keys("client", GIVE_COIN_TOPIC)
        ctx.wait_for(f"[host] {npc:08X} says his answer to the coin",
                 lambda: ctx.dialogue("").get("current_info") == GIVE_COIN_INFO, 10)
        ctx.wait_for(f"[client] copy {copy:08X} voices it", lambda: ctx.line_playing("client", copy), 5)
        ctx.wait_golds("only the guest gave the one coin", {"client": 9, "": 10})
        for name in ("", "client"):
            ctx.wait_for(f"[{name or 'host'}] the chat reads {names[0]}: {text}",
                     lambda name=name: ctx.chat_has(name, names[0], text), 5)
        ctx.close_dialogues()

        ctx.console_on("", "set gamehour to gamehour + 5")
        ctx.set_party_gold(0)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X} again", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[client] the menu shows its list", lambda: ctx.list_shown("client"), 30)
        ctx.client_shows_hosts_list("without the coin")
        if ctx.lists_topic("client", GIVE_COIN_TOPIC):
            raise ctx.failure("[client] its menu lists the coin, which the party cannot give")
        ctx.hold()
    finally:
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)
        for name in ("", "client"):
            ctx.console_on(name, f"player.dispel {GIFT_OF_CHARITY:X}")  # the coin's blessing on the giver
        ctx.set_golds(start_golds, wait=False)


def scenario_ability_stays_on_copy(ctx):
    """A permanent ability the client takes (the Steed Stone's) is its character's on the host: the copy has the spell
    (a host condition's HasSpell) and the client's carry weight, the host's own player neither. Both stay after the
    party changes cell (the copy's 3D unloads and loads) and after the client rejoins; removed, both go from the copy."""
    def holds(when):
        copy = ctx.client_on_host()
        ctx.wait_for(f"[host] the client's character has the Steed Stone {when}", lambda: ctx.has_spell("", copy, STEED_ABILITY), 10)
        carried = ctx.actor_value("client", 0x14, CARRY_WEIGHT)
        ctx.wait_for(f"[host] the client's character carries {carried:g}, as the client's own {when}",
                 lambda: ctx.actor_value("", copy, CARRY_WEIGHT) == carried, 10)
        return carried

    before = ctx.actor_value("client", 0x14, CARRY_WEIGHT)
    try:
        ctx.console_on("client", f"player.addspell {STEED_ABILITY:X}")
        if holds("once it takes it") <= before:
            raise ctx.failure(f"[client] the Steed Stone left its carry weight at {before:g}")
        if ctx.has_spell("", 0x14, STEED_ABILITY):
            raise ctx.failure("[host] its own player took the client's ability")
        ctx.both_go(BANNERED_MARE)
        holds("in the Bannered Mare")
        ctx.both_go(HOME_CELL)
        holds("back home")
        ctx.disconnect_client()
        ctx.wait_on("", "the client's character leaves the host's game", lambda actors: ctx.other_player(actors) is None)
        ctx.rejoin_client()
        holds("after rejoining")
        ctx.console_on("client", f"player.removespell {STEED_ABILITY:X}")
        copy = ctx.client_on_host()
        ctx.wait_for("[host] the client's character loses the Steed Stone with the client",
                 lambda: not ctx.has_spell("", copy, STEED_ABILITY), 10)
        ctx.wait_for(f"[host] the client's character carries {before:g} again",
                 lambda: ctx.actor_value("", copy, CARRY_WEIGHT) == before, 10)
    finally:
        if ctx.has_spell("client", 0x14, STEED_ABILITY):
            ctx.console_on("client", f"player.removespell {STEED_ABILITY:X}")

def expect_claw_lines(ctx, holder=None):
    """Read personal goods on their owners. Judge both candidates on the host, using live actor forms."""
    copy = ctx.client_on_host()
    last = {}

    def matches():
        for who, player in (("host", PLAYER), ("guest", copy)):
            count = ctx.item_count(who, PLAYER, GOLDEN_CLAW)
            line = ctx.judged_line("host", CLAW_TOPIC, LUCAN, player)
            last[who] = (count, line)
        return all(count == int(who == holder) and
                   (line in CLAW_FOUND_LINES if who == holder else line == NO_CLAW_LINE)
                   for who, (count, line) in last.items())

    ctx.wait_for(f"both bags and Lucan's lines agree on the claw holder ({holder})", matches, 10,
                 explain=lambda: f"last counts and INFOs {last}")
    return copy


def scenario_dialogue_line_judged_for_guest(ctx):
    """Lucan judges the host and guest separately as the golden claw moves between their bags."""
    if any(ctx.item_count(who, PLAYER, GOLDEN_CLAW) != 0 for who in ("host", "guest")):
        raise ctx.failure("Both players must start without a golden claw")
    started = not ctx.quest_running("", GOLDEN_CLAW_QUEST)
    if started:
        ctx.console_on("", "resetquest MS13")
        ctx.console_on("", "startquest MS13")
        ctx.wait_for("[host] MS13 runs", lambda: ctx.quest_running("", GOLDEN_CLAW_QUEST), 10)
        ctx.console_on("", "setstage MS13 60")

    def check(holder=None):
        copy = expect_claw_lines(ctx, holder)
        for who, player in (("host", PLAYER), ("guest", copy)):
            conditions = ctx.player_command("host", {"cmd": "info_conditions", "info": NO_CLAW_LINE,
                                                     "speaker": LUCAN, "player": player})["conditions"]
            # GetItemCount (47) in the line for someone without the claw runs on PlayerRef.
            counts = [row["true"] for row in conditions if row["function"] == 47]
            if counts != [who != holder]:
                raise ctx.failure(f"Unexpected no-claw check for {who} with holder {holder}: {conditions}")

    try:
        check()
        ctx.console_on("guest", f"player.additem {GOLDEN_CLAW:X} 1")
        check("guest")
        ctx.console_on("guest", f"player.removeitem {GOLDEN_CLAW:X} 1")
        check()
        ctx.console_on("host", f"player.additem {GOLDEN_CLAW:X} 1")
        check("host")
    finally:
        for who in ("host", "guest"):
            if ctx.item_count(who, PLAYER, GOLDEN_CLAW) == 1:
                ctx.console_on(who, f"player.removeitem {GOLDEN_CLAW:X} 1")
        if started:
            ctx.console_on("", "stopquest MS13")


def scenario_dialogue_options_are_the_partys(ctx):
    """Every menu shows the party's list, each player's own line for a topic (shared-dialogue.md, "Decided 2026-10-29"):
    the client holds Lucan's golden claw, the host does not. The client talks to Lucan and the host joins by talking
    to him: both menus list the same options in the same order, the claw topic twice: the line for a player holding the
    claw, named for the client, and his line for one without it, named for the host (2026-10-30, the user). The client
    presses its own: the host's game says the client's line, its script runs for the client (rule 2), and the claw
    leaves the client's bag."""
    started = not ctx.quest_running("", GOLDEN_CLAW_QUEST)
    copy = ctx.stage_host_npc(LUCAN)
    # His AI runs (a frozen speaker never finishes a line), restrained so his package does not walk him home.
    ctx.console_on("", f"{LUCAN:08X}.setrestrained 1")
    ctx.freeze("", LUCAN, False)
    try:
        if started:
            ctx.console_on("", "resetquest MS13")
            ctx.console_on("", "startquest MS13")
            ctx.wait_for("[host] MS13 runs", lambda: ctx.quest_running("", GOLDEN_CLAW_QUEST), 10)
        ctx.console_on("", "setstage MS13 60")
        ctx.console_on("client", f"player.additem {GOLDEN_CLAW:X} 1")
        expect_claw_lines(ctx, "guest")
        ctx.place_before("", LUCAN, 110)
        ctx.place_before("client", copy, 110)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[host] the player talks to Lucan in the background", lambda: ctx.in_conversation("", LUCAN), 10)
        ctx.activate_on("", LUCAN)
        ctx.wait_for("[host] joins: its menu opens on Lucan", lambda: ctx.talking_to("", LUCAN), 10)
        ctx.wait_for("[client] its menu offers Lucan's trouble", lambda: ctx.lists_topic("client", LUCAN_TROUBLE_TOPIC), 30)
        ctx.pick_with_keys("client", LUCAN_TROUBLE_TOPIC)
        ctx.wait_for("[client] its choices offer a claw line for a player holding it",
                 lambda: set(ctx.topic_infos("client", CLAW_TOPIC)) & set(CLAW_FOUND_LINES), 90)  # his answer is a long one
        ctx.client_shows_hosts_list("with both claw lines")
        found = next(i for i in ctx.topic_infos("client", CLAW_TOPIC) if i in CLAW_FOUND_LINES)
        if NO_CLAW_LINE not in ctx.topic_infos("", CLAW_TOPIC):
            raise ctx.failure(f"[host] its menu lacks Lucan's line for a player without the claw: {ctx.topic_infos('', CLAW_TOPIC)}")
        ctx.pick_with_keys("client", CLAW_TOPIC, found)
        ctx.wait_for("[host] Lucan says his answer to the client's claw", lambda: ctx.dialogue("").get("current_info") == found, 10)
        ctx.wait_for("[client] the claw leaves its bag", lambda: ctx.item_count("client", PLAYER, GOLDEN_CLAW) == 0, 20)
        if ctx.item_count("", PLAYER, GOLDEN_CLAW) != 0:
            raise ctx.failure("[host] its player was given the claw")
    finally:
        ctx.close_dialogues()
        ctx.console_on("", f"{LUCAN:08X}.setrestrained 0")
        ctx.release_host_npc(LUCAN)
        for name in ("", "client"):
            if ctx.item_count(name, 0x14, GOLDEN_CLAW):
                ctx.console_on(name, f"player.removeitem {GOLDEN_CLAW:X} 1")
        ctx.console_on("", "stopquest MS13")


def scenario_dialogue_quest_option_from_host(ctx):
    """A guest's menu lists what the host's quests offer, whatever its own quest state: the client's game stops
    Brenuin's coin quest (its own copy of it; a guest runs no quests and keeps what the save had), so its engine would
    offer no coin. The host's quest runs and its player carries gold: the client talks to Brenuin and its menu lists
    the coin, the host's list. The quest is started again on the client afterwards."""
    host_gold = ctx.item_count("", 0x14, GOLD)
    npc, _, copy = ctx.spawn_host_npc(BRENUIN, restrained=True)
    quest = 0
    try:
        ctx.console_on("", "set gamehour to gamehour + 5")
        if host_gold < 10:
            ctx.console_on("", f"player.additem f {10 - host_gold}")
        ctx.place_before("", npc, 800, 90)
        ctx.place_before("client", copy, 110)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[host] its list has the coin", lambda: ctx.lists_topic("", GIVE_COIN_TOPIC), 30)
        quest = next(o["quest"] for o in ctx.dialogue("")["options"] if o["topic"] == GIVE_COIN_TOPIC)
        ctx.close_dialogues()
        if not quest or not ctx.quest_running("", quest):
            raise ctx.failure(f"[host] the coin's quest {quest:X} does not run")
        ctx.console_on("client", f"stopquest {BEGGARS_QUEST}")
        ctx.wait_for(f"[client] its quest {quest:X} has stopped", lambda: not ctx.quest_running("client", quest), 5)

        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X} again", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[client] the menu shows its list", lambda: ctx.list_shown("client"), 30)
        ctx.client_shows_hosts_list("with the coin, its own quest stopped")
        ctx.hold()
    finally:
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)
        if quest and not ctx.quest_running("client", quest):
            ctx.console_on("client", f"startquest {BEGGARS_QUEST}")
        change = host_gold - ctx.item_count("", 0x14, GOLD)
        if change:
            ctx.console_on("", f"player.{'additem' if change > 0 else 'removeitem'} f {abs(change)}")

def said_line_waits(ctx):
    """A line with reset hours is not offered again until they pass, on every game: the client gives Brenuin a
    coin (its line comes back after 4 hours), leaves, and talks to him again: its menu no longer lists the coin,
    as the host's game, which said the line, does not."""
    gold = ctx.item_count("", 0x14, GOLD)
    npc, _, copy = ctx.spawn_host_npc(BRENUIN, restrained=True)
    try:
        ctx.console_on("", "set gamehour to gamehour + 5")
        ctx.console_on("", "player.additem f 10")
        ctx.place_before("", npc, 800, 90)
        ctx.place_before("client", copy, 110)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[client] its menu lists the coin", lambda: ctx.lists_topic("client", GIVE_COIN_TOPIC), 10)
        ctx.pick_with_keys("client", GIVE_COIN_TOPIC)
        ctx.wait_for(f"[host] {npc:08X} says his answer to the coin",
                 lambda: ctx.dialogue("").get("current_info") == GIVE_COIN_INFO, 10)
        ctx.close_dialogues()

        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X} again", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[client] the menu shows its list", lambda: ctx.list_shown("client"), 30)
        if ctx.lists_topic("client", GIVE_COIN_TOPIC):
            raise ctx.failure("[client] its menu offers the coin again within its reset hours")
        ctx.hold()
    finally:
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)
        for name in ("", "client"):
            ctx.console_on(name, f"player.dispel {GIFT_OF_CHARITY:X}")  # the coin's blessing on the giver
        change = gold - ctx.item_count("", 0x14, GOLD)
        if change:
            ctx.console_on("", f"player.{'additem' if change > 0 else 'removeitem'} f {abs(change)}")


def scenario_natives_reach_matches_ida(ctx):
    """The plugin's reading of which global natives act on this game's player (Papyrus/NativeReach, rule 2's natives
    on the player) matches IDA's over the game (scripts/re/papyrus_natives.py, docs/re/papyrus_natives.tsv): no
    native moves to the guest's game, or stays on the host, that IDA reads otherwise. Natives IDA does not list
    (SKSE's) are not compared."""
    expected = {}
    with open(ROOT / "docs/re/papyrus_natives.tsv") as table:
        header = table.readline().rstrip("\n").split("\t")
        for line in table:
            row = dict(zip(header, line.rstrip("\n").split("\t")))
            if row["self"] == "StaticFunctionTag" and row["function"] != "?":
                expected.setdefault(row["class"], {})[row["name"].lower()] = bool(row.get("reaches the player"))
    differ = []
    for klass, natives in sorted(expected.items()):
        read = {name.lower(): reaches for name, reaches in
                ctx.player_command("", {"cmd": "global_natives", "class": klass})["natives"].items()}
        for name, reaches in sorted(natives.items()):
            if name not in read:
                differ.append(f"{klass}.{name}: not in the VM")
            elif read[name] != reaches:
                differ.append(f"{klass}.{name}: the plugin reads {'the player' if read[name] else 'no player'}, IDA "
                              f"{'the player' if reaches else 'no player'}")
    if differ:
        raise ctx.failure(f"[host] {len(differ)} global natives read otherwise than IDA: " + "; ".join(differ))

def scenario_dialogue_picker_gets_speech_experience(ctx):
    """Only the picker gains Speech XP and one Persuasion from Ungrien's Black-Briar dialogue.
    The guest has 45 Speech and the host 30. FavorDialogueScript.Persuade sizes the XP from the
    picker's Speech on the host. Only the guest has both Bribes and Intimidations, so its two
    QueryStat results should lead to Game.AddAchievement(28) on the guest. Observe the VM call
    without assuming Steam grants an unlock. The host then persuades a fresh Ungrien."""
    speech = {name: ctx.skill(name, SPEECH_SKILL)[0] for name in ("", "client")}
    names = (*PERSUADE_ACHIEVEMENT_STATS, "Persuasions")
    stats = {name: {stat: ctx.misc_stat(name, stat) for stat in names} for name in ("", "client")}
    npc, _, copy = ctx.spawn_host_npc(UNGRIEN, restrained=True)

    def achievements(mark):
        return [line for line in ctx.log_trail("client", mark)[0]
                if "Guest VM completed Game.AddAchievement(28)" in line["text"]]

    def persuade(name, talk_to):
        other = "client" if name == "" else ""
        ctx.place_before(name, talk_to, 110)
        ctx.activate_on(name, talk_to)
        ctx.wait_for(f"[{name or 'host'}] the menu opens on {talk_to:08X}", lambda: ctx.talking_to(name, talk_to), 10)
        ctx.wait_for(f"[{name or 'host'}] its menu lists the Black-Briars", lambda: ctx.lists_topic(name, UNGRIEN_TOPIC), 30)
        ctx.pick_with_keys(name, UNGRIEN_TOPIC)
        ctx.wait_for(f"[{name or 'host'}] its menu lists the persuade", lambda: ctx.lists_topic(name, UNGRIEN_PERSUADE_TOPIC), 30)
        before = {player: ctx.skill(player, SPEECH_SKILL) for player in ("", "client")}
        counts = {player: ctx.misc_stat(player, "Persuasions") for player in before}
        ctx.pick_with_keys(name, UNGRIEN_PERSUADE_TOPIC)
        ctx.wait_for(f"[{name or 'host'}] its Speech gains the persuade's experience", lambda: ctx.skill(name, SPEECH_SKILL) > before[name], 30)
        ctx.wait_for(f"[{name or 'host'}] its Persuasions increases by one",
                     lambda: ctx.misc_stat(name, "Persuasions") == counts[name] + 1, 10)
        frame = ctx.game_frame("")
        def other_unchanged():
            if ctx.skill(other, SPEECH_SKILL) != before[other]:
                raise ctx.failure(f"[{other or 'host'}] its Speech gained the persuade of {name or 'the host'}: "
                                  f"{before[other]} -> {ctx.skill(other, SPEECH_SKILL)}")
            return ctx.game_frame("") > frame + 120
        ctx.wait_for(f"[{other or 'host'}] its Speech stays as it was", other_unchanged, 10)
        for player in before:
            actual = ctx.misc_stat(player, "Persuasions")
            if actual != counts[player] + (player == name):
                raise ctx.failure(f"[{player or 'host'}] wrong Persuasions after {name or 'host'} picked it, "
                                  f"{counts[player]} -> {actual}")
        ctx.close_dialogues()
    try:
        ctx.console_on("", "player.setav speechcraft 30")
        ctx.console_on("client", "player.setav speechcraft 45")
        for stat in PERSUADE_ACHIEVEMENT_STATS:
            ctx.set_misc_stat("", stat, 0)
            ctx.set_misc_stat("client", stat, max(stats["client"][stat], 1))
        character = ctx.client_on_host()
        ctx.wait_for(f"[host] the client's character {character:08X} carries the client's Speech",
                 lambda: ctx.actor_value("", character, SPEECH_SKILL) == ctx.skill("client", SPEECH_SKILL)[0], 10)
        ctx.place_before("", npc, 800, 90)
        _, since = ctx.log_trail("client")
        persuade("client", copy)
        ctx.wait_for("[client] the guest's stats satisfy the persuade and its VM finishes AddAchievement",
                     lambda: achievements(since), 10)
        if len(achievements(since)) != 1:
            raise ctx.failure("[client] the persuade ran AddAchievement more than once")
        ctx.remove_host_npc(npc)
        npc, _, copy = ctx.spawn_host_npc(UNGRIEN, restrained=True)
        ctx.place_before("client", copy, 800, 90)
        _, since = ctx.log_trail("client")
        persuade("", npc)
        if unexpected := achievements(since):
            raise ctx.failure(f"[client] the host's own persuade ran on the guest: {unexpected[0]}")
        ctx.hold()
    finally:
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)
        for name in ("", "client"):
            ctx.console_on(name, f"player.setav speechcraft {speech[name]:.0f}")
            for stat, value in stats[name].items():
                ctx.set_misc_stat(name, stat, value)

def scenario_dialogue_refused_start(ctx):
    """An NPC that is fighting talks to nobody: the client talks to its copy, which holds the fight (copy combat
    groups), and its own engine ignores the press as the host's does (TESNPC::Activate 24715 at 0x1403c08c9):
    no menu opens on either game. Once the fight is over, the host talks to that NPC itself: the client's menu
    stays closed, and the client can then join by talking to the copy as usual (dialogue.md, "Talking to a
    fighting NPC"). The host's refusal of an ask that reached it is HostAuthorityTests' (dialogue_tests.cpp)."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA)
    foe, _, _ = ctx.spawn_host_npc(BRENUIN)
    try:
        ctx.place_before("", npc, 300)
        ctx.place_before("client", copy, 110)
        ctx.console_on("", f"{foe:08X}.setav health 100000")
        ctx.console_on("", f"{npc:08X}.startcombat {foe:08X}")
        ctx.wait_for(f"[client] copy {copy:08X} holds the fight", lambda: ctx.ai_state("client", copy).get("in_combat"), 10)
        ctx.activate_on("client", copy)
        frame = ctx.game_frame("client")
        def nobody_talks():
            if ctx.dialogue("client").get("menu") or ctx.dialogue("").get("speaker"):
                raise ctx.failure("[client] a conversation opened with an NPC in combat")
            return ctx.game_frame("client") > frame + 60
        ctx.wait_for("[client] no conversation opens with the fighting NPC", nobody_talks, 10)
        ctx.console_on("", f"{npc:08X}.stopcombat")
        ctx.console_on("", f"{foe:08X}.stopcombat")
        # Her sheathe takes about a second; the copy reads 3 through it (actor-state.md, "A copy's sheathe").
        ctx.wait_for(f"[both] {npc:08X} sheathes after the fight", lambda: all(
            ctx.actor_state(g, a).get("state", {}).get("weapon_state") == WEAPON_SHEATHED for g, a in (("", npc), ("client", copy))), 10)
        ctx.remove_host_npc(foe)
        foe = None
        ctx.place_before("", npc, 110)
        ctx.activate_on("", npc)
        ctx.wait_for(f"[host] the player talks to {npc:08X}", lambda: ctx.talking_to("", npc), 10)
        frame = ctx.game_frame("client")
        def client_stays_out():
            if ctx.dialogue("client").get("menu"):
                raise ctx.failure("[client] its menu opened for the host's conversation: the refused ask was kept")
            return ctx.game_frame("client") > frame + 60
        ctx.wait_for("[client] its menu stays closed", client_stays_out, 10)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] talking to copy {copy:08X} joins: the menu opens", lambda: ctx.talking_to("client", copy), 10)
        ctx.hold()
    finally:
        ctx.close_dialogues()
        if foe:
            ctx.remove_host_npc(foe)
        ctx.remove_host_npc(npc)

def scenario_dialogue_npc_starts(ctx):
    """Lydia greets both players. A second forced greeting interrupts the host's journal and the guest's
    conversation with Hulda. After both players leave, Lydia can greet them again."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    other, _, other_copy = ctx.spawn_host_npc(HULDA, restrained=True)
    try:
        ctx.place_before("", npc, 110)
        ctx.place_before("client", copy, 110)
        if not ctx.force_greet("", npc):
            raise ctx.failure(f"[host] {npc:08X}'s force greet did not start")
        ctx.wait_for(f"[host] the menu opens on {npc:08X}", lambda: ctx.talking_to("", npc), 10)
        host_topics = ctx.wait_for("[host] the conversation lists options", lambda: ctx.topics_shown(""), 5)
        ctx.wait_for(f"[client] greeted too: the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[client] the menu shows the host's topics",
                 lambda: ctx.topics_shown("client")[:len(host_topics)] == host_topics, 10)
        ctx.close_dialogues()

        ctx.place_before("client", other_copy, 110)
        ctx.activate_on("client", other_copy)
        ctx.wait_for(f"[client] the menu opens on copy {other_copy:08X}", lambda: ctx.talking_to("client", other_copy), 10)
        ctx.wait_for(f"[host] the player talks to {other:08X} in the background", lambda: ctx.in_conversation("", other), 10)
        previous = ctx.dialogue("")["shared"]["id"]
        if not previous:
            raise ctx.failure("Hulda has no shared conversation")
        ctx.tap_key("", ESCAPE_KEY)
        ctx.wait_for("the host opens the journal", lambda: "Journal Menu" in ctx.menus(""), 5)
        if not ctx.force_greet("", npc):
            raise ctx.failure(f"[host] {npc:08X}'s second force greet was refused")

        def switched():
            if "Journal Menu" in ctx.menus(""):
                return False
            host, guest = ctx.dialogue(""), ctx.dialogue("client")
            for state, speaker in ((host, npc), (guest, copy)):
                if not state["menu"] or state["speaker"] != speaker or state["swf"]["state"] != 1:
                    return False
            current = host["shared"]
            return (current["forced"] and current["id"] not in (0, previous) and len(current["participants"]) == 2
                    and current == guest["shared"])

        ctx.wait_for("the journal closes and Lydia replaces Hulda on both games", switched, 15)
        ctx.client_shows_hosts_list("after the forced interruption")
        previous = ctx.dialogue("")["shared"]["id"]
        ctx.close_dialogues()
        if not ctx.force_greet("", npc):
            raise ctx.failure(f"[host] {npc:08X} could not greet the party again")
        ctx.wait_for("Lydia starts a fresh conversation on both games", switched, 15)
        ctx.client_shows_hosts_list("after the same NPC greets the party again")
        ctx.hold()
    finally:
        if "Journal Menu" in ctx.menus(""):
            ctx.tap_key("", TAB_KEY)
            ctx.wait_for("the journal closes", lambda: "Journal Menu" not in ctx.menus(""), 5)
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)
        ctx.remove_host_npc(other)


def scenario_dialogue_said_once_line(ctx):
    """A say-once line is not said again once said, on any game: the client asks Hulda about the College (one of
    her two say-once lines), leaves and talks to her again: its menu, as the host's (joined by talking), offers
    the topic with her other line, not the one said. Both lines are marked unsaid on both games before and
    after (they stay said in a game otherwise). Then a reset-hours line (said_line_waits)."""
    def unsay():
        for name in ("", "client"):
            for line in HULDA_COLLEGE_LINES:
                ctx.info_said(name, line, False)
    npc, _, copy = ctx.spawn_host_npc(HULDA, restrained=True)
    try:
        unsay()
        ctx.place_before("", npc, 800, 90)
        ctx.place_before("client", copy, 110)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[client] its menu offers the College", lambda: ctx.lists_topic("client", HULDA_COLLEGE_TOPIC), 10)
        ctx.pick_with_keys("client", HULDA_COLLEGE_TOPIC)
        said = ctx.wait_for(f"[host] {npc:08X} says a College line",
                        lambda: (info := ctx.dialogue("").get("current_info")) in HULDA_COLLEGE_LINES and info, 10)
        ctx.wait_for("the host marks the chosen College line as said", lambda: ctx.info_said("host", said), 10)
        responses = [ctx.player_command(who, {"cmd": "info_responses", "info": said}) for who in ("host", "guest")]
        host, guest = responses
        if (not host["data_info"] or host["data_info"] != guest["data_info"]
                or not any(host["texts"]) or host["texts"] != guest["texts"]):
            raise ctx.failure(f"Different or missing responses for Hulda's line {said:X}: {responses}")
        ctx.close_dialogues()

        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X} again", lambda: ctx.talking_to("client", copy), 10)
        ctx.place_before("", npc, 110)
        ctx.activate_on("", npc)
        ctx.wait_for(f"[host] talking to {npc:08X} joins: the menu opens", lambda: ctx.talking_to("", npc), 10)
        for name in ("", "client"):
            ctx.wait_for(f"[{name or 'host'}] the menu shows its list", lambda name=name: ctx.list_shown(name), 30)
        lines = {name or "host": ctx.info_shown(name, HULDA_COLLEGE_TOPIC) for name in ("", "client")}
        if lines["host"] not in set(HULDA_COLLEGE_LINES) - {said} or lines["host"] != lines["client"]:
            raise ctx.failure(f"after line {said:X} was said, the College lines offered are {lines}: the said one "
                              f"again, or not the host's")
    finally:
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)
        unsay()
    said_line_waits(ctx)

def scenario_dialogue_question_answered_by_who_can(ctx):
    """A question only another player can answer is that player's to answer (shared-dialogue.md, "Decided
    2026-10-29"): Onmund's "Why aren't there many Nords at the College?" has one answer, for a player who is not a
    Nord; the host is a Nord, the client a Breton for the scenario. The client asks it, the host joined by talking:
    both menus list the client's answer, named for it. The host presses it: nothing is said, and only the host's chat
    says "I'm sorry <name>, you don't know how to say that." The client presses it: the host's game says the client's
    line and the conversation goes on. His greetings, said once in a game, are marked unsaid before and after."""
    def unsay():
        for name in ("", "client"):
            for line in ONMUND_GREETINGS:
                ctx.info_said(name, line, False)
    sorry = lambda instance: [l["text"] for l in ctx.chat(instance).get("lines", [])
                              if l.get("system") and l["text"].startswith("I'm sorry ")]
    npc, _, copy = ctx.spawn_host_npc(ONMUND, restrained=True)
    try:
        unsay()
        ctx.console_on("client", "player.setrace BretonRace")
        ctx.place_before("", npc, 110, 90)
        ctx.place_before("client", copy, 110, 270)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[client] his greeting is over: the menu shows his question's answers",
                 lambda: ctx.list_shown("client") and ctx.lists_topic("client", ONMUND_FEW_NORDS), 30)
        ctx.activate_on("", npc)
        ctx.wait_for(f"[host] talking to {npc:08X} joins: the menu opens", lambda: ctx.talking_to("", npc), 10)
        ctx.pick_with_keys("client", ONMUND_FEW_NORDS)
        for name in ("client", ""):
            ctx.wait_for(f"[{name or 'host'}] its menu lists the client's answer, not being a Nord",
                     lambda name=name: ctx.lists_topic(name, ONMUND_NOT_A_NORD), 60)
        answer = ctx.topic_info("client", ONMUND_NOT_A_NORD)
        text = next(t for topic, _, t in ctx.options_shown("") if topic == ONMUND_NOT_A_NORD)
        if not text.endswith("]"):
            raise ctx.failure(f"[host] the client's answer is not named for it: {text!r}")
        before = len(sorry(""))
        ctx.pick_with_keys("", ONMUND_NOT_A_NORD)
        ctx.wait_for("[host] its chat says its player does not know how to say it", lambda: len(sorry("")) > before, 5)
        if not sorry("")[-1].endswith(", you don't know how to say that."):
            raise ctx.failure(f"[host] its chat line reads {sorry('')[-1]!r}")
        if sorry("client"):
            raise ctx.failure("[client] its chat shows the host's refusal")
        if ctx.dialogue("").get("current_info") == answer:
            raise ctx.failure("[host] its game said the client's answer for the host's press")
        ctx.wait_for("[host] the refused pick restores its own list, the guest not answering yet",
                     lambda: ctx.menu_takes_pick(""), 5)
        ctx.pick_with_keys("client", ONMUND_NOT_A_NORD)
        ctx.wait_for("[host] Onmund answers the client's line", lambda: ctx.dialogue("").get("current_info") == answer, 10)
        if not ctx.dialogue("").get("speaker"):
            raise ctx.failure("[host] the conversation ended")
        ctx.hold()
    finally:
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)
        unsay()
        ctx.console_on("client", "player.setrace NordRace")
        ctx.wait_for("[host] shows the client a Nord again", lambda: ctx.player_race_on_host("client") == NORD_RACE, 30)

def scenario_dialogue_picker_trains(ctx):
    """A trainer's menu opens on the game of whoever picked its line: the client talks to Amren's copy and picks
    training. The host's game says the line and runs its script for the client (party-model.md, rule 2), whose
    Game.ShowTrainingMenu runs on the client's game, with the copy, over its dialogue menu as in single player; the
    host's game opens nothing. The client trains once: its One-handed goes up, the host's stays as it was, and only the
    guest's gold goes down, once (the menu pays through PayGoldToContainer 37511 -> 16117 -> InventoryChanges::RemoveItem
    16059; a spend is its spender's, inventory-changes.md "Gold"). Leaving the training menu, the client is back in the conversation, as in
    single player."""
    gold = ctx.party_gold()
    start_golds = ctx.player_golds()
    trained = {name: (ctx.skill(name, ONE_HANDED_SKILL)[0], ctx.trainings(name)) for name in ("", "client")}
    npc, _, copy = ctx.spawn_host_npc(AMREN, restrained=True)
    try:
        ctx.set_party_gold(gold + 2000)
        ctx.place_before("", npc, 800, 90)
        ctx.place_before("client", copy, 110)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for(f"[host] the player talks to {npc:08X} in the background", lambda: ctx.in_conversation("", npc), 10)
        ctx.wait_for(f"[host] {npc:08X}'s greeting is over", lambda: ctx.line_over("", npc), 30)
        ctx.wait_for("[client] its menu lists training", lambda: ctx.lists_topic("client", TRAINING_TOPIC), 5)
        before = {name: ctx.skill(name, ONE_HANDED_SKILL) for name in ("", "client")}
        party = ctx.party_gold()
        ctx.pick_with_keys("client", TRAINING_TOPIC)
        ctx.wait_for(f"[host] {npc:08X} says the training line", lambda: ctx.line_playing("", npc), 10)
        ctx.wait_for("[client] the training menu opens", lambda: TRAINING_MENU in ctx.menus("client"), 30)
        frame = ctx.game_frame("")
        def host_has_none():
            if TRAINING_MENU in ctx.menus(""):
                raise ctx.failure("[host] the training menu opened on the host's game")
            return ctx.game_frame("") > frame + 60
        ctx.wait_for("[host] no training menu", host_has_none, 10)
        ctx.tap_key("client", ACTIVATE_KEY)
        ctx.wait_for("[client] its One-handed goes up a level",
                 lambda: ctx.skill("client", ONE_HANDED_SKILL)[0] == before["client"][0] + 1, 10)
        if ctx.skill("", ONE_HANDED_SKILL) != before[""]:
            raise ctx.failure(f"[host] its One-handed changed: {before['']} -> {ctx.skill('', ONE_HANDED_SKILL)}")
        left = ctx.item_count("client", 0x14, GOLD)
        if left >= party:
            raise ctx.failure(f"[client] training cost nothing: {party} gold before, {left} after")
        ctx.wait_golds(f"the guest carries its {left} left, the host its {party}", {"client": left, "": party}, 5)
        ctx.tap_key("client", TAB_KEY)
        ctx.wait_for("[client] the training menu closes", lambda: TRAINING_MENU not in ctx.menus("client"), 10)
        if not ctx.talking_to("client", copy):
            raise ctx.failure("[client] left the conversation with the training menu")
        ctx.wait_for('the returned dialogue accepts another training choice', lambda: ctx.menu_takes_pick('client'), 15)
        trained_once = ctx.skill('client', ONE_HANDED_SKILL)
        ctx.pick_with_keys('client', TRAINING_TOPIC)
        ctx.wait_for('training can reopen from the returned dialogue', lambda: TRAINING_MENU in ctx.menus('client'), 30)
        ctx.tap_key('client', TAB_KEY)
        ctx.wait_for('the second training menu closes without a purchase', lambda: TRAINING_MENU not in ctx.menus('client'), 10)
        ctx.wait_for('dialogue is usable after the second training return', lambda: ctx.menu_takes_pick('client'), 15)
        if ctx.skill('client', ONE_HANDED_SKILL) != trained_once:
            raise ctx.failure('opening training again trained the player without a purchase')
        ctx.wait_golds('opening training again charges nobody', {"client": left, "": party})
        ctx.leave_dialogue('client')
        ctx.wait_for('the guest can exit after returning from training', lambda:
                     not ctx.dialogue('')['speaker'] and ctx.takes_input('client'), 10)
        ctx.hold()
    finally:
        if TRAINING_MENU in ctx.menus("client"):
            ctx.tap_key("client", TAB_KEY)
            ctx.wait_for("[client] the training menu closes", lambda: TRAINING_MENU not in ctx.menus("client"), 10)
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)
        ctx.set_golds(start_golds, wait=False)
        for name in ("", "client"):
            level, count = trained[name]
            if ctx.skill(name, ONE_HANDED_SKILL)[0] != level:
                ctx.console_on(name, f"player.setav onehanded {level:.0f}")
            ctx.trainings(name, count)

def scenario_dialogue_pick_reaches_host(ctx):
    """The client talks to its copy (the host's game runs it in the background, the host 800 units off) and picks
    an option with its keys: the client's menu does not say it, the host's game does (her line on the host's NPC,
    voiced on the client's copy), and both games follow it: a goodbye ends the conversation for both, any other
    line leads both to the same next list."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    try:
        ctx.place_before("", npc, 800, 90)
        ctx.place_before("client", copy, 110)
        ctx.activate_on("client", copy)
        ctx.wait_for(f"[host] the player talks to {npc:08X} in the background", lambda: ctx.in_conversation("", npc), 10)
        ctx.wait_for(f"[client] the menu opens on copy {copy:08X}", lambda: ctx.talking_to("client", copy), 10)
        ctx.wait_for("[client] the menu lists options",
                     lambda: ctx.talking_to("client", copy) and ctx.dialogue("client").get("options"), 10)
        # Press as the host's greeting ends, not waiting for the copy's voice to end: the menu's guard is enough.
        ctx.wait_for("[host] its NPC's greeting is over", lambda: ctx.line_over("", npc), 30)
        ctx.wait_for("[client] the menu takes a pick", lambda: ctx.menu_takes_pick("client"), 10,
                     explain=lambda: ctx.pick_state("client"))
        selection = ctx.dialogue('client')
        before_swf = selection.get('swf') or {}
        index = before_swf.get('cursor_index', -1)
        if not 0 <= index < len(selection.get('options') or []):
            raise ctx.failure(f'the ready dialogue menu has no selected option: {selection}')
        picked = selection['options'][index]
        log(f"[client] picks {picked['text']!r} (its menu's SWF: {before_swf})")
        ctx.tap_key("client", ACTIVATE_KEY)
        def accepted():
            turn = selection["shared"]
            visitor = turn["target"]
            return (visitor > 1 and turn["participants"] == [visitor]
                    and says_guest_line(ctx.dialogue(""), turn, npc, visitor, picked["info"]))

        ctx.wait_for("the host accepts the selected topic and INFO", accepted, 10,
                     explain=lambda: f"selected {selection}, host {ctx.dialogue('')}, guest {ctx.dialogue('client')}")
        ctx.wait_for(f"[host] {npc:08X} says the picked line", lambda: ctx.line_playing("", npc), 10)
        ctx.wait_for(f"[client] copy {copy:08X} voices it", lambda: ctx.line_playing("client", copy), 5)
        def followed():
            host, client = ctx.dialogue(""), ctx.dialogue("client")
            if not host.get("speaker"):
                return not host.get('menu') and not client.get('menu') and not client.get('speaker')
            def ready(state):
                swf = state.get('swf') or {}
                return swf.get('state') == 1 and swf.get('allow_progress') == 1
            return (client.get('menu') and ready(client) and (not host.get('menu') or ready(host))
                    and bool(host.get('options')) and client.get('options') == host.get('options'))
        ctx.wait_for("[both] the conversation follows the pick (ended for both, or the same next list)", followed, 30)
        ctx.hold()
    finally:
        ctx.close_dialogues()
        ctx.remove_host_npc(npc)

