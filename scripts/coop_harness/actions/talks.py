"""One NPC and the two players who can talk to it. A step stays the same until the NPC answers a pick."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
from functools import cached_property

from . import dialogue as talk, dialogue_mouse as mouse
from .physics import place_before
from ..checks import dialogue as rules
from ..common import ACTIVATE_KEY, TAB_KEY
from ..errors import cleanup
from ..evidence import check, until

BESIDE, FAR = 110, 800
CLICKED_TEXT = "_root.DialogueMenu_mc.TopicListHolder.TextCopy_mc.textField.text"


class Talker:
    """One player, with the NPC's body on that player's game."""

    def __init__(self, ctx, who, body, speaker):
        self.ctx, self.who, self.body, self.speaker = ctx, who, body, speaker

    def stands_beside(self):
        place_before(self.ctx, self.who, self.body, BESIDE, bearing=90 if self.who == "host" else 270)

    def stands_far(self):
        place_before(self.ctx, self.who, self.body, FAR, bearing=90)

    def activates(self):
        self.ctx.activate_on(self.who, self.body)

    def talks(self):
        """Walk up and talk. The host's game runs the conversation, with its own menu closed unless it joined."""
        self.stands_beside()
        talk.activate(self.ctx, self.who, self.body)
        until(self.ctx, f"the host's game runs the conversation with {self.speaker.npc:08X}",
              lambda: self.ctx.dialogue("host"), lambda state: rules.underway(state, self.speaker.npc), 10)

    def expect_offered(self, topic):
        return talk.option(self.ctx, self.who, topic, self.speaker.LONGEST_LINE, shown=True)

    def expect_not_offered(self, topic):
        check(self.ctx, f"[{self.who}] {topic:X} is not offered", talk.wait_list(self.ctx, self.who),
              lambda state: rules.offered(state, topic, present=False))

    def picks(self, topic, info=None):
        """Move the highlight with W and S, then press E once."""
        self.expect_offered(topic)
        self.ctx.pick_with_keys(self.who, topic, info)

    def presses_activate(self):
        self.ctx.tap_key(self.who, ACTIVATE_KEY)

    def presses_tab(self):
        self.ctx.tap_key(self.who, TAB_KEY)

    def leaves(self):
        self.ctx.leave_dialogue(self.who)

    @cached_property
    def mouse_scale(self):
        """Measured once. Measuring takes the pointer off the list."""
        return mouse.calibrate(self.ctx, self.who)

    def sweeps_mouse(self, last):
        """Run the pointer over every row without stopping, then back to the line `last`."""
        for index in [*range(len(self.options())), self.row(last)[0]]:
            mouse.hover(self.ctx, self.who, index, self.mouse_scale, settle=False)

    def clicks(self, info):
        """Click a line the host refuses. Nothing answers it, so the menu keeps the clicked row's text."""
        self._click_shows(info, lambda text: text)

    def clicks_and_says(self, info):
        """Click this player's own line. The host's answer (HostDialogue::Reply) is the said line's plain text, and
        Menu.cpp's Answer writes it over the clicked row, so the player's name leaves it."""
        name = self.name()
        self._click_shows(info, lambda text: text.removesuffix(f" [{name}]"))

    def name(self):
        """This player's character name, as the host's game has it."""
        return check(self.ctx, f"[{self.who}] one character in the party",
                     [name for name, host in self.ctx.session_players("host").items() if host == (self.who == "host")],
                     lambda found: rules.expect("characters", len(found), 1), setup=True)[0]

    def _click_shows(self, info, settled):
        """Point at one line, see its own text highlighted, then click once and wait for the text the menu ends with."""
        index, option = self.row(info)
        mouse.hover(self.ctx, self.who, index, self.mouse_scale)
        mouse.expect_rendered(self.ctx, self.who, option)
        check(self.ctx, f"[{self.who}] this row has not been clicked before", self.clicked_text(),
              lambda text: rules.unclicked(text, option["text"]), setup=True)
        self.ctx.click(self.who)
        until(self.ctx, f"[{self.who}] the menu takes the click", self.clicked_text,
              lambda text: rules.expect("clicked text", text, settled(option["text"])), 3)

    def options(self):
        return check(self.ctx, f"[{self.who}] the list is readable", self.ctx.dialogue(self.who).get("options"),
                     lambda rows: [] if rows else ["empty list"])

    def row(self, info):
        rows = check(self.ctx, f"[{self.who}] lists INFO {info:X}", self.options(),
                     lambda rows: rules.lists_line(rows, info))
        return next((index, row) for index, row in enumerate(rows) if row["info"] == info)

    def clicked_text(self):
        return self.ctx.menu_var(self.who, "Dialogue Menu", CLICKED_TEXT)


class Speaker:
    """An NPC the host runs, its copy on the guest's game, and the conversation they share."""
    LONGEST_LINE = 30  # seconds before its list returns

    def __init__(self, ctx, npc, copy):
        self.ctx, self.npc, self.copy = ctx, npc, copy
        self.host, self.guest = Talker(ctx, "host", npc, self), Talker(ctx, "guest", copy, self)

    def mark_voices(self):
        """Every Speak call on the NPC and on its copy is counted from here."""
        self.ctx.voice_log_mark()

    def expect_copy_says_only_owner_lines(self):
        """Since the mark the copy said exactly its owner's lines, each a replay, and runs no AI of its own."""
        calls = self.ctx.voice_calls("guest", self.copy)
        # Split by replay: the evidence log keeps string keys only.
        guest = {kind: {name: n for (name, replayed), n in calls.items() if replayed is (kind == "replayed")}
                 for kind in ("replayed", "own")}
        row = dict(host=dict(self.ctx.voice_starts("", self.npc)), guest=guest,
                   running_package=(self.ctx.actor_on("guest", self.copy).get("ai") or {}).get("running_package"))
        check(self.ctx, "the copy says only its owner's lines and runs no AI", row, rules.copy_lines)

    def party_leaves(self):
        self.ctx.close_dialogues()
        talk.regain_input(self.ctx, "both players can play on after the conversation")

    def expect_heard_by_both(self):
        talk.wait_voice(self.ctx, "host", self.npc, playing=True, seconds=10)
        talk.wait_voice(self.ctx, "guest", self.copy, playing=True, seconds=5)

    def expect_same_subtitle(self):
        def subtitle(who, body):
            return self.ctx.actor_on(who, body).get("mod", {}).get("subtitle")

        text = until(self.ctx, "the host reads a subtitle", lambda: subtitle("host", self.npc),
                     lambda value: [] if value else ["empty subtitle"], 5)
        until(self.ctx, "the guest reads the same subtitle", lambda: subtitle("guest", self.copy),
              lambda value: rules.expect("subtitle", value, text), 5)

    def expect_line_ends(self):
        talk.wait_voice(self.ctx, "host", self.npc, playing=False, seconds=self.LONGEST_LINE)
        talk.wait_voice(self.ctx, "guest", self.copy, playing=False, seconds=5)

    def expect_says(self, info):
        talk.says(self.ctx, info)

    def expect_same_list(self):
        return talk.shared_options(self.ctx, f"from {self.npc:08X}")["host"]

    def wait_for_both_to_choose(self):
        """Both menus take a pick, and keep taking one after the end of the line closes them for a moment."""
        until(self.ctx, "both menus take a pick", lambda: talk.pair(self.ctx), rules.both_ready, self.LONGEST_LINE)
        self.ctx.wait_npc_quiet()
        return self.expect_same_list()

    def step(self):
        """The step both games are at now, to compare with the one after an input."""
        return check(self.ctx, "the conversation's current step", self.ctx.dialogue("host").get("shared"),
                     rules.current_turn)

    def expect_winner(self, before, requested):
        """The NPC answers exactly one request, for the player who made it. Returns the step that won."""
        def read():
            return dict(host=self.ctx.dialogue("host"), before=before, requested=requested)

        def problems(row):
            return rules.winning(row["host"], row["before"], row["requested"])

        # An extra answer or another conversation ends the wait. The check then judges that reading.
        row = until(self.ctx, f"{self.npc:08X} answers one request", read,
                    lambda row: [] if rules.overshot(row["host"], before, 1) else problems(row), 10)
        check(self.ctx, "the answer is one player's own line, one step later", row, problems)
        return row["host"]["shared"]

    def expect_both_can_choose(self, before, *, steps, seconds):
        """Both players get the same usable list, `steps` answers after `before`."""
        def settled(rows):
            if any(rules.overshot(state, before, steps) for state in rows.values()):
                return []
            return rules.restored(rows, before, steps)

        rows = until(self.ctx, "both lists settle", lambda: talk.pair(self.ctx), settled, seconds)
        check(self.ctx, f"both players can choose, {steps} steps later", rows,
              lambda row: rules.restored(row, before, steps))

    @contextmanager
    def expect_refused(self, talker):
        """The pick says nothing. Only that player is told why, and both lists stay usable at the same step."""
        self.wait_for_both_to_choose()
        before, earlier = self.step(), self.chats()
        yield
        until(self.ctx, f"only the {talker.who} is told the line is another player's", self.chats,
              lambda chats: rules.refused(chats, earlier, talker.who), 5)
        self.expect_both_can_choose(before, steps=0, seconds=10)

    def chats(self):
        return {who: self.ctx.chat(who) for who in ("host", "guest")}

    def guest_player(self):
        """The guest's number and character name in the session."""
        number = check(self.ctx, "the guest's player number",
                       self.ctx.player_command("guest", {"cmd": "status"}).get("player_id"), rules.guest_number,
                       setup=True)
        names = check(self.ctx, "one guest in the party",
                      [name for name, host in self.ctx.session_players("host").items() if not host],
                      lambda found: rules.expect("guests", len(found), 1), setup=True)
        return number, names[0]


def click_together(choices):
    """Each player's pointer waits on its line before both buttons go down, the guest's as a double click."""
    targets = [(talker, mouse.target(talker.ctx, talker.who, talker.row(info)[0], talker.mouse_scale)["point"], clicks)
               for talker, info, clicks in choices]
    with ThreadPoolExecutor(max_workers=len(targets)) as pool:
        for result in [pool.submit(click_at, *target) for target in targets]:
            result.result()


def click_at(talker, point, clicks):
    talker.ctx.move_cursor(talker.who, point)
    talker.ctx.held_a_frame(talker.who)
    for _ in range(clicks):
        talker.ctx.click(talker.who)


@contextmanager
def speaker(ctx, base, kind=Speaker):
    """A fresh NPC on the stage. Everyone leaves the conversation before it goes."""
    npc, _, copy = ctx.spawn_host_npc(base, restrained=True)
    try:
        yield kind(ctx, npc, copy)
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
        with cleanup(ctx):
            ctx.remove_host_npc(npc)
