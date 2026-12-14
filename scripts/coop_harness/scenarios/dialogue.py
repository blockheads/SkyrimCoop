"""Scenarios dialogue for the co-op harness."""
from contextlib import contextmanager
import math
import time

from . import visit_exit
from .dialogue_witness import guest_recruits, says_guest_line as says_guest_line
from ..actions import dialogue as talk
from ..actions.inventory import count_now, open_menus, purses
from ..actions.physics import place_before
from ..checks import Missing, dialogue as rules, inventory
from ..checks.dialogue import expect, field
from ..evidence import check, sample, until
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
from ..errors import Inconclusive, cleanup
from ..objects import AnimTrace
from ..utilities import log

PLAYER = 0x14

LUCAN_SHOP = 0x7F6BB  # "What have you got for sale?"
CLIP_TOPICS = 6  # topics asked before Lucan is taken to have no gesture to give
CLIP_DELAY = rules.CLIP_DELAY
BLENDED_CLIPS = rules.BLENDED_CLIPS
is_clip_action = rules.is_clip_action
COUNTER_ARMS = "AnimObjectCounterRightToArm"  # a shopkeeper at a counter crossing their arms: no action starts it
COUNTER_CROSSED = "AnimObjectCounterIdleArmsLoopRight"


def scenario_copy_ends_voice_line(ctx):
    """Both Lydia voices start, show the same subtitle and actually finish."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)

    def package():
        guest = ctx.actor_on("client", copy)
        return dict(package_type=guest.get("mod", {}).get("package_type"),
                    copy=guest.get("ai_state", {}).get("package"), owner=ctx.ai_state("", npc).get("package"))

    def subtitle(game, actor):
        return ctx.actor_on(game, actor).get("mod", {}).get("subtitle")

    try:
        until(ctx, "copy holds the owner or do-nothing package", package, lambda r: rules.package(r, DO_NOTHING_PACKAGE), 5)
        place_before(ctx, "", npc, 100)
        ctx.activate_on("", npc)
        talk.wait_voice(ctx, "", npc, playing=True, seconds=10)
        talk.wait_voice(ctx, "client", copy, playing=True, seconds=5)
        text = until(ctx, "host subtitle appears", lambda: subtitle("", npc),
                     lambda value: [] if value else ["empty host subtitle"], 5)
        until(ctx, "guest shows the same subtitle", lambda: subtitle("client", copy),
              lambda value: expect("subtitle", value, text), 5)
        talk.wait_voice(ctx, "", npc, playing=False, seconds=30)
        talk.wait_voice(ctx, "client", copy, playing=False, seconds=5)
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
    ctx.hold()


def scenario_copy_answers_its_ai_procedure(ctx):
    # hand-written: GetCurrentAIProcedure 21521 needs a console query on each copy.
    for game in ("client", ""):
        copy = until(ctx, f"[{game or 'host'}] the other player is here", lambda: ctx.other_player(ctx.actors_on(game)),
                     lambda form: [] if form else ["no player copy"], 10, setup=True)
        check(ctx, f"copy {copy:08X} answers GetCurrentAIProcedure",
              ctx.console_on(game, f"{copy:08X}.GetCurrentAIProcedure"), rules.procedure)


def scenario_released_copy_takes_up_its_ai(ctx):
    # hand-written: placing a copy on the do-nothing package needs a harness control.
    ctx.both_go("Lucan's shop", f"player.moveto {LUCAN:X}")
    until(ctx, "Lucan is a guest copy", lambda: ctx.actor_on("client", LUCAN).get("role"),
          lambda role: expect("role", role, "copy"), 30, setup=True)

    def package_type():
        return ctx.actor_on("client", LUCAN).get("mod", {}).get("package_type")

    ctx.player_command("client", {"cmd": "copy_do_nothing", "actor": LUCAN})
    until(ctx, "Lucan holds the do-nothing package", package_type,
          lambda value: expect("package type", value, DO_NOTHING_PACKAGE), 10, setup=True)
    ctx.disconnect_client()
    try:
        until(ctx, "released Lucan chooses his own package", package_type,
              lambda value: rules.picked_package(value, DO_NOTHING_PACKAGE), 10)
    finally:
        with cleanup(ctx):
            ctx.joins_with_world("joins again, as a player does")
            ctx.both_go("the blank cell", "coc QASmoke")


def scenario_copy_unloads_with_stored_package(ctx):
    # hand-written: store an interrupted package with its data before saving the alias-held NPC.
    ctx.both_go("Riverwood", "coc Riverwood")
    copy = store_package(ctx)
    ctx.player_command("client", {"cmd": "copy_do_nothing", "actor": copy})
    ctx.player_command("client", {"cmd": "promote_reference", "ref": copy, "owner": PLAYER})
    extras = until(ctx, f"guest copy {copy:X} is held",
                   lambda: ctx.actor_on("client", copy).get("mod", {}).get("runtime"),
                   lambda r: expect("persistent", r.get("persistent"), True), 5)
    check(ctx, "the stored package and its data survived", extras, rules.stored_pair)
    saved = ctx.game("client").rpc({"cmd": "form_save", "form": copy})
    check(ctx, f"save changes to {copy:X}", saved, lambda r: expect("saved", r.get("ok"), True))
    ctx.both_go("the blank cell", "coc QASmoke")
    ctx.console_on("client", "pcb")
    held = until(ctx, f"guest holds {copy:X} with its cell unloaded",
                 lambda: ctx.actor_place("client", copy), rules.held, 10)
    ctx.player_command("client", {"cmd": "demote_reference", "ref": copy, "owner": PLAYER})
    check(ctx, f"the session still holds {copy:X} after the alias clears", ctx.actor_place("client", copy),
          lambda r: rules.held(r, held))


def store_package(ctx):
    def candidates():
        world = (ctx.game("client").read_status(live=True) or {}).get("world")
        if world is not None:
            return [int(k) for k, a in world.items() if a.get("role") == "copy" and int(k) < 0xFF000000
                    and a.get("mod", {}).get("runtime", {}).get("persistent") is False]

    npcs = until(ctx, "a nonpersistent NPC copy", candidates,
                 lambda refs: [] if refs else ["no eligible actor"], 30, setup=True)
    # Each candidate gets one request. Only some packages store data (flag 0x800).
    for npc in npcs:
        result = ctx.game("client").rpc({"cmd": "store_package_in_extra", "actor": npc})
        if not result:
            raise Inconclusive(f"no response while storing the package for {npc:X}")
        if result.get("ok"):
            return npc
    raise Inconclusive(f"no package stored with its data for {npcs}")


def scenario_npc_clips_match(ctx):
    """Watch every NPC in the shop while Lucan gestures in conversation."""
    started = not ctx.quest_running("", GOLDEN_CLAW_QUEST)
    ctx.both_go("Lucan's shop", f"player.moveto {LUCAN:X}")
    try:
        if started:
            talk.start_claw(ctx, GOLDEN_CLAW_QUEST)
        names, copies = shop_actors(ctx)
        lucan = names[LUCAN]
        copy = next(form for form, name in copies.items() if name == lucan)
        with AnimTrace(ctx, "npc-clips", {"": names, "client": copies}) as trace:
            approach_lucan(ctx, trace, lucan, copy)
            talking = time.time()
            idle = ask_for_gesture(ctx, trace, lucan, talking)
            taken = watch_copy_gesture(ctx, trace, lucan, talking, idle)
            through = watch_through(ctx, trace, taken["time"])
        require_clips_match(ctx, trace, through=through)
    finally:
        with cleanup(ctx):
            talk.wait_voice(ctx, "", LUCAN, playing=False, seconds=60)
        with cleanup(ctx):
            ctx.close_dialogues()
        with cleanup(ctx):
            ctx.console_on("", "stopquest MS13")
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def shop_actors(ctx):
    def owners():
        actors = ctx.local_player("").get("local_actors")
        if actors is not None:
            return {int(form): actor["session_id"] for form, actor in actors.items() if actor.get("session_id", -1) >= 0}

    actors = until(ctx, "Lucan is present in his shop", owners,
                   lambda rows: [] if LUCAN in rows else ["Lucan absent"], 30, setup=True)
    names = {form: f"{form:X}" for form in actors}
    copies = {ctx.copy_of("client", sid): names[form] for form, sid in actors.items()}
    log(f"watching {sorted(names.values())}")
    return names, copies


def heading_problems(angle):
    rules.number(angle, "Lucan's heading")
    return []


def approach_lucan(ctx, trace, lucan, copy):
    def yaw():
        trace.take()
        return next((e.get("yaw") for e in reversed(trace.entries)
                     if e["game"] == "" and e["who"] == lucan and e["kind"] == "pos"), None)

    heading = until(ctx, "Lucan's heading", yaw, heading_problems, 10, setup=True)
    behind = (math.degrees(heading) + 180) % 360
    place_before(ctx, "", LUCAN, 110, bearing=behind)
    place_before(ctx, "client", copy, 200, bearing=(behind + 180) % 360)
    # At his counter he doesn't gesture. Moving him in place makes him stand up.
    sits = lambda: ctx.sit_state("", LUCAN)
    pose = until(ctx, "Lucan stands or sits", sits,
                 lambda value: [] if value in (0, 3) else [f"sit state {value}"], 30, setup=True)
    if pose == 3:
        ctx.console_on("", f"{LUCAN:X}.moveto {LUCAN:X}")
        until(ctx, "Lucan stands", sits, lambda value: expect("sit state", value, 0), 10, setup=True)

    def opening():
        actor = ctx.actor_state("", LUCAN)
        return dict(sit=actor.get("state", {}).get("sit_sleep"), ai=actor.get("ai_state"), dialogue=ctx.dialogue(""))

    ctx.activate_on("", LUCAN)
    until(ctx, "the host opens dialogue with Lucan", opening, lambda r: rules.talking(r["dialogue"], LUCAN), 15)


def ask_for_gesture(ctx, trace, lucan, talking):
    def owner_idle():
        # Include the frame following the end of the voice, when the gesture can start.
        asked = time.time()
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            trace.take()
            if any(e["game"] == "" and e["time"] >= asked for e in reversed(trace.entries)):
                break
        return rules.kept_idle(trace.entries, lucan, talking, asked)

    for _ in range(CLIP_TOPICS):
        if owner_idle():
            break
        if not ctx.talking_to("", LUCAN):
            ctx.activate_on("", LUCAN)
            talk.wait_open(ctx, "", LUCAN, 15)
        state = until(ctx, "Lucan takes a pick or closes", lambda: ctx.dialogue(""),
                      lambda row: rules.talking_or_closed(row, LUCAN), 30)
        if rules.talking(state, LUCAN):
            continue
        shown = [o["topic"] for o in rules.options(state)]
        asks = [topic for topic in shown if topic != LUCAN_SHOP]
        if not shown:
            talk.wait_voice(ctx, "", LUCAN, playing=False, seconds=60)
            ctx.close_dialogues()
            continue
        if not asks:
            break
        ctx.pick_with_keys("", asks[0])
        until(ctx, "Lucan answers or closes", lambda: dict(voice=ctx.voice("", LUCAN), dialogue=ctx.dialogue("")),
              lambda r: rules.answer_or_closed(r, LUCAN), 15)
        talk.wait_voice(ctx, "", LUCAN, playing=False, seconds=60)
    return until(ctx, "Lucan performs an idle in conversation", owner_idle,
                 lambda row: [] if row else ["no idle"], 5, setup=True)


def watch_copy_gesture(ctx, trace, lucan, talking, idle):
    def copy_idle():
        trace.take()
        actions = [e for e in trace.entries if e["game"] == "client" and e["who"] == lucan and is_clip_action(e, talking)]
        return next((e for e in actions if e["idle"] == idle["idle"]), {})

    taken = until(ctx, f"Lucan's copy takes {idle['event']}", copy_idle,
                  lambda r: [] if r else [f"no matching idle {idle['idle']}"], 10)

    def copy_clips_after():
        trace.take()
        return any(e["game"] == "client" and e["who"] == lucan and e["kind"] == "clips" and e["time"] >= taken["time"]
                   for e in trace.entries)

    until(ctx, "the copy's clips change with the idle", copy_clips_after,
          lambda value: expect("clip change", value, True), 10)
    return taken


def counter_pair(host, guest, after=None):
    return rules.counter_pair(host, guest, LUCAN, after)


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
    check(ctx, "Lucan's owner graph advanced during the visit", before or {}, lambda r: rules.graph_progress(r, owner))
    command, _ = visit_exit.selection(visit["port"], None, (identity, guest))
    joined = ctx.start_session(command, _game=ctx.guest)
    check(ctx, "the guest rejoined the same host world", joined, lambda r: rules.same_world(r, visit))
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
                return next((e.get("yaw") for e in reversed(trace.entries) if e["game"] == "" and e["kind"] == "pos"), None)

            yaw = until(ctx, "Lucan's current heading", facing, heading_problems, 10, setup=True)
            heading = math.degrees(yaw) % 360
            place_before(ctx, "", LUCAN, 170, bearing=heading)
            place_before(ctx, "client", copy, 170, bearing=heading)
            # Sample real post-load inputs as well as watching the visible clip transitions.
            ctx.expect(LUCAN, "stream", seconds=5)

            def crossings(game, needed, seconds):
                def read():
                    trace.take()
                    if not any(e["kind"] == "clips" and e["game"] == game for e in trace.entries):
                        raise Missing("no clip readings")
                    return [at for at, clip in clip_starts(trace, game, "Lucan") if clip == COUNTER_ARMS]

                return until(ctx, f"[{game or 'host'}] Lucan crosses his arms {needed} time(s)", read,
                             lambda times: [] if len(times) >= needed else [f"only {len(times)} crossings"], seconds)

            crossings("", 1, 90)
            starts = crossings("", 2, 90)
            crossings("client", 2, CLIP_DELAY * 3)
            through = watch_through(ctx, trace, starts[1])
        require_clips_match(ctx, trace, starts[0], through)
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def watch_through(ctx, trace, moment):
    """Keeps the trace on until both games have been watched a clip's delay past that moment. Returns that time."""
    through = moment + CLIP_DELAY + 0.1
    def watched():
        trace.take()
        return watched_until(trace)
    until(ctx, "both traces cover a clip's delay", watched,
          lambda end: [] if end >= through else [f"trace short by {through - end:.3f}s"], CLIP_DELAY * 5, setup=True)
    return through


def watched_until(trace):
    """The last moment both games' traces cover, by anything they recorded (a place each frame), clips or not."""
    ends = [max((e["time"] for e in trace.entries if e["game"] == game), default=0.0) for game in ("", "client")]
    return min(ends)


def require_clips_match(ctx, trace, since=0.0, through=None):
    """Link the original trace and retain every discrepancy, including missing files."""
    end = watched_until(trace)
    row = dict(since=since, through=through, end=end, trace=str(trace.dir / "trace.json"))
    gaps = rules.clip_coverage(trace.entries, trace.actors)
    if through is not None and end < through:
        gaps.append(f"trace stops {through - end:.1f}s short of the last clip comparison")
    problems = []
    try:
        problems += [f"missing clip file {clip}" for clip in skipped_clips(trace)]
        different, blended = clip_mismatches(trace, since=since)
        row["blended"] = blended
        problems += different
    except Missing as error:
        gaps.append(str(error))
    sample(ctx, "clip coverage", row, problems, gaps=gaps)
    if problems:
        raise ctx.failure(" | ".join(problems))
    if gaps:
        raise Inconclusive(" | ".join(gaps))
    log(f"every clip started on both games, excluding {blended} blended starts")


def clip_starts(trace, game, who):
    return rules.clip_starts(trace.entries, game, who)


def clip_mismatches(trace, delay=CLIP_DELAY, since=0.0):
    return rules.clip_mismatches(trace.entries, delay, since)


def skipped_clips(trace):
    return rules.skipped_clips(trace.entries)


def close_speaker(ctx, npc):
    with cleanup(ctx):
        ctx.close_dialogues()
    with cleanup(ctx):
        ctx.remove_host_npc(npc)


@contextmanager
def speaker(ctx, base):
    npc, _, copy = ctx.spawn_host_npc(base, restrained=True)
    try:
        yield npc, copy
    finally:
        close_speaker(ctx, npc)


def scenario_dialogue_pick_reaches_host(ctx):
    """Press E at the guest's first ready list. Follow that exact INFO through both voices."""
    with speaker(ctx, LYDIA) as (npc, copy):
        place_before(ctx, "", npc, 800, bearing=90)
        place_before(ctx, "client", copy, 110)
        ctx.activate_on("client", copy)
        talk.background(ctx, npc)
        talk.wait_open(ctx, "client", copy)
        talk.wait_open(ctx, "client", copy, listed=True)
        talk.wait_voice(ctx, "", npc, playing=False, seconds=30)
        selection = talk.ready(ctx, "client")
        check(ctx, "the ready guest list has a selection", selection, rules.selection)
        picked = selection["options"][rules.cursor(selection)]
        log(f"[guest] picks {picked['text']!r} (movie {selection['swf']})")
        ctx.tap_key("client", ACTIVATE_KEY)
        turn = check(ctx, "the guest alone owns this turn", selection.get("shared"), rules.guest_turn)
        talk.guest_answer(ctx, turn, npc, turn["target"], picked["info"])
        talk.wait_voice(ctx, "", npc, playing=True, seconds=10)
        talk.wait_voice(ctx, "client", copy, playing=True, seconds=5)
        until(ctx, "both finish or show the same next list", lambda: talk.pair(ctx),
              lambda rows: rules.followed(rows, npc, copy), 30)
        ctx.hold()


def scenario_dialogue_nobody_moves(ctx):
    """The guest talks from beside Lydia while the host stays 1500 units away."""
    with speaker(ctx, LYDIA) as (npc, copy):
        place_before(ctx, "client", copy, 110, bearing=270)
        guest = ctx.player_copy("")
        until(ctx, "the guest copy follows the guest to Lydia",
              lambda: dict(position=ctx.actor_state("", guest).get("placement", {}).get("position"),
                           guest=ctx.my_position("client")),
              lambda r: rules.walk(r, r["guest"], 50, returning=True), 10, setup=True)
        place_before(ctx, "", npc, 1500, bearing=90)
        spots = {who: ctx.my_position(who) for who in ("host", "guest")}
        ctx.activate_on("client", copy)
        talk.background(ctx, npc)
        talk.wait_open(ctx, "client", copy)
        talk.wait_open(ctx, "client", copy, listed=True)
        check(ctx, "neither player moved for dialogue",
              {who: dict(before=spot, after=ctx.my_position(who)) for who, spot in spots.items()}, rules.stayed)
        ctx.hold()
        ctx.tap_key("client", TAB_KEY)
        until(ctx, "the guest menu closes", lambda: ctx.dialogue("client"), rules.menu_closed, 10)
        until(ctx, "the host stops talking to Lydia", lambda: ctx.dialogue(""),
              lambda r: ["still talking to Lydia"] if field(r, "speaker") == npc else [], 10)


def hud_line(ctx, game, speaker):
    until(ctx, f"[{game or 'host'}] the HUD shows {speaker:08X}'s line",
          lambda: (ctx.game(game).read_status(live=True) or {}).get("subtitle_on_screen"),
          lambda value: expect("subtitle speaker", value, speaker), 10)


def scenario_dialogue_join_by_talking(ctx):
    """Approaching from 2000 units away only joins the conversation after activation."""
    with speaker(ctx, LYDIA) as (npc, copy):
        place_before(ctx, "client", copy, 2000, bearing=90)
        place_before(ctx, "", npc, 110)
        talk.activate(ctx, "", npc)
        hud_line(ctx, "client", copy)
        place_before(ctx, "client", copy, 110, bearing=90)
        check(ctx, "approach alone keeps the guest out", ctx.dialogue("client"), rules.menu_closed)
        talk.activate(ctx, "client", copy)
        talk.wait_open(ctx, "client", copy, listed=True)
        check(ctx, "joining preserves the host conversation", ctx.dialogue(""), lambda r: rules.talking(r, npc))
        ctx.hold()


def scenario_dialogue_host_in_background(ctx, *, _game=None):
    """The host walks away, returns and joins. On a second visit the guest recruits Lydia."""
    with speaker(ctx, LYDIA) as (npc, copy):
        place_before(ctx, "", npc, 800, bearing=90)
        place_before(ctx, "client", copy, 110)
        ctx.activate_on("client", copy)
        talk.background(ctx, npc)
        talk.wait_open(ctx, "client", copy)
        host = until(ctx, "the host lists options", lambda: ctx.dialogue(""),
                     lambda r: [] if rules.options(r) else ["no host options"], 10)
        check(ctx, "host menu stays closed at 800 units", host, rules.menu_closed)
        hud_line(ctx, "", npc)
        walk_in_background(ctx, npc, copy)
        check(ctx, "approach alone keeps the host out", ctx.dialogue(""), rules.menu_closed)
        talk.activate(ctx, "", npc)
        talk.wait_open(ctx, "", npc, listed=True)
        ctx.hold()
        ctx.close_dialogues()

        place_before(ctx, "", npc, 800, bearing=90)
        ctx.activate_on("client", copy)
        talk.background(ctx, npc)
        talk.wait_open(ctx, "client", copy)
        guest_recruits(ctx, npc, copy)
        check(ctx, "host takes input after recruitment", talk.input_state(ctx, ""), rules.input_problems)


def walk_in_background(ctx, npc, copy):
    def locations():
        player = ctx.local_player("")
        return dict(position=player.get("position"), rotation=player.get("rotation"),
                    npc=(player.get("local_actors") or {}).get(str(npc), {}).get("position"))

    before = locations()
    try:
        start, her = rules.position(before["position"]), rules.position(before["npc"])
    except Missing as error:
        raise Inconclusive(f"walking away from Lydia: {error}") from error
    ctx.console_on("", f"player.setangle z {math.degrees(rules.bearing(her, start)) % 360:.0f}")

    def walk(description, limit, returning=False):
        ctx.press("", "forward")
        try:
            until(ctx, description, locations, lambda r: rules.walk(r, start, limit, returning=returning), 10)
        finally:
            with cleanup(ctx):
                ctx.release("", "forward")

    walk("the host walks away", 200)
    frame = talk.frame(ctx, "")

    def waiting():
        rows = talk.pair(ctx)
        problems = rules.talking(rows["host"], npc, menu=False) + rules.talking(rows["guest"], copy)
        if problems:
            sample(ctx, "conversation lost while waiting for the pick", rows, problems)
            raise ctx.failure("conversation ended while waiting: " + " | ".join(problems))
        return rows

    until(ctx, "the conversation waits for a pick", waiting,
          lambda rows: rules.after_frames(rows["host"].get("frame"), frame, 600), 30)
    ctx.face("", npc)
    walk("the host walks back", 300, returning=True)


def scenario_dialogue_options_are_the_hosts(ctx):
    """Both lists reflect the coin, both chats name the guest and only the guest pays."""
    start_golds = purses(ctx, setup=True)
    npc, _, copy = ctx.spawn_host_npc(BRENUIN, restrained=True)
    try:
        ctx.console_on("", "set gamehour to gamehour + 5")
        ctx.set_party_gold(10)
        names = [name for name, host in ctx.session_players("").items() if not host]
        check(ctx, "one guest in the party", names, lambda r: expect("guest count", len(r), 1), setup=True)
        place_before(ctx, "", npc, 110)
        place_before(ctx, "client", copy, 110)
        talk.activate(ctx, "client", copy)
        talk.background(ctx, npc)
        talk.option(ctx, "", GIVE_COIN_TOPIC, 30)
        offered = talk.shared_options(ctx, "with the coin")["guest"]
        check(ctx, "coin on the shared list", offered, lambda r: rules.offered(r, GIVE_COIN_TOPIC))
        text = next(o["text"] for o in offered["options"] if o["topic"] == GIVE_COIN_TOPIC)
        ctx.pick_with_keys("client", GIVE_COIN_TOPIC)
        talk.says(ctx, GIVE_COIN_INFO)
        talk.wait_voice(ctx, "client", copy, playing=True, seconds=5)
        purses(ctx, "only the guest gave one coin", {"client": 9, "": 10})
        for game in ("", "client"):
            until(ctx, f"[{game or 'host'}] chat names {names[0]} for {text!r}",
                  lambda: ctx.chat(game).get("lines"), lambda lines: rules.spoken(lines, names[0], text), 5)
        ctx.close_dialogues()

        ctx.console_on("", "set gamehour to gamehour + 5")
        ctx.set_party_gold(0)
        talk.activate(ctx, "client", copy)
        talk.wait_list(ctx, "client")
        offered = talk.shared_options(ctx, "without the coin")["guest"]
        check(ctx, "empty purses remove the coin", offered,
              lambda r: rules.offered(r, GIVE_COIN_TOPIC, present=False))
        ctx.hold()
    finally:
        close_speaker(ctx, npc)
        dispel_charity(ctx)
        with cleanup(ctx):
            ctx.set_golds(start_golds, wait=False)


def dispel_charity(ctx):
    for game in ("", "client"):
        with cleanup(ctx):
            ctx.console_on(game, f"player.dispel {GIFT_OF_CHARITY:X}")


def scenario_ability_stays_on_copy(ctx):
    """The Steed Stone follows the guest through cell changes and a rejoin."""
    def holds(when):
        copy = ctx.client_on_host()
        until(ctx, f"guest copy has the Steed Stone {when}", lambda: ctx.has_spell("", copy, STEED_ABILITY),
              lambda value: expect("Steed Stone", value, True), 10)
        carried = ctx.actor_value("client", PLAYER, CARRY_WEIGHT)
        until(ctx, f"guest copy carries {carried:g} {when}", lambda: ctx.actor_value("", copy, CARRY_WEIGHT),
              lambda value: expect("copy carry weight", value, carried), 10)
        return carried

    before = ctx.actor_value("client", PLAYER, CARRY_WEIGHT)
    try:
        ctx.console_on("client", f"player.addspell {STEED_ABILITY:X}")
        check(ctx, "guest carry weight increased", holds("once it takes it"),
              lambda weight: [] if weight > before else [f"carry weight {before} -> {weight}"])
        check(ctx, "host has no Steed Stone", ctx.has_spell("", PLAYER, STEED_ABILITY),
              lambda value: expect("Steed Stone", value, False))
        ctx.both_go(BANNERED_MARE)
        holds("in the Bannered Mare")
        ctx.both_go(HOME_CELL)
        holds("back home")
        ctx.disconnect_client()
        until(ctx, "the guest's character leaves the host's game",
              lambda: (ctx.game("").read_status(live=True) or {}).get("actors"), rules.no_other_player, 15)
        ctx.rejoin_client()
        holds("after rejoining")
        ctx.console_on("client", f"player.removespell {STEED_ABILITY:X}")
        copy = ctx.client_on_host()
        until(ctx, "guest copy loses the Steed Stone", lambda: ctx.has_spell("", copy, STEED_ABILITY),
              lambda value: expect("Steed Stone", value, False), 10)
        until(ctx, "guest copy returns to original carry weight", lambda: ctx.actor_value("", copy, CARRY_WEIGHT),
              lambda value: expect("copy carry weight", value, before), 10)
    finally:
        with cleanup(ctx):
            if ctx.has_spell("client", PLAYER, STEED_ABILITY):
                ctx.console_on("client", f"player.removespell {STEED_ABILITY:X}")


def expect_claw_lines(ctx, holder=None):
    """Read personal goods on their owners. Judge both candidates on the host using live forms."""
    copy = ctx.client_on_host()

    def read():
        return {who: dict(count=ctx.item_count(who, PLAYER, GOLDEN_CLAW),
                          info=ctx.judged_line("host", CLAW_TOPIC, LUCAN, player))
                for who, player in (("host", PLAYER), ("guest", copy))}

    until(ctx, f"both bags and Lucan's lines agree on the claw holder ({holder})", read,
          lambda rows: rules.claw_lines(rows, holder, CLAW_FOUND_LINES, NO_CLAW_LINE), 10)
    return copy


def empty_claws(ctx):
    counts = {who: ctx.item_count(who, PLAYER, GOLDEN_CLAW) for who in ("host", "guest")}
    check(ctx, "start without a golden claw", counts, lambda r: inventory.counts(r, {"host": 0, "guest": 0}),
          setup=True)


def scenario_dialogue_line_judged_for_guest(ctx):
    """Lucan judges each player's inventory again after every transfer."""
    empty_claws(ctx)
    started = not ctx.quest_running("", GOLDEN_CLAW_QUEST)
    if started:
        talk.start_claw(ctx, GOLDEN_CLAW_QUEST)
        ctx.console_on("", "setstage MS13 60")

    def judged(holder=None):
        copy = expect_claw_lines(ctx, holder)
        rows = {who: ctx.player_command("host", {"cmd": "info_conditions", "info": NO_CLAW_LINE,
                                                "speaker": LUCAN, "player": player}).get("conditions")
                for who, player in (("host", PLAYER), ("guest", copy))}
        check(ctx, f"GetItemCount reads the correct character with holder {holder}", rows,
              lambda r: rules.claw_conditions(r, holder))

    try:
        judged()
        ctx.console_on("guest", f"player.additem {GOLDEN_CLAW:X} 1")
        judged("guest")
        ctx.console_on("guest", f"player.removeitem {GOLDEN_CLAW:X} 1")
        judged()
        ctx.console_on("host", f"player.additem {GOLDEN_CLAW:X} 1")
        judged("host")
    finally:
        for who in ("host", "guest"):
            with cleanup(ctx):
                if count_now(ctx, who, PLAYER, GOLDEN_CLAW) == 1:
                    ctx.console_on(who, f"player.removeitem {GOLDEN_CLAW:X} 1")
        if started:
            with cleanup(ctx):
                ctx.console_on("", "stopquest MS13")


@contextmanager
def claw_conversation(ctx, *, stress=False):
    started = not ctx.quest_running("", GOLDEN_CLAW_QUEST)
    copy = ctx.stage_host_npc(LUCAN)
    try:
        ctx.console_on("", f"{LUCAN:08X}.setrestrained 1")
        ctx.freeze("", LUCAN, False)
        if started:
            talk.start_claw(ctx, GOLDEN_CLAW_QUEST)
        ctx.console_on("", "setstage MS13 60")
        ctx.console_on("client", f"player.additem {GOLDEN_CLAW:X} 1")
        expect_claw_lines(ctx, "guest")
        place_before(ctx, "", LUCAN, 110)
        place_before(ctx, "client", copy, 110)
        talk.activate(ctx, "client", copy)
        if not stress:
            talk.background(ctx, LUCAN)
        talk.activate(ctx, "", LUCAN)
        talk.option(ctx, "client", LUCAN_TROUBLE_TOPIC, 30)
        yield copy
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
        with cleanup(ctx):
            ctx.console_on("", f"{LUCAN:08X}.setrestrained 0")
        with cleanup(ctx):
            ctx.release_host_npc(LUCAN)
        for game in ("", "client"):
            with cleanup(ctx):
                if count_now(ctx, game, PLAYER, GOLDEN_CLAW):
                    ctx.console_on(game, f"player.removeitem {GOLDEN_CLAW:X} 1")
        if started or not stress:
            with cleanup(ctx):
                ctx.console_on("", "stopquest MS13")


def wait_claw_options(ctx, *, both=False):
    return until(ctx, "Lucan offers both claw lines" if both else "Lucan offers a turn-in line",
                 lambda: ctx.dialogue("client"),
                 lambda r: rules.claw_offers(r, CLAW_TOPIC, CLAW_FOUND_LINES, NO_CLAW_LINE if both else None), 90)


def found_line(row):
    return next(o["info"] for o in row["options"] if o["topic"] == CLAW_TOPIC and o["info"] in CLAW_FOUND_LINES)


def claw_handed_in(ctx):
    counts = until(ctx, "the claw leaves the guest's bag",
                   lambda: {who: ctx.item_count(who, PLAYER, GOLDEN_CLAW) for who in ("guest", "host")},
                   lambda r: inventory.counts(r, {"guest": 0}), 20)
    check(ctx, "the host did not receive the claw", counts, lambda r: inventory.counts(r, {"host": 0}))


def scenario_dialogue_options_are_the_partys(ctx):
    """Pick the guest's own INFO among two answers to the same topic."""
    with claw_conversation(ctx):
        ctx.pick_with_keys("client", LUCAN_TROUBLE_TOPIC)
        wait_claw_options(ctx)
        rows = talk.shared_options(ctx, "with both claw lines")
        check(ctx, "the shared list has both answers", rows["host"],
              lambda r: rules.claw_offers(r, CLAW_TOPIC, CLAW_FOUND_LINES, NO_CLAW_LINE))
        found = found_line(rows["guest"])
        ctx.pick_with_keys("client", CLAW_TOPIC, found)
        talk.says(ctx, found)
        claw_handed_in(ctx)


def restore_host_gold(ctx, gold):
    with cleanup(ctx):
        change = gold - count_now(ctx, "", PLAYER, GOLD)
        if change:
            ctx.console_on("", f"player.{'additem' if change > 0 else 'removeitem'} f {abs(change)}")


def scenario_dialogue_quest_option_from_host(ctx):
    """The host still offers the coin after the guest stops its own quest."""
    host_gold = count_now(ctx, "", PLAYER, GOLD)
    npc, _, copy = ctx.spawn_host_npc(BRENUIN, restrained=True)
    quest = 0
    try:
        ctx.console_on("", "set gamehour to gamehour + 5")
        if host_gold < 10:
            ctx.console_on("", f"player.additem f {10 - host_gold}")
        place_before(ctx, "", npc, 800, bearing=90)
        place_before(ctx, "client", copy, 110)
        talk.activate(ctx, "client", copy)
        quest = talk.option(ctx, "", GIVE_COIN_TOPIC, 30).get("quest")
        ctx.close_dialogues()
        check(ctx, "coin has a quest", quest, lambda q: [] if q else ["zero quest"], setup=True)
        check(ctx, "host coin quest runs", talk.read_quest(ctx, "", quest), lambda r: rules.quest(r, True), setup=True)
        ctx.console_on("client", f"stopquest {BEGGARS_QUEST}")
        until(ctx, "guest coin quest stops", lambda: talk.read_quest(ctx, "client", quest),
              lambda r: rules.quest(r, False), 5, setup=True)
        talk.activate(ctx, "client", copy)
        talk.wait_list(ctx, "client")
        rows = talk.shared_options(ctx, "with the guest quest stopped")
        check(ctx, "the coin is still offered", rows["guest"], lambda r: rules.offered(r, GIVE_COIN_TOPIC))
        ctx.hold()
    finally:
        close_speaker(ctx, npc)
        with cleanup(ctx):
            if quest and not ctx.quest_running("client", quest):
                ctx.console_on("client", f"startquest {BEGGARS_QUEST}")
        restore_host_gold(ctx, host_gold)


def said_line_waits(ctx):
    """Brenuin's coin line has a four-hour cooldown."""
    gold = count_now(ctx, "", PLAYER, GOLD)
    npc, _, copy = ctx.spawn_host_npc(BRENUIN, restrained=True)
    try:
        ctx.console_on("", "set gamehour to gamehour + 5")
        ctx.console_on("", "player.additem f 10")
        place_before(ctx, "", npc, 800, bearing=90)
        place_before(ctx, "client", copy, 110)
        talk.activate(ctx, "client", copy)
        talk.option(ctx, "client", GIVE_COIN_TOPIC)
        ctx.pick_with_keys("client", GIVE_COIN_TOPIC)
        talk.says(ctx, GIVE_COIN_INFO)
        ctx.close_dialogues()

        talk.activate(ctx, "client", copy)
        check(ctx, "coin unavailable within the reset hours", talk.wait_list(ctx, "client"),
              lambda r: rules.offered(r, GIVE_COIN_TOPIC, present=False))
        ctx.hold()
    finally:
        close_speaker(ctx, npc)
        dispel_charity(ctx)
        restore_host_gold(ctx, gold)


def scenario_natives_reach_matches_ida(ctx):
    """Compare player reach for all known global natives against the checked-in table."""
    expected = {}
    with open(ROOT / "docs/re/papyrus_natives.tsv") as table:
        header = table.readline().rstrip("\n").split("\t")
        for line in table:
            row = dict(zip(header, line.rstrip("\n").split("\t")))
            if row["self"] == "StaticFunctionTag" and row["function"] != "?":
                expected.setdefault(row["class"], {})[row["name"].lower()] = bool(row.get("reaches the player"))
    rows = {}
    for klass in sorted(expected):
        actual = ctx.player_command("", {"cmd": "global_natives", "class": klass}).get("natives")
        if not isinstance(actual, dict):
            raise Inconclusive(f"unreadable native table for {klass}")
        rows[klass] = {name.lower(): reaches for name, reaches in actual.items() if name.lower() in expected[klass]}
    check(ctx, "global natives reaching the player", rows, lambda r: rules.native_reach(r, expected))


def scenario_dialogue_picker_gets_speech_experience(ctx):
    """The guest persuades Ungrien, then the host tries with a fresh speaker."""
    speech = {name: ctx.skill(name, SPEECH_SKILL)[0] for name in ("", "client")}
    names = (*PERSUADE_ACHIEVEMENT_STATS, "Persuasions")
    stats = {name: {stat: ctx.misc_stat(name, stat) for stat in names} for name in ("", "client")}
    npc, _, copy = ctx.spawn_host_npc(UNGRIEN, restrained=True)
    try:
        ctx.console_on("", "player.setav speechcraft 30")
        ctx.console_on("client", "player.setav speechcraft 45")
        for stat in PERSUADE_ACHIEVEMENT_STATS:
            ctx.set_misc_stat("", stat, 0)
            ctx.set_misc_stat("client", stat, max(stats["client"][stat], 1))
        character = ctx.client_on_host()
        until(ctx, "guest copy carries the guest's Speech",
              lambda: dict(copy=ctx.actor_value("", character, SPEECH_SKILL), guest=ctx.skill("client", SPEECH_SKILL)[0]),
              lambda r: expect("copy Speech", r["copy"], r["guest"]), 10)
        place_before(ctx, "", npc, 800, bearing=90)
        _, since = ctx.log_trail("client")
        persuade(ctx, "client", copy)
        entries = until(ctx, "the guest VM finishes AddAchievement", lambda: achievement_calls(ctx, since),
                        lambda calls: [] if calls else ["no AddAchievement(28)"], 10)
        check(ctx, "only one guest achievement", entries, lambda calls: expect("guest achievement count", len(calls), 1))
        ctx.remove_host_npc(npc)
        npc, _, copy = ctx.spawn_host_npc(UNGRIEN, restrained=True)
        place_before(ctx, "client", copy, 800, bearing=90)
        _, since = ctx.log_trail("client")
        persuade(ctx, "", npc)
        check(ctx, "host persuade gives the guest no achievement", achievement_calls(ctx, since),
              lambda calls: expect("guest achievement count", len(calls), 0))
        ctx.hold()
    finally:
        close_speaker(ctx, npc)
        for name in ("", "client"):
            with cleanup(ctx):
                ctx.console_on(name, f"player.setav speechcraft {speech[name]:.0f}")
            for stat, value in stats[name].items():
                with cleanup(ctx):
                    ctx.set_misc_stat(name, stat, value)


def achievement_calls(ctx, since):
    try:
        return rules.achievement_calls(ctx.log_trail("client", since)[0])
    except Missing as error:
        raise Inconclusive(f"guest achievement log: {error}") from error


def persuade(ctx, name, target):
    other = "client" if not name else ""
    place_before(ctx, name, target, 110)
    talk.activate(ctx, name, target)
    talk.option(ctx, name, UNGRIEN_TOPIC, 30)
    ctx.pick_with_keys(name, UNGRIEN_TOPIC)
    talk.option(ctx, name, UNGRIEN_PERSUADE_TOPIC, 30)
    before = {player: ctx.skill(player, SPEECH_SKILL) for player in ("", "client")}
    counts = {player: ctx.misc_stat(player, "Persuasions") for player in before}
    ctx.pick_with_keys(name, UNGRIEN_PERSUADE_TOPIC)
    until(ctx, "picker gains Speech experience", lambda: ctx.skill(name, SPEECH_SKILL),
          lambda skill: rules.gained(skill, before[name]), 30)
    until(ctx, "picker gains one persuasion", lambda: ctx.misc_stat(name, "Persuasions"),
          lambda count: expect("Persuasions", count, counts[name] + 1), 10)
    frame = talk.frame(ctx, "")

    def observe():
        skill = ctx.skill(other, SPEECH_SKILL)
        if skill != before[other]:
            check(ctx, "other player's Speech changed", skill, lambda value: expect("Speech", value, before[other]))
        return dict(skill=skill, frame=talk.frame(ctx, ""))

    until(ctx, "other player's Speech stays unchanged", observe,
          lambda row: rules.after_frames(row["frame"], frame, 120), 10)
    check(ctx, "only the picker gained one persuasion", {p: ctx.misc_stat(p, "Persuasions") for p in before},
          lambda r: rules.persuasions(r, counts, name))
    ctx.close_dialogues()


def scenario_dialogue_refused_start(ctx):
    """Talking during combat never opens a menu, even when the host talks afterwards."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA)
    foe, _, _ = ctx.spawn_host_npc(BRENUIN)
    try:
        place_before(ctx, "", npc, 300)
        place_before(ctx, "client", copy, 110)
        ctx.console_on("", f"{foe:08X}.setav health 100000")
        ctx.console_on("", f"{npc:08X}.startcombat {foe:08X}")
        until(ctx, "the guest sees combat", lambda: ctx.ai_state("client", copy).get("in_combat"),
              lambda v: expect("guest in combat", v, True), 10)
        ctx.activate_on("client", copy)
        stay_out(ctx, fighting=True)
        ctx.console_on("", f"{npc:08X}.stopcombat")
        ctx.console_on("", f"{foe:08X}.stopcombat")
        until(ctx, "Lydia sheathes on both games",
              lambda: {g: ctx.actor_state(g, a).get("state", {}).get("weapon_state")
                       for g, a in (("host", npc), ("guest", copy))},
              lambda r: inventory.counts(r, {"host": WEAPON_SHEATHED, "guest": WEAPON_SHEATHED}), 10)
        ctx.remove_host_npc(foe)
        foe = None
        place_before(ctx, "", npc, 110)
        talk.activate(ctx, "", npc)
        stay_out(ctx, fighting=False)
        talk.activate(ctx, "client", copy)
        ctx.hold()
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
        if foe:
            with cleanup(ctx):
                ctx.remove_host_npc(foe)
        with cleanup(ctx):
            ctx.remove_host_npc(npc)


def stay_out(ctx, *, fighting):
    frame = talk.frame(ctx, "client")
    label = "no conversation in combat" if fighting else "the refused request stays forgotten"

    def read():
        rows = talk.pair(ctx) if fighting else dict(guest=ctx.dialogue("client"))
        if problems := rules.refused_start(rows, fighting):
            sample(ctx, label, rows, problems)
            raise ctx.failure(f"{label}: " + " | ".join(problems))
        return rows

    until(ctx, label, read, lambda r: rules.after_frames(r["guest"].get("frame"), frame, 60), 10)


def scenario_dialogue_npc_starts(ctx):
    """Interrupt a journal and another speaker, then greet the party again."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    other, _, other_copy = ctx.spawn_host_npc(HULDA, restrained=True)
    try:
        place_before(ctx, "", npc, 110)
        place_before(ctx, "client", copy, 110)
        greet(ctx, npc)
        talk.wait_open(ctx, "", npc)
        host = until(ctx, "the host lists topics", lambda: ctx.dialogue(""),
                     lambda r: [] if rules.options(r) else ["empty host list"], 5)
        topics = [o["topic"] for o in host["options"]]
        talk.wait_open(ctx, "client", copy)
        until(ctx, "the guest shows the host's topics first", lambda: ctx.dialogue("client"),
              lambda row: rules.topic_prefix(row, topics), 10)
        ctx.close_dialogues()

        place_before(ctx, "client", other_copy, 110)
        talk.activate(ctx, "client", other_copy)
        hulda = talk.background(ctx, other)
        previous = check(ctx, "Hulda has a shared conversation", hulda.get("shared"),
                         lambda r: [] if field(r, "id") else ["zero conversation"])["id"]
        ctx.tap_key("", ESCAPE_KEY)
        until(ctx, "the host opens the journal", lambda: open_menus(ctx, ""),
              lambda menus: inventory.menu_state(menus, "Journal Menu", True), 5)
        previous = replace_conversation(ctx, npc, copy, previous, "after the forced interruption")
        ctx.close_dialogues()
        replace_conversation(ctx, npc, copy, previous, "after the same NPC greets the party again")
        ctx.hold()
    finally:
        with cleanup(ctx):
            menus = open_menus(ctx, "")
            if menus is None:
                raise Inconclusive("unreadable host journal during cleanup")
            if "Journal Menu" in menus:
                ctx.tap_key("", TAB_KEY)
                until(ctx, "the journal closes", lambda: open_menus(ctx, ""),
                      lambda names: inventory.menu_state(names, "Journal Menu", False), 5)
        close_speaker(ctx, npc)
        with cleanup(ctx):
            ctx.remove_host_npc(other)


def greet(ctx, npc):
    check(ctx, f"{npc:08X} starts a forced greeting", ctx.force_greet("", npc),
          lambda value: expect("started", value, True))


def replace_conversation(ctx, npc, copy, previous, label):
    def read():
        menus = open_menus(ctx, "")
        return dict(journal="Journal Menu" in menus if menus is not None else None, **talk.pair(ctx))

    greet(ctx, npc)
    rows = until(ctx, f"Lydia starts a fresh conversation on both games {label}", read,
                 lambda r: rules.switched(r, npc, copy, previous), 15)
    talk.shared_options(ctx, label)
    return rows["host"]["shared"]["id"]


def reset_lines(ctx, infos):
    for name in ("", "client"):
        for info in infos:
            ctx.info_said(name, info, False)


def scenario_dialogue_said_once_line(ctx):
    """After hearing one College line the party must see the other, then test reset hours."""
    npc, _, copy = ctx.spawn_host_npc(HULDA, restrained=True)
    try:
        reset_lines(ctx, HULDA_COLLEGE_LINES)
        place_before(ctx, "", npc, 800, bearing=90)
        place_before(ctx, "client", copy, 110)
        talk.activate(ctx, "client", copy)
        talk.option(ctx, "client", HULDA_COLLEGE_TOPIC)
        ctx.pick_with_keys("client", HULDA_COLLEGE_TOPIC)
        said = until(ctx, "Hulda says a College line", lambda: ctx.dialogue("").get("current_info"),
                     lambda info: [] if info in HULDA_COLLEGE_LINES else [f"unexpected INFO {info:X}"], 10)
        until(ctx, "the host marks the College line as said", lambda: ctx.info_said("host", said),
              lambda value: expect("said", value, True), 10)
        check(ctx, "both games resolve the same response",
              {who: ctx.player_command(who, {"cmd": "info_responses", "info": said}) for who in ("host", "guest")},
              rules.responses)
        ctx.close_dialogues()

        talk.activate(ctx, "client", copy)
        place_before(ctx, "", npc, 110)
        talk.activate(ctx, "", npc)
        for name in ("", "client"):
            talk.wait_list(ctx, name)
        check(ctx, "both lists offer the other College line", talk.pair(ctx),
              lambda rows: rules.unsaid(rows, HULDA_COLLEGE_TOPIC, HULDA_COLLEGE_LINES, said))
    finally:
        close_speaker(ctx, npc)
        with cleanup(ctx):
            reset_lines(ctx, HULDA_COLLEGE_LINES)
    said_line_waits(ctx)


def scenario_dialogue_question_answered_by_who_can(ctx):
    """Only the Breton guest can answer Onmund's question, even on the host's menu."""
    npc, _, copy = ctx.spawn_host_npc(ONMUND, restrained=True)
    try:
        reset_lines(ctx, ONMUND_GREETINGS)
        ctx.console_on("client", "player.setrace BretonRace")
        place_before(ctx, "", npc, 110, bearing=90)
        place_before(ctx, "client", copy, 110, bearing=270)
        talk.activate(ctx, "client", copy)
        talk.option(ctx, "client", ONMUND_FEW_NORDS, 30, shown=True)
        talk.activate(ctx, "", npc)
        ctx.pick_with_keys("client", ONMUND_FEW_NORDS)
        guest = talk.option(ctx, "client", ONMUND_NOT_A_NORD, 60)
        host = talk.option(ctx, "", ONMUND_NOT_A_NORD, 60)
        check(ctx, "the host's menu names the guest", host["text"],
              lambda text: [] if text.endswith("]") else [f"unnamed answer {text!r}"])
        refuse_host_answer(ctx, guest["info"])
        ctx.pick_with_keys("client", ONMUND_NOT_A_NORD)
        state = talk.says(ctx, guest["info"])
        check(ctx, "Onmund keeps talking", state, lambda r: [] if field(r, "speaker") else ["speaker gone"])
        ctx.hold()
    finally:
        close_speaker(ctx, npc)
        with cleanup(ctx):
            reset_lines(ctx, ONMUND_GREETINGS)
        with cleanup(ctx):
            ctx.console_on("client", "player.setrace NordRace")
            until(ctx, "the host sees the guest as a Nord again", lambda: ctx.player_race_on_host("client"),
                  lambda race: expect("race", race, NORD_RACE), 30)


def refuse_host_answer(ctx, answer):
    def sorry(game):
        try:
            return rules.refusal_lines(ctx.chat(game))
        except Missing as error:
            raise Inconclusive(f"missing refusal chat: {error}") from error

    before = len(sorry(""))
    ctx.pick_with_keys("", ONMUND_NOT_A_NORD)
    host = until(ctx, "the host receives a new refusal", lambda: sorry(""),
                 lambda lines: [] if len(lines) > before else [f"only {len(lines)} refusals, need > {before}"], 5)
    check(ctx, "only the host sees the refusal and the answer remains unspoken",
          dict(host=host, guest=sorry("client"), current_info=ctx.dialogue("").get("current_info")),
          lambda row: rules.refusal(row, answer))
    talk.ready(ctx, "", 5, description="the refused pick restores the host's list")


def scenario_dialogue_picker_trains(ctx):
    """Buy one level on the guest, return to dialogue and reopen training without buying."""
    start_golds = purses(ctx, setup=True)
    gold = start_golds[""]
    trained = {g: (ctx.skill(g, ONE_HANDED_SKILL)[0], ctx.trainings(g)) for g in ("", "client")}
    npc, _, copy = ctx.spawn_host_npc(AMREN, restrained=True)
    try:
        ctx.set_party_gold(gold + 2000)
        place_before(ctx, "", npc, 800, bearing=90)
        place_before(ctx, "client", copy, 110)
        talk.activate(ctx, "client", copy)
        talk.background(ctx, npc)
        talk.wait_voice(ctx, "", npc, playing=False, seconds=30)
        talk.option(ctx, "client", TRAINING_TOPIC, 5)
        before = {g: ctx.skill(g, ONE_HANDED_SKILL) for g in ("", "client")}
        party = ctx.party_gold()
        ctx.pick_with_keys("client", TRAINING_TOPIC)
        talk.wait_voice(ctx, "", npc, playing=True, seconds=10)
        training_menu(ctx, True)
        host_stays_out_of_training(ctx)
        paid = train_once(ctx, before, party)
        training_menu(ctx, False)
        check(ctx, "the guest returns to Amren", ctx.dialogue("client"), lambda row: rules.talking(row, copy))
        training_choice(ctx, copy)
        trained_once = ctx.skill("client", ONE_HANDED_SKILL)
        ctx.pick_with_keys("client", TRAINING_TOPIC)
        training_menu(ctx, True)
        training_menu(ctx, False)
        training_choice(ctx, copy)
        check(ctx, "reopening training gives no free lesson", ctx.skill("client", ONE_HANDED_SKILL),
              lambda skill: expect("guest One-handed", skill, trained_once))
        purses(ctx, "opening training again charges nobody", paid)
        ctx.leave_dialogue("client")
        until(ctx, "the guest can exit after training",
              lambda: dict(speaker=ctx.dialogue("").get("speaker"), input=talk.input_state(ctx, "client")),
              rules.returned_input, 10)
        ctx.hold()
    finally:
        with cleanup(ctx):
            menus = open_menus(ctx, "client")
            if menus is None:
                raise Inconclusive("missing training menu state")
            if TRAINING_MENU in menus:
                training_menu(ctx, False)
        close_speaker(ctx, npc)
        with cleanup(ctx):
            ctx.set_golds(start_golds, wait=False)
        for name, (level, count) in trained.items():
            with cleanup(ctx):
                if ctx.skill(name, ONE_HANDED_SKILL)[0] != level:
                    ctx.console_on(name, f"player.setav onehanded {level:.0f}")
                ctx.trainings(name, count)


def training_menu(ctx, opened):
    if not opened:
        ctx.tap_key("client", TAB_KEY)
    until(ctx, "guest training " + ("opens" if opened else "closes"), lambda: open_menus(ctx, "client"),
          lambda menus: inventory.menu_state(menus, TRAINING_MENU, opened), 30 if opened else 10)


def training_choice(ctx, copy):
    until(ctx, "the returned dialogue takes another choice", lambda: ctx.dialogue("client"),
          lambda row: rules.training_return(row, copy), 15)


def host_stays_out_of_training(ctx):
    frame = talk.frame(ctx, "")

    def read():
        status = ctx.game("").read_status(live=True) or {}
        menus = status.get("menus")
        if problems := inventory.menu_state(menus, TRAINING_MENU, False):
            sample(ctx, "host opened training", menus, problems)
            raise ctx.failure("host opened training")
        return dict(menus=menus, frame=(status.get("frames") or {}).get("frames"))

    until(ctx, "the host stays out of training", read, lambda r: rules.after_frames(r["frame"], frame, 60), 10)


def train_once(ctx, before, party):
    ctx.tap_key("client", ACTIVATE_KEY)
    until(ctx, "the guest gains one One-handed level", lambda: ctx.skill("client", ONE_HANDED_SKILL),
          lambda skill: expect("level", rules.skill(skill)[0], before["client"][0] + 1), 10)
    row = dict(host=ctx.skill("", ONE_HANDED_SKILL), left=ctx.item_count("client", PLAYER, GOLD))
    check(ctx, "guest alone pays and trains", row, lambda r: rules.training(r, before, party))
    paid = {"client": row["left"], "": party}
    until(ctx, "both games agree on the guest's payment", ctx.carried_gold,
          lambda r: inventory.balances(r, paid), 5)
    return paid

