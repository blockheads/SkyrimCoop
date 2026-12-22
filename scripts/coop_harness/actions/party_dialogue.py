"""The party's one conversation with a staged NPC, as each player sees it and takes part in it."""
from contextlib import contextmanager
from functools import partial

from .magic import frame
from . import dialogue, dialogue_mouse as mouse
from ..checks import dialogue as rules
from ..common import INSTANCE
from ..errors import cleanup
from ..evidence import check, sample, until

ANDURS, HULDA = "00013BA8", "00013BA3"
LONG_ANSWER = 2  # Andurs talks long enough after this row for a player to leave
SPEAKER = "speaker"


@contextmanager
def conversation(ctx, base, *, host_gap=110, guest_gap=110):
    """The host and the guest stand on opposite sides of a new NPC who is free to turn."""
    try:
        ctx.stage(dict(npcs=[dict(name=SPEAKER, base=base, frozen=False)],
                       players=dict(host=dict(near=SPEAKER, gap=host_gap, bearing=90),
                                    guest=dict(near=SPEAKER, gap=guest_gap, bearing=270))))
        yield Conversation(ctx, guest_gap)
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()
        with cleanup(ctx):
            ctx.unstage()


class Conversation:
    def __init__(self, ctx, guest_gap):
        self.ctx, self.guest_gap = ctx, guest_gap
        self.scales = {}

    def enter(self, who):
        """The player faces the NPC and presses Activate. It starts a conversation or joins the one under way."""
        self.ctx.talk(INSTANCE[who], SPEAKER)

    def leave(self, who):
        self.ctx.leave_dialogue(INSTANCE[who])

    def let_speaker_finish(self):
        self.ctx.wait_npc_quiet()

    def move_highlight(self, who, row):
        self.ctx.dialogue_highlight(INSTANCE[who], row)

    def press_down(self, who):
        self.ctx.dialogue_move(INSTANCE[who], "down")

    def hover(self, who, row):
        """The mouse rests on a row and highlights it on that player's own screen."""
        game = INSTANCE[who]
        if who not in self.scales:
            self.scales[who] = mouse.calibrate(self.ctx, game)
        mouse.hover(self.ctx, game, row, self.scales[who])

    def pick(self, who):
        """Press Activate once on the highlighted row."""
        dialogue.ready(self.ctx, who, 15)
        self.ctx.dialogue_mark()
        self.ctx.dialogue_press(INSTANCE[who])

    def pick_during_sweep(self, picker, *, sweeper):
        """One player runs the mouse down the list three times. The other presses Activate in the middle of it."""
        ctx = self.ctx
        ctx.wait_npc_quiet()
        ctx.dialogue_mark()
        ctx.together([partial(ctx.dialogue_sweep, INSTANCE[sweeper], rounds=3),
                      partial(ctx.dialogue_press_after_moves, INSTANCE[picker], INSTANCE[sweeper], moves=3)],
                     sync="start")

    def expect_one_line_said(self):
        self.ctx.expect_lines_said(count=1)

    def expect_picked_row_said(self):
        """The picker's highlight never followed the other mouse, and the NPC answers that row."""
        self.ctx.expect_said_pressed()

    def expect_highlight(self, *, host, guest):
        until(self.ctx, f"highlights reach host {host}, guest {guest}", lambda: dialogue.pair(self.ctx),
              lambda rows: rules.highlights(rows, dict(host=host, guest=guest)), 3)

    def expect_highlight_stays(self, frames, *, host, guest):
        """Every reading has to show these rows until both games have drawn this many frames."""
        rows = dict(host=host, guest=guest)
        start = {who: frame(self.ctx, who) for who in rows}
        label = f"highlights stay at {rows} for {frames} frames on both games"

        def read():
            states = dialogue.pair(self.ctx)
            if problems := rules.highlights(states, rows):
                sample(self.ctx, label, states, problems)
                raise self.ctx.failure(" | ".join(problems))
            return states

        until(self.ctx, label, read, lambda states: rules.held_frames(states, start, frames), 10)

    def expect_rendered(self, who, row):
        """The highlighted text on screen is that row's own."""
        options = self.ctx.dialogue(who).get("options")
        check(self.ctx, f"[{who}] the list has row {row}", options,
              lambda shown: [] if len(shown) > row else [f"only {len(shown)} options"])
        mouse.expect_rendered(self.ctx, INSTANCE[who], options[row])

    def expect_lists_agreed(self):
        """Both screens listed the same lines at every moment since the conversation began."""
        check(self.ctx, "both lists agreed all through", self.ctx.check_dialogue_trace(), list)

    def expect_faces(self, who):
        self.ctx.expect(SPEAKER, "faces", within=20.0, of=f"{who}_player", seconds=4.0)

    def expect_looks_at(self, who):
        self.ctx.expect(SPEAKER, "actor", value=f"{who}_player", field="ai_state.head_track", seconds=5.0)

    def guest_returns_to_speaker(self):
        """The joining guest arrived with the host. Put it back on its own side of the NPC."""
        self.ctx.refresh_handles()
        self.ctx.stage(dict(players=dict(guest=dict(near=SPEAKER, gap=self.guest_gap, bearing=270))))

    def guest_leaves_session_mid_line(self):
        """Once the host's NPC has begun its answer, the guest leaves and goes to its main menu."""
        self.ctx.voice_mark(SPEAKER)
        self.ctx.guest_leaves_to_main_menu()

    def guest_rejoins(self):
        self.ctx.joins_with_world("rejoins from the main menu")

    def expect_no_overlapping_lines(self):
        """The host's NPC was speaking as the guest left and never started a line over that one."""
        self.ctx.expect_no_line_layered()
