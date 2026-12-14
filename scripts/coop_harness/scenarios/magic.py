"""Spell visuals, owner-only transformations and a single load-door activation."""
from ..actions.magic import event, event_mark, frame, reading, script_frames, selected, status
from ..checks import magic as spells
from ..checks.combat import expected, frames, ids, require
from ..common import (
    BEAST_FORM, CHARITY_SHADER, COMPANIONS_HOUSEKEEPING, FLAMES, GIFT_OF_CHARITY,
    HOME_CELL, INN, LYDIA, PLAYER_WEREWOLF_FACTION, PLAYER_WEREWOLF_QUEST, SPELL_GAP,
    VILKAS, WEREWOLF_BEAST_RACE, WEREWOLF_CHANGE_EFFECT, WEREWOLF_TRANSFORM_VISUAL,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, until


def scenario_burning_shows_on_copy(ctx):
    """Flames light the host NPC and its copy. Both fires go out after release."""
    npc, _, copy = ctx.spawn_host_npc(LYDIA, restrained=True)
    ctx.give_spell("client", FLAMES)
    ctx.place_before("client", copy, SPELL_GAP)
    ctx.draw("client")
    try:
        ctx.cast_spell("client", copy, FLAMES)
        burning = until(ctx, "[host] the NPC burns", lambda: ctx.host_world(npc).get("visuals"), spells.visuals, 3)
        until(ctx, "[guest] the copy shows the same fire", lambda: ctx.actor_snapshot("client", copy).get("visuals"),
              lambda seen: spells.visuals(seen, burning), 3)
    finally:
        with cleanup(ctx):
            ctx.stop_casting("client")
    for game, actor, seconds in (("", npc, 10), ("client", copy, 3)):
        until(ctx, f"[{game or 'host'}] the burning ends", lambda: ctx.actor_snapshot(game, actor).get("visuals"),
              lambda seen: spells.visuals(seen, burning, ended=True), seconds)
    ctx.hold()


def scenario_copy_flashes_one_shot_effects(ctx):
    """The one-shot shader ends on both games while the blessing continues on Vilkas."""
    try:
        ctx.stage_host_npc(VILKAS)
        session = ctx.host_npc_state(VILKAS).get("session_id")
        if type(session) is not int or session < 0:
            raise Inconclusive("Vilkas has no session ID")
        copy = ctx.copy_of("client", session)
        ctx.console_on("", f"{VILKAS:X}.cast {GIFT_OF_CHARITY:08X} {VILKAS:X} left")
        for ended, seconds in ((False, 3), (True, 15)):
            for game, actor in (("", VILKAS), ("client", copy)):
                until(ctx, f"[{game or 'host'}] Vilkas's flash {'ends' if ended else 'appears'}",
                      lambda: (ctx.actor_snapshot(game, actor).get("mod") or {}).get("visuals_shown"),
                      lambda seen: spells.visuals(seen, [CHARITY_SHADER], ended=ended), seconds)
        check(ctx, "[host] the blessing outlasts its flash", ctx.host_world(VILKAS).get("effects"),
              lambda effects: spells.visuals(spells.active_spells(effects), [GIFT_OF_CHARITY]))
    finally:
        with cleanup(ctx):
            ctx.console_on("", f"{VILKAS:X}.dispelallspells")
        with cleanup(ctx):
            ctx.release_host_npc(VILKAS)


def scenario_client_beast_form_stays_client(ctx):
    """The guest's change starts its own quest. Only the copy changes on the host."""
    host = ctx.race_of("", 0x14)
    if type(host) is not int or not host:
        raise Inconclusive("missing host race before Beast Form")
    prepare_change(ctx, "client")
    try:
        selected(ctx, "client", BEAST_FORM, "[guest] Beast Form is the selected power")
        since = event_mark(ctx, "client")
        ctx.tap("client", "shout")
        watch_change(ctx, since)
        wait_for_race(ctx, "client", WEREWOLF_BEAST_RACE, 10)
        wait_for_race(ctx, "", WEREWOLF_BEAST_RACE, 20, copy=True)
        check(ctx, "[host] the guest's change stayed personal",
              dict(race=ctx.race_of("", 0x14), running=quest_running(ctx, "")),
              lambda row: spells.host_unchanged(row, host))
    finally:
        with cleanup(ctx):
            change_back(ctx, "client")
        with cleanup(ctx):
            ctx.console_on("client", f"player.removespell {BEAST_FORM:X}")


def scenario_host_beast_form_stays_host(ctx):
    """The host joins the werewolf faction. Its guest sees the change and stays out."""
    original = prepare_change(ctx, "")
    try:
        selected(ctx, "", BEAST_FORM, "[host] Beast Form is the selected power")
        ctx.tap("", "shout")
        wait_for_race(ctx, "", WEREWOLF_BEAST_RACE, 30)
        wait_for_race(ctx, "client", WEREWOLF_BEAST_RACE, 20, copy=True)
        until(ctx, "[host] its player is in the werewolf faction",
              lambda: werewolf_rank(ctx, ""), lambda rank: spells.faction(rank, True), 10)
        advance(ctx, ("",), "two seconds for any share to arrive")
        check(ctx, "[guest] the guest stays out of the host's faction",
              werewolf_rank(ctx, "client"), lambda rank: spells.faction(rank, False))
    finally:
        with cleanup(ctx):
            change_back(ctx, "", original)
        with cleanup(ctx):
            ctx.console_on("", f"player.removespell {BEAST_FORM:X}")
        with cleanup(ctx):
            ctx.console_on("client", f"player.removefromfaction {PLAYER_WEREWOLF_FACTION:X}")


def werewolf_rank(ctx, game):
    return reading(ctx, game, "faction_rank", actor=0x14, faction=PLAYER_WEREWOLF_FACTION).get("result")


def quest_running(ctx, game):
    flags = reading(ctx, game, "quest", quest=PLAYER_WEREWOLF_QUEST).get("flags")
    if type(flags) is not int:
        raise Inconclusive(f"[{game or 'host'}] missing werewolf quest flags")
    return bool(flags & 1)


def prepare_change(ctx, game):
    if quest_running(ctx, game):
        raise Inconclusive(f"[{game or 'host'}] PlayerWerewolfQuest already runs")
    virgin = ctx.script_var(game, COMPANIONS_HOUSEKEEPING, "CompanionsHousekeepingScript", "PlayerIsWerewolfVirgin", 0)
    if virgin != 0:
        raise Inconclusive(f"[{game or 'host'}] PlayerIsWerewolfVirgin is {virgin!r}")
    original = ctx.prepare_beast_form(game)
    ctx.console_on(game, f"player.addspell {BEAST_FORM:X}")
    ctx.console_on(game, f"player.equipspell {BEAST_FORM:X} voice")
    return original


def watch_change(ctx, since):
    event(ctx, "client", since, "[guest] the change effect starts", "magic_effect_apply",
          effect=WEREWOLF_CHANGE_EFFECT, target=0x14)
    event(ctx, "client", since, "[guest] PlayerWerewolfQuest starts", "quest_start", quest=PLAYER_WEREWOLF_QUEST)
    event(ctx, "client", since, "[guest] the transform visual starts", "magic_effect_apply",
          effect=WEREWOLF_TRANSFORM_VISUAL, target=0x14)
    until(ctx, "[guest] PlayerWerewolfQuest reaches the shift",
          lambda: reading(ctx, "client", "quest", quest=PLAYER_WEREWOLF_QUEST).get("current_stage"),
          lambda stage: [] if require(stage, "quest stage", int) >= 1 else [f"stage {stage}, expected at least 1"], 15)


def wait_for_race(ctx, game, race, seconds, *, copy=False, changed=False):
    def read():
        row = status(ctx, game)
        form = ctx.other_player(row.get("actors") or {}) if copy else 0x14
        actor = (row.get("world") or {}).get(str(form)) or {}
        return dict(form=form, race=(actor.get("identity") or {}).get("race"))

    until(ctx, f"[{game or 'host'}] {'copy' if copy else 'player'} {'leaves' if changed else 'shows'} race {race:X}",
          read, lambda row: spells.race(row["race"], race, changed=changed), seconds)


def advance(ctx, games, label):
    before = {g: frame(ctx, g) for g in games}
    until(ctx, label, lambda: {g: frame(ctx, g) for g in games},
          lambda now: [f"[{g or 'host'}] {p}" for g in games for p in frames(now[g], before[g], 121)], 10)


def change_back(ctx, game, original=None):
    if not quest_running(ctx, game):
        return
    # Its delayed SetStage(1) could change the player again after an early revert.
    script = "WerewolfTransformVisual"
    until(ctx, f"[{game or 'host'}] the transform visual's script is done",
          lambda: script_frames(ctx.game(game), script), lambda row: spells.script_finished(row, script), 20)
    ctx.console_on(game, f"setstage {PLAYER_WEREWOLF_QUEST:X} 100")
    wait_for_race(ctx, game, WEREWOLF_BEAST_RACE, 30, changed=True)
    until(ctx, f"[{game or 'host'}] PlayerWerewolfQuest shuts down", lambda: quest_running(ctx, game),
          lambda running: expected(running, False, "quest running"), 30)
    if game:
        wait_for_race(ctx, "", WEREWOLF_BEAST_RACE, 30, copy=True, changed=True)
    else:
        wait_for_race(ctx, "client", original, 30, copy=True)
        advance(ctx, ("", "client"), "both games keep updating after the race/graph transition")


def scenario_load_door_not_replayed(ctx):
    """The guest leaves the inn. The host suppresses replay and follows via the tether."""
    try:
        ctx.both_go(INN)
        doors = [o["id"] for o in ctx.cell_objects("").values() if o["load_door"]]
        if not doors:
            raise Inconclusive(f"no load door in {INN}")
        door = doors[0]
        log_file = ctx.plugin_log("")
        try:
            start = log_file.stat().st_size
        except OSError as error:
            raise Inconclusive(f"host log unavailable before activation: {error}") from error

        ctx.activate_on("client", door)
        log_shows(ctx, log_file, start, f"Load door {door:X} not replayed", 10)
        until(ctx, "[guest] the guest went out through the door", lambda: list(ctx.cell_objects("client")),
              lambda objects: [] if door not in ids(objects, "cell references") else [f"inn door {door:X} still present"], 30)
        log_shows(ctx, log_file, start, "Party travel: following", 30)
        ctx.players_together("outside the inn")
    finally:
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


def log_shows(ctx, log_file, start, text, seconds):
    def read():
        try:
            data = log_file.read_bytes()
        except OSError as error:
            raise Inconclusive(f"host log unavailable: {error}") from error
        if len(data) < start:
            raise Inconclusive("host log rotated during activation")
        lines = data[start:].decode(errors="replace").splitlines()
        if not lines:
            raise Inconclusive("no host log observations since activation")
        line = next((line for line in lines if text in line), lines[-1][-240:])
        return dict(offset=start, end=len(data), line=line)

    until(ctx, f"[host] {text}", read, lambda row: spells.door_log(row, text), seconds)
