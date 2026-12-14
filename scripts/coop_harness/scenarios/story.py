"""Player actions, quest fragments and story events on the two games."""
import time
from ..actions.actors import wait_copy
from ..common import (
    AB_VAMPIRE_01,
    ACTIVATE_KEY,
    ALL_CONTROLS,
    BANNERED_MARE,
    C00_QUEST,
    COOKED_BEEF,
    COOKING_SPIT,
    CR03_QUEST,
    CR03_SPAWN_ALIAS,
    CREATED_ID,
    CREATE_YES,
    CRITTER_SPAWNER,
    EMBERSHARD_MINE,
    EMBERSHARD_REFS,
    ENC_DRAGON,
    FADE_TO_BLACK_IMOD,
    GIVE_CONTROLS,
    HOME_CELL,
    LUTE_QUEST,
    LYDIA,
    MELEE_GAP,
    MONK_INTRO_IMOD,
    MONK_LOOP_IMOD,
    MONK_OUTRO_IMOD,
    MONK_SCENE_QUEST,
    MQ105,
    MQ206,
    NORD_VAMPIRE_RACE,
    OUTDOOR_CELL,
    PLAYER_IS_VAMPIRE,
    PLAYER_VAMPIRE_QUEST,
    RAW_BEEF,
    SALT_PILE,
    SANGUINARE_VAMPIRIS,
    SHRINES,
    SHRINE_CELL,
    STAGE_ON_DEATH,
    STONE_CANCEL,
    STONE_MESSAGE,
    STORY_NODE_PASSED,
    TAKE_CONTROLS,
    VALDR,
    VALDR_QUEST,
    VILKAS,
    VILKAS_HATE,
    VILKAS_TRAINING,
    VOLUNRUUD_AXE,
    VOLUNRUUD_AXE_SHOWN,
    VOLUNRUUD_CELL,
    VOLUNRUUD_DOOR,
    VOLUNRUUD_QUEST,
    VOLUNRUUD_QUEST_ID,
    VOLUNRUUD_SCRIPT,
)
from ..actions.inventory import count_now, guest_record, open_menus, wait_count
from ..actions.magic import reading, status
from ..actions.story import active_spells, counts_by_base, script_frames, story_trace, wait_for_answer
from ..checks import Missing, findings, inventory, quests, story, world
from ..checks.story import expected, present
from ..errors import Inconclusive, cleanup
from ..evidence import check, observing, sample, until
from ..utilities import log

GAMES = {"host": "", "guest": "client"}


def guest_character(ctx):
    copy = ctx.player_copy("")
    if not copy:
        raise Inconclusive("host shows no guest character")
    return copy


def scenario_guest_location_change_starts_story(ctx):
    """The guest leads the party into the Bannered Mare. Only the first host arrival starts quests."""
    copy = guest_character(ctx)
    try:
        for game in GAMES.values():
            ctx.player_command(game, {"cmd": "story_trace", "on": True})
        ctx.story_trace_read("")
        ctx.arrival_story_events("client")
        since, guest_since = ctx.engine_events("")[1], ctx.engine_events("client")[1]
        before = {game: ctx.player_cell(game) for game in GAMES.values()}
        ctx.console_on("client", f"coc {BANNERED_MARE}")
        for who, game in GAMES.items():
            until(ctx, f"[{who}] arrived in {BANNERED_MARE}", lambda: ctx.player_cell(game),
                  lambda cell: story.changed(cell, before[game]), 60)
        host_arrivals(ctx, copy, since)
        events = check(ctx, "guest raised a location change", ctx.arrival_story_events("client"),
                       lambda rows: [] if rows else ["no guest arrival"])
        started = processed_event(ctx, "client", events[-1][2], guest_since)
        check(ctx, "guest starts no arrival quests", started, lambda value: expected(value, False, "started quest"))
    finally:
        for game in GAMES.values():
            with cleanup(ctx):
                ctx.player_command(game, {"cmd": "story_trace", "on": False})
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def host_arrivals(ctx, copy, since):
    # Each trace drain consumes a new batch. Keep the selected tickets through processing.
    ids, outcomes = {}, []

    def drain():
        captured, decisions = story_trace(ctx, "")
        for _, _, event, actor in captured:
            if actor == copy or actor == 0x14:
                ids["copy" if actor == copy else "player"] = event
        if decisions is not None:
            outcomes.extend(decisions)
        return dict(ids, observed=decisions is not None)

    tickets = until(ctx, "host raised both arrivals", drain, story.arrivals, 30)
    ids_in_play = [tickets["copy"], tickets["player"]]
    order = until(ctx, "host processed both arrivals",
                  lambda: ctx.story_processing_order("", set(ids_in_play), since),
                  lambda order: story.processed(order, ids_in_play), 15)
    check(ctx, "only the first arrival started quests", order, story.arrival_order)
    last = drain()
    if order[0][0] == tickets["copy"]:
        decisions = [row for row in outcomes if row[0] == tickets["copy"]]
        check(ctx, "a story node passed for the guest's character",
              dict(outcomes=decisions if last["observed"] and tickets["observed"] else None),
              lambda row: story.node_passed(row, tickets["copy"], STORY_NODE_PASSED))


def processed_event(ctx, game, event, since):
    # None means no matching ticket yet. False means processed without starting a quest.
    row = until(ctx, f"[{game or 'host'}] story manager processed event {event}",
                lambda: dict(event=event, started=ctx.story_event_outcome(game, event, since)),
                story.event_handled, 15)
    return row["started"]


def scenario_guest_craft_raises_story(ctx):
    """Cook the enabled recipe and follow the guest's CRFT event through the host's story manager."""
    with observing("preparing the guest's ingredients"):
        ctx.player_command("client", {"cmd": "strip"})
        for item in (SALT_PILE, RAW_BEEF):
            ctx.console_on("client", f"player.additem {item:08X} 1")
    armed = []
    confirming = False
    try:
        ctx.open_crafting_station("client", COOKING_SPIT, "cooking spit")
        ctx.select_makeable_crafting_entry("client")
        with observing("identifying the guest cook"):
            cook = story.cook_identity(status(ctx, "client"), status(ctx, ""))

        def portions():
            return dict(guest=ctx.item_count("client", 0x14, COOKED_BEEF), recorded=guest_record(ctx, COOKED_BEEF))

        until(ctx, "no cooked beef before creation", portions,
              lambda row: inventory.counts(row, dict(guest=0, recorded=0)), 5, setup=True)
        ctx.tap_key("client", ACTIVATE_KEY)
        until(ctx, "guest asked whether to create the recipe", lambda: open_menus(ctx, "client"),
              lambda menus: inventory.menu_state(menus, "MessageBoxMenu", True), 5)
        confirming = True
        for who, game in GAMES.items():
            armed.append(game)
            with observing(f"[{who}] arming CRFT trace"):
                story.craft_batch(reading(ctx, game, "story_trace", on=True))
        ctx.presses_box_button("client", CREATE_YES)
        confirming = False
        until(ctx, "one cooked beef in the guest bag and the host record", portions,
              lambda row: inventory.counts(row, dict(guest=1, recorded=1)), 10)
        craft_ticket(ctx, cook)
    finally:
        for game in armed:
            with cleanup(ctx):
                reading(ctx, game, "story_trace", on=False)
        if confirming:
            # The normal exit accepts the first button, which would cook without a trace.
            with cleanup(ctx):
                ctx.presses_box_button("client", 1)
                until(ctx, "guest cancelled creation", lambda: open_menus(ctx, "client"),
                      lambda menus: inventory.menu_state(menus, "MessageBoxMenu", False), 3)
        with cleanup(ctx):
            ctx.leave_crafting_station("client", "cooking spit")


def craft_ticket(ctx, cook):
    # A drain consumes the batch. Retries of one ticket can span several frames.
    history = {}

    def drain():
        gaps = []
        for who, game in GAMES.items():
            try:
                history[who] = story.craft_batch(reading(ctx, game, "story_trace"), history.get(who))
            except (Missing, Inconclusive) as error:
                gaps.append(f"[{who}] {error}")
        problems, pending = story.craft_result(history, cook, COOKING_SPIT, COOKED_BEEF)
        return dict(history, cook=cook, problems=problems, pending=pending, gaps=gaps)

    row = until(ctx, "waiting for both CRFT outcomes", drain,
                lambda r: [] if r["problems"] or r["gaps"] else r["pending"], 15)
    check(ctx, "only the host judges the guest's craft", row, lambda r: findings(r["problems"], r["gaps"]))


def scenario_guest_spawns_no_critters(ctx):
    """Count the dragonflies on each game while the host's spawner keeps running."""
    ctx.console_on("", "set gamehour to 12")
    host_world = ctx.world_state("")
    before = {"host": counts_by_base(host_world), "guest": ctx.created_by_base("client")}
    original = {ref for ref in host_world if ref >= CREATED_ID}

    def added(who):
        now = ctx.created_by_base(GAMES[who])
        return {f"{base:X}": count for base, count in (now - before[who]).items() if base != CRITTER_SPAWNER}

    ctx.console_on("", f"player.placeatme {CRITTER_SPAWNER:X} 1")
    try:
        first = until(ctx, "host spawner places the dragonflies", lambda: added("host"),
                      lambda row: [] if row else ["no new critters"], 20)
        until(ctx, "guest shows the host's dragonflies", lambda: dict(host=first, guest=added("guest")),
              world.critters, 10)
        start = time.monotonic()
        until(ctx, "guest places none of its own after 4 s",
              lambda: dict(guest=added("guest"), host=added("host"), elapsed=time.monotonic() - start),
              lambda row: world.critters(row, exact=True), 10)
    finally:
        with cleanup(ctx):
            remove_critters(ctx, original)


def remove_critters(ctx, original):
    def placed():
        return {ref: row["base"] for ref, row in ctx.world_state("").items()
                if ref >= CREATED_ID and ref not in original and not row["flags"] & 0x820}

    # Remove the spawner first, then everything it placed.
    current = placed()
    for ref in sorted(current, key=lambda ref: current[ref] != CRITTER_SPAWNER):
        remove_spawn(ctx, ref)
    until(ctx, "host has no references left from the spawner", placed,
          lambda row: expected(row, {}, "remaining references"), 10)


def remove_spawn(ctx, ref):
    with cleanup(ctx):
        ctx.console_on("", f"{ref:08X}.disable")
    with cleanup(ctx):
        ctx.console_on("", f"{ref:08X}.markfordelete")


def wildlife(ctx, game):
    actors = (ctx.game(game).read_status(live=True) or {}).get("world")
    if not isinstance(actors, dict) or not actors:
        raise Inconclusive("unavailable wildlife observations")
    found = {}
    for actor in actors.values():
        identity = actor.get("identity") or {}
        if game == "":
            if actor.get("role") != "own" or actor.get("player") is not False:
                continue
            if identity.get("temporary_base") is not True:
                continue
        elif actor.get("role") != "copy":
            continue
        sid = (actor.get("mod") or {}).get("session_id")
        if type(sid) is not int or sid < 0 or str(sid) in found:
            raise Inconclusive(f"wildlife has no unique session id ({sid})")
        if not isinstance(identity.get("name"), str) or type(identity.get("race")) is not int:
            raise Inconclusive(f"wildlife session {sid} has no name or race reading")
        found[str(sid)] = dict(name=identity["name"], race=identity["race"])
    return found


def scenario_wildlife_takes_hosts_pick(ctx):
    """Each loaded guest copy takes the host's leveled name and race in Riverwood."""
    ctx.both_go(OUTDOOR_CELL)
    try:
        host = until(ctx, "host has placed leveled wildlife around", lambda: wildlife(ctx, ""),
                     lambda row: [] if row else ["no leveled wildlife"], 20, setup=True)
        until(ctx, f"guest shows all {len(host)} host wildlife picks",
              lambda: dict(host=host, guest=wildlife(ctx, "client")), world.wildlife, 20)
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def scenario_death_stage_runs_once(ctx):
    """Valdr's host script runs. The guest copy dies with the stage script still waiting."""
    ctx.reset_quest_fragments()
    npc, _, copy = ctx.spawn_host_npc(f"{VALDR:08X}", restrained=True)
    try:
        check(ctx, f"both {STAGE_ON_DEATH} scripts are waiting",
              dict(host=ctx.stage_script_state("", npc), guest=ctx.stage_script_state("client", copy)),
              story.death_scripts, setup=True)
        ctx.console_on("", f"{npc:08X}.kill")
        wait_copy(ctx, f"guest copy {copy:08X} dies", copy, "dead",
              lambda dead: expected(dead, True, "dead"), 15)
        until(ctx, "host death script ran", lambda: ctx.stage_script_state("", npc),
              lambda state: expected(state, "inactive", "host script"), 10)
        start = time.monotonic()
        last = until(ctx, "watch the guest death script for 3 s",
                     lambda: dict(state=ctx.stage_script_state("client", copy), elapsed=time.monotonic() - start),
                     story.death_window, 10)
        check(ctx, "guest death script stayed waiting", last,
              lambda row: expected(row["state"], "waiting", STAGE_ON_DEATH))
        quiet_guest(ctx, VALDR_QUEST)
    finally:
        with cleanup(ctx):
            ctx.console_on("", f"resetquest {VALDR_QUEST:X}")


def quiet_guest(ctx, quest):
    check(ctx, f"guest runs no fragments for {quest:X}", dict(guest=ctx.quest_fragments("client", quest)),
          quests.fragments)


def reset_lute(ctx, again=False):
    ctx.console_on("", "resetquest BardsCollegeLute")
    ctx.client_quest_matches(LUTE_QUEST, "Finn's Lute is reset" + (" again" if again else ""))


def lute_stage(ctx, stage):
    until(ctx, f"host stage {stage} is done", lambda: ctx.quest_snapshot("", LUTE_QUEST),
          lambda row: quests.done(row, stage, "host"), 5)
    return matched_lute(ctx, stage, f"stage {stage} is done")


def matched_lute(ctx, stage, description):
    journals = ctx.client_quest_matches(LUTE_QUEST, description)
    # Two matching reset journals cannot establish the stage seen earlier on the host.
    return check(ctx, f"both journals retain stage {stage}", journals,
                 lambda rows: quests.done(rows["guest"], stage, "guest"))


def lute_fragments(ctx, *, objective=None):
    row = {}
    if objective is not None:
        row["objective"] = objective.get(20, 0)
    row["host"] = ctx.quest_fragments("", LUTE_QUEST)
    row["guest"] = ctx.quest_fragments("client", LUTE_QUEST)
    check(ctx, "Finn's Lute runs fragments only on the host", row, quests.fragments)


def scenario_quest_stage_reaches_guest(ctx):
    """Both stages and the objective reach the guest through its own SetStage."""
    reset_lute(ctx)
    ctx.reset_quest_fragments()
    try:
        for stage in (15, 20):
            ctx.console_on("", f"setstage BardsCollegeLute {stage}")
            journals = lute_stage(ctx, stage)
        lute_fragments(ctx, objective=journals["guest"]["objectives"])
    finally:
        with cleanup(ctx):
            reset_lute(ctx, again=True)


def scenario_guest_script_stage_reaches_host(ctx):
    """A guest item's script sets the host's stage. Only the host runs its fragment."""
    reset_lute(ctx)
    ctx.reset_quest_fragments()
    try:
        ctx.script_call("client", "Quest", "SetCurrentStageID", [15], on=LUTE_QUEST)
        lute_stage(ctx, 15)
        lute_fragments(ctx)
        reset_lute(ctx, again=True)
    finally:
        for game in GAMES.values():
            with cleanup(ctx):
                ctx.console_on(game, "resetquest BardsCollegeLute")


def stop_cr03(ctx):
    ctx.console_on("", "stopquest CR03")
    ctx.client_quest_matches(CR03_QUEST, "CR03 is stopped")


def scenario_quest_roles_match_host(ctx):
    """The guest adopts CR03's roles without running its start fragments."""
    stop_cr03(ctx)
    ctx.reset_quest_fragments()
    try:
        ctx.console_on("", "startquest CR03")
        until(ctx, "host CR03 runs with a quest giver", lambda: ctx.synced_quest("", CR03_QUEST),
              quests.running_roles, 5)
        ctx.client_quest_matches(CR03_QUEST, "CR03 runs with the host's roles")
        quiet_guest(ctx, CR03_QUEST)
    finally:
        with cleanup(ctx):
            ctx.console_on("", "stopquest CR03")
            ctx.client_quest_matches(CR03_QUEST, "CR03 is stopped again")


def unloaded_reference(ctx, *, both):
    ctx.console_on("", "startquest CR03")
    ctx.client_quest_matches(CR03_QUEST, "CR03 runs with the host's roles")
    for ref in EMBERSHARD_REFS:
        if both and ctx.in_memory("", ref):
            continue
        if not ctx.in_memory("client", ref):
            return ref
    raise Inconclusive("no unloaded Embershard Mine reference for CR03")


def fill_reference(ctx, ref, *, setup=False):
    request = dict(cmd="quest_force_alias", quest=CR03_QUEST, alias=CR03_SPAWN_ALIAS, ref=ref, parent=EMBERSHARD_MINE)
    check(ctx, f"host fills CR03 alias {CR03_SPAWN_ALIAS} with {ref:X}", ctx.game("").rpc(request),
          lambda row: expected(row.get("ok"), True, f"load {ref:X} ({row.get('error')})"), setup=setup)


def loaded_alias(ctx, game, ref):
    until(ctx, f"[{game or 'host'}] {ref:X} loaded and in the role", lambda: ctx.quest_snapshot(game, CR03_QUEST),
          lambda row: quests.filled(row, CR03_SPAWN_ALIAS, ref), 10)


def scenario_quest_fill_loads_on_guest(ctx):
    """The guest reads an unloaded alias reference from the same plugin as the host."""
    stop_cr03(ctx)
    try:
        ref = unloaded_reference(ctx, both=False)
        fill_reference(ctx, ref, setup=True)
        loaded_alias(ctx, "client", ref)
        ctx.client_quest_matches(CR03_QUEST, "CR03's roles are the host's")
    finally:
        with cleanup(ctx):
            ctx.console_on("", "stopquest CR03")


def scenario_stale_alias_reference_loads(ctx):
    """Demote the quest reference, wait for collection and read it again with a stale alias."""
    stop_cr03(ctx)
    try:
        ref = unloaded_reference(ctx, both=True)
        fill_reference(ctx, ref, setup=True)
        demoted = ctx.player_command("", {"cmd": "demote_reference", "ref": ref, "owner": CR03_QUEST})
        check(ctx, f"CR03 releases {ref:X}", demoted, lambda row: expected(row.get("let_go"), True, "let_go"))
        until(ctx, f"host collects {ref:X}", lambda: ctx.in_memory("", ref),
              lambda loaded: expected(loaded, False, "in memory"), 10)
        fill_reference(ctx, ref)
        loaded_alias(ctx, "", ref)
    finally:
        with cleanup(ctx):
            ctx.console_on("", "stopquest CR03")


def scenario_late_join_gets_quests(ctx):
    """Stage 20 arrives as part of the load without running a guest fragment."""
    reset_lute(ctx)
    ctx.disconnect_client()
    try:
        ctx.console_on("", "setstage BardsCollegeLute 20")
        until(ctx, "host stage 20 is done", lambda: ctx.quest_snapshot("", LUTE_QUEST),
              lambda row: quests.done(row, 20, "host"), 5, setup=True)
        check(ctx, "guest lacks stage 20 while away", ctx.quest_snapshot("client", LUTE_QUEST),
              lambda row: quests.done(row, 20, "guest", False), setup=True)
        ctx.reset_quest_fragments()
        ctx.rejoin_client()
        matched_lute(ctx, 20, "joins with stage 20 done")
        quiet_guest(ctx, LUTE_QUEST)
    finally:
        with cleanup(ctx):
            if ctx.game_state("client").get("online") is False:
                ctx.rejoin_client()
        with cleanup(ctx):
            reset_lute(ctx, again=True)


def souls(ctx):
    return {who: ctx.dragon_souls(game) for who, game in GAMES.items()}


def scenario_dragon_soul_reaches_party(ctx):
    """Each killer earns one soul for both players. Follow the streams until absorption."""
    check(ctx, "no earlier dragon waiting for its killer", script_frames(ctx, "dragonActorSCRIPT."),
          lambda frames: expected(frames, [], "earlier dragon scripts"), setup=True)
    for killer in ("host", "guest"):
        before = souls(ctx)
        sample(ctx, f"before the {killer}'s dragon", before)
        actors = ctx.local_player("").get("local_actors")
        if not isinstance(actors, dict):
            raise Inconclusive("host actor list unavailable before placing the dragon")
        ctx.console_on("", f"player.placeatme {ENC_DRAGON:X} 1")
        spawned = until(ctx, "host dragon loaded", lambda: new_actors(ctx, actors),
                        lambda rows: expected(len(rows), 1, "new actors"), 15, setup=True)
        npc = spawned[0]
        try:
            actor = 0x14 if killer == "host" else guest_character(ctx)
            ctx.script_call("", "Actor", "Kill", [{"form": actor}], on=npc)
            until(ctx, "host dragon waits for its killer", lambda: script_frames(ctx, "dragonActorSCRIPT."),
                  lambda frames: [] if frames else ["no dragonActorSCRIPT stack"], 10)
            session = ctx.host_npc_state(npc).get("session_id")
            if type(session) is not int or session < 0:
                raise Inconclusive("missing dragon session id")
            ctx.place_before("", npc, 400)
            copy = ctx.copy_of("client", session)
            ctx.place_before("client", copy, 400)
            absorb_soul(ctx, killer, actor, npc, copy, before)
        finally:
            remove_spawn(ctx, npc)


def new_actors(ctx, before):
    actors = ctx.local_player("").get("local_actors")
    if not isinstance(actors, dict):
        raise Inconclusive("host actor list unavailable")
    return sorted(int(form) for form in actors.keys() - before.keys())


def art_objects(ctx, game, references):
    for ref in references:
        effects = ctx.player_command(game, {"cmd": "reference_effects", "form": ref}).get("effects")
        if not isinstance(effects, list):
            raise Inconclusive(f"no effects reading for {ref:X}")
        for effect in effects:
            if type(effect.get("shader")) is not bool:
                raise Inconclusive("unknown reference effect type")
            if not effect["shader"]:
                art = tuple(effect.get(key) for key in ("form", "target", "aim_target"))
                if any(type(field) is not int for field in art):
                    raise Inconclusive(f"incomplete absorb art {art}")
                yield art


def absorb_soul(ctx, killer, actor, npc, copy, before):
    shown = {"host": set(), "guest": set()}

    def during():
        shown["host"].update(art_objects(ctx, "", {npc, 0x14, actor}))
        shown["guest"].update(art_objects(ctx, "client", {copy, 0x14}))
        return dict(art={who: sorted(art) for who, art in shown.items()}, souls=souls(ctx))

    gained = until(ctx, f"both gain the soul of the dragon the {killer} killed", during,
                   lambda row: story.souls(row["souls"], before), 60)
    until(ctx, "host dragon death sequence ends", lambda: script_frames(ctx, "MQKillDragonScript.DeathSequence"),
          lambda frames: expected(frames, [], "death sequence frames"), 30)
    check(ctx, "both gain one soul and the guest shows the absorb streams", dict(art=gained["art"], souls=souls(ctx)),
          lambda row: story.absorption(row, before, copy))


def scenario_vampirism_kept_across_rejoin(ctx):
    """Keep the guest's private VampireStatus and hunger timer through a restart and Falion's cure."""
    races = check(ctx, "two mortal players", {game: ctx.own_race(game) for game in GAMES.values()},
                  lambda row: story.mortal_races(row, NORD_VAMPIRE_RACE), setup=True)
    key = ctx.player_record("client").get("key")
    if not key:
        raise Inconclusive("guest has no saved character key")
    try:
        vampire = turn_guest(ctx, races)
        until(ctx, "host keeps the guest's vampire quest at status 1 and registered",
              lambda: saved_hunger(ctx, key), story.stored_hunger, 30)
        ctx.restart_client_at_main_menu()
        ctx.joins_with_world("as a vampire")
        until(ctx, "guest returns as the same vampire", lambda: ctx.own_race("client"),
              lambda race: expected(race, vampire, "guest race"), 30)
        until(ctx, "guest gets its own quest instance", lambda: vampire_status(ctx, "client"),
              lambda status: expected(status, 1, "VampireStatus"), 20)
        vampire_flags(ctx)
        check(ctx, "the host's own instance stayed mortal", dict(status=vampire_status(ctx, ""), race=ctx.own_race("")),
              lambda row: story.mortal(row, races[""]))
        ctx.console_on("", "setstage VC01 200")
        until(ctx, "Falion gives the guest its original race and removes the ability",
              lambda: dict(race=ctx.own_race("client"), ability=vampire_ability(ctx, "client")),
              lambda row: story.mortal(row, races["client"]), 30)
        until(ctx, "guest PlayerIsVampire is back to 0", lambda: ctx.global_value("client", PLAYER_IS_VAMPIRE),
              lambda value: expected(value, 0, "PlayerIsVampire"), 10)
        check(ctx, "cure leaves the host unchanged", ctx.own_race(""),
              lambda race: expected(race, races[""], "host race"))
    finally:
        with cleanup(ctx):
            ctx.console_on("", "set timescale to 20")
        with cleanup(ctx):
            if SANGUINARE_VAMPIRIS in active_spells(ctx, "client"):
                ctx.console_on("client", f"player.removespell {SANGUINARE_VAMPIRIS:X}")
        for game in GAMES.values():
            with cleanup(ctx):
                if ctx.own_race(game) != races[game]:
                    ctx.script_call(game, "PlayerVampireQuestScript", "VampireCure", [{"form": 0x14}], on=PLAYER_VAMPIRE_QUEST)


def vampire_status(ctx, game):
    return ctx.script_var(game, PLAYER_VAMPIRE_QUEST, "PlayerVampireQuestScript", "VampireStatus")


def vampire_ability(ctx, game):
    spells = ctx.player_record(game).get("spells")
    if not isinstance(spells, list):
        raise Inconclusive("missing vampire spell list")
    return f"0:{AB_VAMPIRE_01:X}" in spells


def vampire_flags(ctx):
    until(ctx, "PlayerIsVampire is each player's own",
          lambda: dict(guest=ctx.global_value("client", PLAYER_IS_VAMPIRE), host=ctx.global_value("", PLAYER_IS_VAMPIRE)),
          story.vampire_flags, 10)


def saved_hunger(ctx, key):
    record = ctx.kept_records("").get(key)
    if record is None:
        raise Inconclusive(f"host has no record for guest {key}")
    quests = record.get("system_quests")
    if not isinstance(quests, dict):
        raise Inconclusive("saved system quests unavailable")
    return quests.get(f"0:{PLAYER_VAMPIRE_QUEST:X}", {})


def turn_guest(ctx, races):
    ctx.console_on("client", f"player.addspell {SANGUINARE_VAMPIRIS:X}")
    until(ctx, "guest contracts the disease", lambda: sorted(active_spells(ctx, "client")),
          lambda spells: present(spells, SANGUINARE_VAMPIRIS, "active spells"), 5)
    ctx.console_on("", "set timescale to 10000")
    vampire = until(ctx, "guest turns into a vampire", lambda: ctx.own_race("client"),
                    lambda race: story.changed(race, races["client"]), 90)
    ctx.console_on("", "set timescale to 20")
    log(f"guest vampire race {vampire:X}")
    until(ctx, "host copy is a vampire", lambda: ctx.player_race_on_host("client"),
          lambda race: expected(race, vampire, "guest copy race"), 20)
    until(ctx, "guest has the vampire ability", lambda: vampire_ability(ctx, "client"),
          lambda has: expected(has, True, "ability"), 10)
    vampire_flags(ctx)
    check(ctx, "host stayed mortal", dict(race=ctx.own_race(""), ability=vampire_ability(ctx, "")),
          lambda row: story.mortal(row, races[""]))
    return vampire


def scenario_marriage_is_the_partys(ctx):
    """A wedding fragment for the guest makes the spouse the player's lover on the host."""
    npc, _, _ = ctx.spawn_host_npc(LYDIA, restrained=True)

    def rank():
        return ctx.player_command("", {"cmd": "relationship_rank", "actor": npc, "other": 0x14}).get("result")

    try:
        before = rank()
        ctx.script_call("", "Actor", "SetRelationshipRank", [{"form": guest_character(ctx)}, 4], on=npc)
        until(ctx, "NPC is the player's lover", rank, lambda value: expected(value, 4, "rank"), 5)
        check(ctx, "NPC was not already the player's lover", before, lambda value: story.changed(value, 4), setup=True)
    finally:
        remove_spawn(ctx, npc)


def scenario_player_moment_stays_theirs(ctx):
    """Each player's own script takes only that player's controls and screen."""
    for player, other in (("", "client"), ("client", "")):
        try:
            ctx.player_script_call(player, "Game", "DisablePlayerControls", TAKE_CONTROLS)
            ctx.player_script_call(player, "ImageSpaceModifier", "Apply", [1.0], on=FADE_TO_BLACK_IMOD)
            until(ctx, f"[{player or 'host'}] loses controls and fades", lambda: ctx.screen(player),
                  lambda row: story.moment(row, True, ALL_CONTROLS, FADE_TO_BLACK_IMOD), 5)
            marker = ctx.screen_marker(player, other)
            check(ctx, f"[{other or 'host'}] keeps controls and screen", marker,
                  lambda row: story.moment(row, False, ALL_CONTROLS, FADE_TO_BLACK_IMOD))
            ctx.player_script_call(player, "ImageSpaceModifier", "Remove", [], on=FADE_TO_BLACK_IMOD)
            ctx.player_script_call(player, "Game", "EnablePlayerControls", GIVE_CONTROLS)
            controls(ctx, ALL_CONTROLS, player)
        finally:
            # Restore locally to keep a party give-back out of the next direction's moment.
            for game in GAMES.values():
                with cleanup(ctx):
                    ctx.player_script_call(game, "ImageSpaceModifier", "Remove", [], on=FADE_TO_BLACK_IMOD)
                with cleanup(ctx):
                    ctx.player_script_call(game, "Game", "EnablePlayerControls", GIVE_CONTROLS)


def controls(ctx, mask, *games):
    for game in games:
        until(ctx, f"[{game or 'host'}] controls are {mask:X}", lambda: ctx.screen(game),
              lambda row: story.controls(row, mask), 5)


def scenario_cutscene_controls_reach_party(ctx):
    """Both games give back the same controls. Disconnect the guest during a second cutscene."""
    taken = 0xFFFFFABE
    try:
        ctx.script_call("", "Game", "DisablePlayerControls", TAKE_CONTROLS)
        controls(ctx, taken, "", "client")
        ctx.script_call("", "Game", "EnablePlayerControls", GIVE_CONTROLS)
        controls(ctx, ALL_CONTROLS, "", "client")
        ctx.script_call("", "Game", "DisablePlayerControls", TAKE_CONTROLS)
        controls(ctx, taken, "client")
        ctx.disconnect_client()
        controls(ctx, ALL_CONTROLS, "client")
    finally:
        with cleanup(ctx):
            if ctx.game_state("client").get("online") is False:
                ctx.rejoin_client()
        with cleanup(ctx):
            ctx.script_call("", "Game", "EnablePlayerControls", GIVE_CONTROLS)
            controls(ctx, ALL_CONTROLS, "", "client")


def bleeding(ctx, game):
    reply = ctx.player_command(game, {"cmd": "graph_bool", "actor": 0x14, "names": ["IsBleedingOut"]})
    if reply.get("missing") != []:
        raise Inconclusive(f"[{game or 'host'}] unreadable IsBleedingOut")
    return (reply.get("values") or {}).get("IsBleedingOut")


def scenario_story_animation_event_reaches_guest(ctx):
    """A host script starts and stops bleed-out only on the guest's character."""
    check(ctx, "guest starts standing", bleeding(ctx, "client"),
          lambda value: expected(value, False, "bleeding"), setup=True)
    character = {"form": guest_character(ctx)}
    try:
        ctx.script_call("", "Debug", "SendAnimationEvent", [character, "BleedOutStart"])
        until(ctx, "guest takes BleedOutStart", lambda: bleeding(ctx, "client"),
              lambda value: expected(value, True, "bleeding"), 5)
        check(ctx, "host stays standing", bleeding(ctx, ""), lambda value: expected(value, False, "bleeding"))
    finally:
        with cleanup(ctx):
            ctx.script_call("", "Debug", "SendAnimationEvent", [character, "BleedOutStop"])
            until(ctx, "guest takes BleedOutStop", lambda: bleeding(ctx, "client"),
                  lambda value: expected(value, False, "bleeding"), 5)


def scenario_elder_scroll_vision_reaches_party(ctx):
    """MQ206 moves both players. The guest's mirrored MoveTo must not lead the party."""
    ctx.needs_quest(MQ206, "Alduin's Bane", "LateAfterElderKnowledge")
    host_mark, guest_mark = ctx.log_mark(""), ctx.log_mark("client")
    before = {name: ctx.my_position(name) for name in GAMES.values()}
    sample(ctx, "before the Elder Scroll vision", before)
    ctx.console_on("", "setstage MQ206 20")
    until(ctx, "host player moved", lambda: ctx.my_position(""), lambda pos: story.vision_move(pos, before[""]), 60)
    until(ctx, "guest ran the host's MoveTo", lambda: ctx.mirrored_here("client", guest_mark, "ObjectReference.MoveTo"),
          lambda ran: expected(ran, True, "mirrored MoveTo"), 30)
    until(ctx, "guest stands where the host went",
          lambda: dict(guest=ctx.my_position("client"), host=ctx.my_position("")), story.together, 60)
    led = [line["text"] for line in ctx.log_trail("", host_mark)[0] if "Party travel to" in line["text"]]
    check(ctx, "mirrored move did not lead the party", led, lambda lines: expected(lines, [], "party travel"))


def scene(ctx):
    return (ctx.player_snapshot("").get("ai_state") or {}).get("scene")


def packages(ctx):
    return {who: (ctx.player_snapshot(game).get("ai") or {}).get("running_package") for who, game in GAMES.items()}


def scenario_greybeards_scene_casts_party(ctx):
    """Follow MQ105's host scene package onto the guest and through release."""
    ctx.needs_quest(MQ105, "The Way of the Voice", "LateAfterDragonRising")
    ctx.console_on("", "setstage MQ105 270")
    until(ctx, "host scene casts the player", lambda: scene(ctx), lambda value: story.changed(value, 0), 60)
    until(ctx, "guest runs the host's player package", lambda: packages(ctx), story.scene_packages, 15)
    until(ctx, "host scene releases the player", lambda: scene(ctx), lambda value: expected(value, 0, "scene"), 180)
    until(ctx, "guest runs independently again", lambda: packages(ctx),
          lambda row: story.scene_packages(row, released=True), 15)


def wait_for_still_cameras(ctx):
    for game in GAMES.values():
        until(ctx, f"[{game or 'host'}] no shake yet", lambda: ctx.screen(game),
              lambda row: story.shake(row, False), 5, setup=True)


def image(ctx, game, form, seconds):
    return until(ctx, f"[{game or 'host'}] scene image {form:X} appears", lambda: ctx.screen(game),
                 lambda row: present(row.get("imods"), form, "image modifiers"), seconds)


def scenario_player_stage_cutscene_reaches_party(ctx):
    """A player's camera shake stays local. A stage that player's script sets affects both screens."""
    wait_for_still_cameras(ctx)
    try:
        ctx.player_script_call("", "Game", "ShakeCamera", [None, 0.5, 2.0])
        until(ctx, "host player's script shakes it", lambda: ctx.screen(""), lambda row: story.shake(row, True), 5)
        ctx.script_call("", "ImageSpaceModifier", "Apply", [1.0], on=FADE_TO_BLACK_IMOD)
        marker = image(ctx, "client", FADE_TO_BLACK_IMOD, 5)
        check(ctx, "guest does not share the player's shake", marker, lambda row: story.shake(row, False))
        ctx.script_call("", "ImageSpaceModifier", "Remove", [], on=FADE_TO_BLACK_IMOD)
        ctx.player_command("", {"cmd": "quest_allow_rerun", "quest": MONK_SCENE_QUEST})
        ctx.script_call("", "Quest", "Start", [], on=MONK_SCENE_QUEST)
        for game in GAMES.values():
            image(ctx, game, MONK_LOOP_IMOD, 10)
        ctx.player_script_call("", "Quest", "SetCurrentStageID", [200], on=MONK_SCENE_QUEST)
        for game in GAMES.values():
            image(ctx, game, MONK_OUTRO_IMOD, 5)
    finally:
        for imod in (FADE_TO_BLACK_IMOD, MONK_INTRO_IMOD, MONK_LOOP_IMOD, MONK_OUTRO_IMOD):
            with cleanup(ctx):
                ctx.script_call("", "ImageSpaceModifier", "Remove", [], on=imod)
        for game in GAMES.values():
            with cleanup(ctx):
                until(ctx, f"[{game or 'host'}] screen clears", lambda: ctx.screen(game),
                      lambda row: expected(row.get("imods"), [], "image modifiers"), 5)
        with cleanup(ctx):
            ctx.console_on("", "resetquest MG04MonkSceneQuest")
            ctx.client_quest_matches(MONK_SCENE_QUEST, "the monks' scene is reset")


def same_stone_question(host, guest, chooser):
    try:
        return not story.stone_question(dict(host=host, guest=guest), chooser, STONE_CANCEL)
    except Missing:
        return False


def scenario_story_box_host_answers(ctx):
    """The host cancels the shared Message.Show. Both movies close and the script receives Cancel."""
    chooser = ctx.player_command("host", {"cmd": "status"}).get("player_id")
    check(ctx, "host can answer", chooser, lambda value: inventory.equals(value, 1, "host player id"), setup=True)

    def questions():
        return {who: ctx.player_command(who, {"cmd": "question"}) for who in GAMES}

    until(ctx, "both games are clear of previous questions", questions, story.questions_clear, 5, setup=True)
    call = ctx.player_command("host", {"cmd": "papyrus_call", "class": "Message", "function": "Show",
                                       "self": STONE_MESSAGE, "args": [0.0] * 9}).get("id")
    until(ctx, "both games show the stone's question awaiting the host", questions,
          lambda row: story.stone_question(row, chooser, STONE_CANCEL), 10)
    ctx.presses_box_button("host", STONE_CANCEL)
    until(ctx, "both movies close and the host releases the wait", questions, story.questions_clear, 10)
    answer = wait_for_answer(ctx, "host", call, "the original Message.Show")
    check(ctx, "script received Cancel", answer, lambda value: story.answer(value, STONE_CANCEL))


def prepare_relief(ctx, copy):
    check(ctx, "host starts without the axe", ctx.item_count("", 0x14, VOLUNRUUD_AXE),
          lambda count: inventory.equals(count, 0, "host axes"), setup=True)
    check(ctx, "the relief starts empty", {who: ctx.ref_enabled(game, VOLUNRUUD_AXE_SHOWN)
                                           for who, game in GAMES.items()}, lambda row: world.both(row, False), setup=True)
    until(ctx, "door script holds the host's player",
          lambda: ctx.script_var("", VOLUNRUUD_DOOR, VOLUNRUUD_SCRIPT, "player"),
          lambda player: expected(player, 0x14, "stored player"), 10, setup=True)
    stage = ctx.quest_stage("", VOLUNRUUD_QUEST_ID)
    if type(stage) is not int:
        raise Inconclusive("missing Volunruud stage")
    if stage < 10:
        ctx.console_on("", f"setstage {VOLUNRUUD_QUEST} 10")
    until(ctx, f"{VOLUNRUUD_QUEST} is at stage 10", lambda: ctx.quest_stage("", VOLUNRUUD_QUEST_ID),
          lambda value: expected(value, 10, "stage"), 5, setup=True)
    ctx.console_on("client", f"player.additem {VOLUNRUUD_AXE:08X} 1")
    wait_count(ctx, "guest character holds the axe", "", copy, VOLUNRUUD_AXE, 1, 5, setup=True)
    for game in GAMES.values():
        ctx.place_before(game, VOLUNRUUD_DOOR, 200)


def scenario_relief_takes_client_relics(ctx):
    """The host door script uses the guest's axe. Both see it, only the guest sees the missing-sword box."""
    try:
        ctx.both_go(VOLUNRUUD_CELL)
        prepare_relief(ctx, ctx.client_on_host())
        ctx.activate_on("client", VOLUNRUUD_DOOR)
        wait_count(ctx, "guest gave up the axe", "client", 0x14, VOLUNRUUD_AXE, 0, 10)
        for who, game in GAMES.items():
            until(ctx, f"[{who}] axe stands in the relief", lambda: ctx.ref_enabled(game, VOLUNRUUD_AXE_SHOWN),
                  lambda enabled: expected(enabled, True, "axe enabled"), 5)
        until(ctx, "guest sees the missing-sword box", lambda: open_menus(ctx, "client"),
              lambda menus: inventory.menu_state(menus, "MessageBoxMenu", True), 5)
        check(ctx, "host sees no guest box", open_menus(ctx, ""),
              lambda menus: inventory.menu_state(menus, "MessageBoxMenu", False))
        ctx.close_message_box("client")
        check(ctx, "host still has no axe", ctx.item_count("", 0x14, VOLUNRUUD_AXE),
              lambda count: inventory.equals(count, 0, "host axes"))
    finally:
        for game in GAMES.values():
            with cleanup(ctx):
                if "MessageBoxMenu" in ctx.menus(game):
                    ctx.close_message_box(game)
        with cleanup(ctx):
            if count := count_now(ctx, "client", 0x14, VOLUNRUUD_AXE):
                ctx.console_on("client", f"player.removeitem {VOLUNRUUD_AXE:08X} {count}")
        with cleanup(ctx):
            if ctx.ref_enabled("", VOLUNRUUD_AXE_SHOWN):
                ctx.console_on("", f"{VOLUNRUUD_AXE_SHOWN:08X}.disable")
        with cleanup(ctx):
            ctx.script_var("", VOLUNRUUD_DOOR, VOLUNRUUD_SCRIPT, "relic01in", 0)
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def scenario_shrine_blesses_client(ctx):
    """Each player receives only the blessing of the shrine where they prayed."""
    def blessings():
        return {who: sorted(ctx.blessings(game)) for who, game in GAMES.items()}

    try:
        ctx.both_go(SHRINE_CELL)
        check(ctx, "both players start unblessed", blessings(),
              lambda row: story.blessings(row, {"host": [], "guest": []}), setup=True)
        for game, (shrine, blessing) in SHRINES.items():
            ctx.place_before(game, shrine, 150)
            ctx.activate_on(game, shrine)
            until(ctx, f"[{game or 'host'}] blessed by shrine {shrine:X}", lambda: sorted(ctx.blessings(game)),
                  lambda spells: present(spells, blessing, "blessings"), 5)
        wanted = {who: [SHRINES[game][1]] for who, game in GAMES.items()}
        check(ctx, "each player holds only their own blessing", blessings(), lambda row: story.blessings(row, wanted))
    finally:
        for game in GAMES.values():
            with cleanup(ctx):
                if ctx.blessings(game):
                    ctx.console_on(game, "player.dispelallspells")
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def scenario_vilkas_counts_client_hits(ctx):
    """Vilkas accepts three guest hits in the Companions' trial without taking the wrong-attacker branch."""
    try:
        ctx.console_on("", "resetquest C00VilkasTrainingQuest")
        ctx.console_on("", "setstage C00 20")
        until(ctx, "C00 is at stage 20", lambda: ctx.quest_stage("", C00_QUEST),
              lambda stage: expected(stage, 20, "C00"), 5, setup=True)
        vilkas = ctx.stage_host_npc(VILKAS)
        ctx.console_on("", "setstage C00VilkasTrainingQuest 10")
        until(ctx, "the trial fight starts", lambda: ctx.quest_stage("", VILKAS_TRAINING),
              lambda stage: expected(stage, 10, "trial"), 5, setup=True)
        full = ctx.host_npc_health(VILKAS)
        if type(full) not in (int, float):
            raise Inconclusive("no full health reading for Vilkas")
        ctx.give_sword("client")
        ctx.draw("client")
        for hit in range(1, 4):
            # Each hit knocks Vilkas back. He heals between hits.
            ctx.place_before("client", vilkas, MELEE_GAP)
            until(ctx, "Vilkas's health is full", lambda: ctx.host_npc_health(VILKAS),
                  lambda hp: [] if hp >= full else [f"health {hp}, expected at least {full}"], 5)
            ctx.attack("client")
            ctx.hit_lands(VILKAS, full, f"the guest's hit {hit}")
            check(ctx, f"Vilkas counts guest hit {hit}", ctx.quest_snapshot("", VILKAS_TRAINING), quests.trial)
        until(ctx, "the trial is passed", lambda: ctx.quest_snapshot("", VILKAS_TRAINING),
              lambda row: quests.trial(row, passed=True), 5)
    finally:
        with cleanup(ctx):
            ctx.release_host_npc(VILKAS)
        for command in (f"{VILKAS:X}.setfactionrank {VILKAS_HATE:X} -1", f"{VILKAS:X}.stopcombat",
                        f"{VILKAS:X}.restoreav health 1000", "resetquest C00VilkasTrainingQuest"):
            with cleanup(ctx):
                ctx.console_on("", command)
