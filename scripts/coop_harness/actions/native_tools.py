"""Chat, its developer commands and the guest's console in a fresh QASmoke visit."""
from time import monotonic
from uuid import uuid4

from . import expectations, pickup, population
from .dialogue import frame, input_state
from .interface import _held, _wait_input, wait_chat
from .inventory import placed_refs
from .magic import reading
from ..checks import combat, dialogue, interface, story, tools
from ..checks.pickup import PLAYERS
from ..checks.population import players
from ..common import ESCAPE_KEY, FORM_DISABLED, HOME_CELL, SMALL_CHEST, UP_KEY, WOLF
from ..errors import Inconclusive
from ..evidence import check, sample, until
from ..utilities import log

DRAFT = "wow"
CHEESE_WHEEL = 0x64B33
RAIN = 0xC821F


def connect_in_qasmoke(ctx):
    population.fresh(ctx, HOME_CELL)
    pickup.connect(ctx)
    population.census(ctx, "both player copies ready before commands",
                      lambda h, g: players(h, g, 1, 2), timeout=15, setup=True)


def release_in_chat(ctx, who):
    """Walk into a draft and let go of W there, then give the line up. Nothing typed may move the player."""
    # The join's fade swallows the one press the harness sends. A keyboard repeats it, so a player walks on.
    _wait_input(ctx, who, "the join's fade is over", setup=True)
    start = ctx.player_rests(who)
    with _held(ctx, who, UP_KEY):
        until(ctx, f"[{who}] walking before Enter", lambda: ctx.my_position(who),
              lambda at: combat.moved(at, start, 5), 3, setup=True)
        ctx.open_chat(who)
    released = ctx.my_position(who)
    ctx.type_text(who, DRAFT)
    wait_chat(ctx, who, draft=DRAFT)
    resting = ctx.player_rests(who, timeout=3)
    ctx.tap_key(who, ESCAPE_KEY)
    closed = wait_chat(ctx, who, open=False)
    after = ctx.player_rests(who, timeout=3)
    check(ctx, f"[{who}] stopped and takes input after Escape",
          dict(released=released, resting=resting, after=after, input=input_state(ctx, who)), tools.stopped)
    log(f"[{who}] released W in chat at {released}, stopped at {resting} and stayed at {after} after Escape")
    return closed


def expect_draft_gone(ctx, closed):
    check(ctx, "Escape discarded the draft", closed.get("lines"), lambda lines: interface.abandoned(lines, DRAFT))


def say_to_party(ctx, who, text):
    """Both players read the line under the speaker's name, and never the draft given up before it."""
    name = character_name(ctx, who)
    before = ctx.my_position(who)
    ctx.say(who, text)
    check(ctx, f"[{who}] stood still while typing", dict(before=before, after=ctx.my_position(who)),
          interface.typed_in_place)

    def lines():
        shown = ctx.chat(viewer)["lines"]
        if shown is not None and (problems := interface.abandoned(shown, DRAFT)):
            sample(ctx, f"[{viewer}] no abandoned line", shown, problems)
            raise ctx.failure(f"[{viewer}] " + " | ".join(problems))
        return shown

    for viewer in PLAYERS:
        until(ctx, f"[{viewer}] shows {name}'s line", lines, lambda rows: interface.delivery(rows, name, text), 5)


def character_name(ctx, who):
    name = ctx.player_record(who).get("name")
    if not isinstance(name, str) or not name:
        raise Inconclusive(f"[{who}] missing player name")
    return name


def guest_chat_marker(ctx):
    """The host has received everything the guest sent before this line on the reliable channel."""
    name = character_name(ctx, "guest")
    text = "marker " + uuid4().hex[:16]
    ctx.say("guest", text)
    deadline = monotonic() + 5
    until(ctx, "[host] sees the guest's chat marker", lambda: ctx.chat("host")["lines"],
          lambda lines: interface.delivery(lines, name, text), 5)
    # Chat can be visible before another handler applies the same frame's requests.
    seen = frame(ctx, "host")
    until(ctx, f"[host] advances past chat frame {seen}", lambda: frame(ctx, "host"),
          lambda now: [] if now > seen else [f"still at frame {now}"], max(0, deadline - monotonic()))


def command(ctx, who, text):
    """Type a chat command. Both players read once who used it."""
    expected = f"{character_name(ctx, who)} used {text}."
    ctx.say(who, text)
    for viewer in PLAYERS:
        until(ctx, f"[{viewer}] one system line for {expected}",
              lambda viewer=viewer: dict(expected=expected, lines=ctx.system_chat(viewer)), tools.notice, 5)


def set_time(ctx):
    now = ctx.calendar("host").get("hour")
    if type(now) not in (int, float) or not 0 <= now < 24:
        raise Inconclusive(f"unreadable host hour {now!r}")
    hour = (int(now) + 1) % 24
    command(ctx, "host", f"/settime {hour} 30")
    until(ctx, "both clocks reach the host's chosen time",
          lambda: {who: ctx.calendar(who).get("hour") for who in PLAYERS},
          lambda pair: dialogue.hours(pair, hour + 0.5), 10)


def make_it_rain(ctx, who):
    command(ctx, who, "/weather rain")
    until(ctx, "both games hold the rain", ctx.weather_given, lambda row: tools.weather(row, RAIN), 10)


class NewActors:
    """Every NPC placed since this was made: one on the host, with exactly one rendered copy on the guest."""

    def __init__(self, ctx):
        self.ctx = ctx
        rows = population.census(ctx, "NPCs before placing more", lambda h, g: [], setup=True)
        self.before = {who: {actor["form"] for actor in row["actors"]} for who, row in rows.items()}

    def expect(self, count):
        rows = population.census(self.ctx, f"{count} new NPCs, each with exactly one rendered guest copy",
                                 lambda h, g: tools.spawn_problems(h, g, self.before, count))
        return tools.added(rows["host"]["actors"], self.before["host"])

    def expect_wolves(self, count):
        """/spawn picks a leveled wolf, so one of another base has to come from a wolf's template."""
        rows, wolf = [], int(WOLF, 16)
        for actor in self.expect(count):
            row = dict(form=actor["form"], base=actor["base"])
            if actor["base"] != wolf:
                row["templates"] = reading(self.ctx, "host", "npc_templates", actor=actor["form"]).get("forms")
            rows.append(row)
        check(self.ctx, "all spawned actors are wolves", rows, lambda rows: tools.wolves(rows, wolf))


def guest_console_teaches(ctx, word):
    """The guest learns and unlocks the word. The host has neither once the command could have reached it."""
    check(ctx, "nobody knows the word yet", words(ctx, word), lambda rows: tools.knows(rows, host=False, guest=False),
          setup=True)
    ctx.console_on("guest", f"player.teachword {word:X}")
    ctx.console_on("guest", f"player.unlockword {word:X}")
    until(ctx, "the guest alone knows the word", lambda: words(ctx, word),
          lambda rows: tools.knows(rows, host=False, guest=True), 5)
    start = frame(ctx, "host")
    until(ctx, "[host] 60 frames run", lambda: frame(ctx, "host"),
          lambda now: story.frame_progress(now, start), 5)
    check(ctx, "the guest alone still knows the word", words(ctx, word),
          lambda rows: tools.knows(rows, host=False, guest=True))


def words(ctx, word):
    return {who: ctx.word_state(who, word) for who in PLAYERS}


def guest_console_places_cheese(ctx):
    before = {who: set(placed_refs(ctx, who, CHEESE_WHEEL)) for who in PLAYERS}
    ctx.console_on("guest", f"player.placeatme {CHEESE_WHEEL:X} 1")
    until(ctx, "one new cheese wheel in each game",
          lambda: {who: placed_refs(ctx, who, CHEESE_WHEEL, before[who]) for who in PLAYERS}, tools.one_each, 5)


def guest_console_places_npc(ctx, base):
    """The host gets the NPC and runs it. The guest only ever shows its copy."""
    placed = NewActors(ctx)
    ctx.console_on("guest", f"player.placeatme {base} 1")
    placed.expect(1)
    ctx.find("Lydia", "lydia")
    ctx.expect_no_guest_npcs(2)


def guest_console_disables_chest(ctx):
    ctx.console_on("guest", f"{SMALL_CHEST:X}.disable")
    until(ctx, "the chest is disabled in both games",
          lambda: {who: ctx.world_state(who, [SMALL_CHEST]).get(SMALL_CHEST) for who in PLAYERS},
          lambda rows: tools.disabled(rows, FORM_DISABLED), 5)


def expect_worlds_agree(ctx):
    expectations.agreement(ctx, "all")
