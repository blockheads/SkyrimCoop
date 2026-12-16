"""A player's change into a werewolf and back."""
from contextlib import contextmanager

from .magic import event, event_mark, frame, reading, script_frames, selected, status
from ..checks import magic as spells
from ..checks.combat import expected, frames, require
from ..common import (
    BEAST_FORM, COMPANIONS_HOUSEKEEPING, INSTANCE, PLAYER_WEREWOLF_FACTION, PLAYER_WEREWOLF_QUEST, WEREWOLF_BEAST_RACE,
    WEREWOLF_CHANGE_EFFECT, WEREWOLF_TRANSFORM_VISUAL,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, until


class BeastForm:
    """One player's change into a werewolf and back. The other player only sees it."""

    def __init__(self, ctx, who, races):
        self.ctx, self.who, self.races = ctx, who, races
        self.other = "guest" if who == "host" else "host"
        self.since = None

    def uses_power(self):
        self.since = event_mark(self.ctx, INSTANCE[self.who])
        self.ctx.tap(INSTANCE[self.who], "shout")

    def expect_werewolf_on_both(self):
        watch_change(self.ctx, INSTANCE[self.who], self.since)
        wait_for_race(self.ctx, INSTANCE[self.who], WEREWOLF_BEAST_RACE, 30)
        wait_for_race(self.ctx, INSTANCE[self.other], WEREWOLF_BEAST_RACE, 20, copy=True)
        until(self.ctx, f"the {self.who} is in the werewolf faction", lambda: werewolf_rank(self.ctx, INSTANCE[self.who]),
              lambda rank: spells.faction(rank, True), 10)

    def expect_other_player_unchanged(self):
        advance(self.ctx, ("", "client"), "two seconds for any share of the change to arrive")
        game = INSTANCE[self.other]
        check(self.ctx, f"the {self.other} kept its race, its quest and its factions",
              dict(race=self.ctx.race_of(game, 0x14), running=quest_running(self.ctx, game),
                   rank=werewolf_rank(self.ctx, game)),
              lambda row: spells.untouched(row, self.races[self.other]))

    def turns_back(self):
        change_back(self.ctx, INSTANCE[self.who])

    def expect_human_on_both(self):
        for game, copy in ((INSTANCE[self.who], False), (INSTANCE[self.other], True)):
            wait_for_race(self.ctx, game, self.races[self.who], 30, copy=copy)
        advance(self.ctx, ("", "client"), "both games keep updating after the race and graph transition")


@contextmanager
def beast_form(ctx, who):
    """The player knows Beast Form and has it ready on the shout key."""
    game = INSTANCE[who]
    races = {name: ctx.race_of(key, 0x14) for name, key in INSTANCE.items()}
    check(ctx, "two human players", races, lambda row: spells.humans(row, WEREWOLF_BEAST_RACE), setup=True)
    prepare_change(ctx, game)
    change = BeastForm(ctx, who, races)
    try:
        selected(ctx, game, BEAST_FORM, f"Beast Form is the {who}'s selected power")
        yield change
    finally:
        with cleanup(ctx):
            change.turns_back()
        with cleanup(ctx):
            ctx.console_on(who, f"player.removespell {BEAST_FORM:X}")
        for name in INSTANCE:
            with cleanup(ctx):
                ctx.console_on(name, f"player.removefromfaction {PLAYER_WEREWOLF_FACTION:X}")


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
    ctx.prepare_beast_form(game)
    ctx.console_on(game, f"player.addspell {BEAST_FORM:X}")
    ctx.console_on(game, f"player.equipspell {BEAST_FORM:X} voice")


def watch_change(ctx, game, since):
    who = f"[{'guest' if game else 'host'}]"
    event(ctx, game, since, f"{who} the change effect starts", "magic_effect_apply",
          effect=WEREWOLF_CHANGE_EFFECT, target=0x14)
    event(ctx, game, since, f"{who} PlayerWerewolfQuest starts", "quest_start", quest=PLAYER_WEREWOLF_QUEST)
    event(ctx, game, since, f"{who} the transform visual starts", "magic_effect_apply",
          effect=WEREWOLF_TRANSFORM_VISUAL, target=0x14)
    until(ctx, f"{who} PlayerWerewolfQuest reaches the shift",
          lambda: reading(ctx, game, "quest", quest=PLAYER_WEREWOLF_QUEST).get("current_stage"),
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


def change_back(ctx, game):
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
