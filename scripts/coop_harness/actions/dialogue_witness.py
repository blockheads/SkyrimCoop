"""Lydia in fresh Riverwood games, with the guest talking to her and the host free to walk about."""
from contextlib import contextmanager
import math

from .magic import frame
from . import combat, dialogue as talk, dialogue_mouse, native_followers, pickup, population
from .talks import Speaker
from ..checks import Missing, dialogue as rules
from ..checks.dialogue import bearing, gap
from ..checks.population import follows, one, representative
from ..common import CREATED_ID, LYDIA
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from ..utilities import log


class Witnessed(Speaker):
    def __init__(self, ctx, npc, copy):
        super().__init__(ctx, npc["form"], copy)
        self.subject, self.position = npc["subject"], npc["position"]
        self.visitor, self.guest_name = self.guest_player()
        self.before = self.turn = self.start = self.choices = None

    def host_view(self):
        return self.ctx.dialogue("host").get("viewer")

    def host_faces_her(self):
        """First person, looking straight at Lydia, so any turn towards her shows."""
        first = self.host_view()
        if not first or type(first.get("first_person")) is not bool:
            raise Inconclusive("missing host camera before dialogue")
        if not first["first_person"]:
            self.ctx.key_on("host", "f")
            first = until(self.ctx, "the host is in first person", self.host_view,
                          lambda view: rules.expect("first person", view.get("first_person"), True), 5, setup=True)
        try:
            heading = bearing(rules.position(first.get("position")), rules.position(self.position))
        except Missing as error:
            raise Inconclusive(f"facing Lydia: {error}") from error
        self.ctx.console_on("host", f"player.setangle z {math.degrees(heading) % 360:.2f}")
        self.before = until(self.ctx, "the host faces Lydia before the guest talks", self.host_view,
                            lambda view: rules.faced(view, heading), 5, setup=True)

    def together(self, joined, step=None):
        label = "both players are in the conversation" if joined else "only the guest is in the conversation"
        rows = until(self.ctx, label, lambda: talk.pair(self.ctx),
                     lambda row: rules.together(row, self.npc, self.copy, self.subject, self.visitor, joined), 15)
        if step is None:
            self.choices = rules.guest_choices(rows["guest"], self.guest_name)
        else:
            check(self.ctx, "the conversation is still at that step with the same choices", rows,
                  lambda pair: rules.same_choices(pair, step, self.choices, self.guest_name))
        return rows["host"]

    def expect_started_by_guest_alone(self):
        """The guest is in the conversation. The host was not moved or turned for it."""
        host = self.together(False)
        self.turn, self.start = host["shared"], host["viewer"]
        check(self.ctx, "starting dialogue leaves the host in place", self.start,
              lambda view: rules.stationary(self.before, view))

    def expect_only_guest_talking(self):
        return self.together(False, self.turn)

    def expect_both_talking(self):
        self.together(True, self.turn)
        until(self.ctx, "both players see the same choices",
              lambda: {who: dialogue_mouse.rows(self.ctx, who) for who in ("host", "guest")},
              lambda rows: rules.visible_choices(rows, self.choices, self.guest_name), 5)

    def expect_host_free(self):
        """The host's look and menu stay its own while the conversation waits at its step."""
        host = self.ctx.dialogue("host")
        problems = rules.free_look(host, self.turn) or rules.same_step(host["shared"], self.turn)
        if problems:
            sample(self.ctx, "the host lost its free look or the step moved on", host, problems)
            raise self.ctx.failure("the host keeps its free look: " + " | ".join(problems))
        return host

    def host_turns_away(self):
        """Turn by mouse until the host has its back to Lydia. Every reading has to leave the host free."""
        label = "the mouse turns the host over 150 degrees away from Lydia"

        def move():
            try:
                view = self.expect_host_free()["viewer"]
                differences = rules.turned(view, self.start)
            except Missing as error:
                raise Inconclusive(f"{label}: {error}") from error
            sample(self.ctx, label, view, differences)
            if not differences:
                return view
            self.ctx.player_command("host", {"cmd": "mouse", "dx": 90, "dy": 0})

        self.ctx.wait_for(label, move, 12)

    def host_walks_away(self):
        self.ctx.hold_key("host", "w", 1.5)
        view = check(self.ctx, "the host walks clear of Lydia", self.expect_only_guest_talking()["viewer"],
                     lambda row: rules.walked_clear(row, self.start))
        log(f"the host walked from {gap(self.start):.0f} to {gap(view):.0f} units from Lydia")

    def expect_waits_for_guest(self):
        """The conversation stays at its step for 600 frames with the host out of talking range."""
        start = frame(self.ctx, "host")
        until(self.ctx, "600 host frames beyond talk range", self.expect_host_free,
              lambda row: rules.elapsed_frames(row.get("frame"), start, 600), 30)
        self.expect_only_guest_talking()

    def guest_picks(self, topic):
        """Pick the guest's one line for the topic. Returns once Lydia says it, with the host's menu closed."""
        rows = until(self.ctx, f"the guest alone can pick {topic:X}", lambda: talk.pair(self.ctx),
                     lambda row: rules.guest_choice(row, self.npc, self.copy, self.visitor, topic), 20)
        index = next(i for i, o in enumerate(rows["guest"]["options"]) if o["topic"] == topic)
        # A random topic's row shows one player's roll. The guest's pick says its own (E7).
        lines = talk.guest_lines(self.ctx, topic, self.npc, combat.player_copy(self.ctx, ""))
        self.ctx.pick_line_with_keys("guest", index, state=rows["guest"])
        talk.guest_answer(self.ctx, rows["guest"]["shared"], self.npc, self.visitor, lines)

    def expect_guest_out(self):
        """The host never had to open a menu, both games let Lydia go and the guest can walk off."""
        def read():
            rows = talk.pair(self.ctx)
            if rules.field(rows["host"], "menu", bool):
                check(self.ctx, "the host joined while the guest left", rows["host"], rules.menu_closed)
            return dict(rows, input=talk.input_state(self.ctx, "guest"))

        until(self.ctx, "the guest is out of the conversation", read, rules.out_of_conversation, 12)
        start = check(self.ctx, "where the guest left the conversation", self.ctx.my_position("guest"),
                      rules.readable_position, setup=True)
        self.ctx.press("guest", "back")
        try:
            until(self.ctx, "the guest can walk again", lambda: self.ctx.my_position("guest"),
                  lambda end: rules.walked_after_exit(end, start), 5)
        finally:
            with cleanup(self.ctx):
                self.ctx.release("guest", "back")

    def expect_over(self):
        self.ctx.expect_conversation_over(20)

    def expect_waits(self):
        """Her Wait order holds on both games: still a member and in the follower slot, waiting with no leader (the
        native Wait value set), as Companion.expect_waiting reads it."""
        native_followers.check(self.ctx, {"host": self.npc, "guest": self.copy}, "human", waiting=True)

    def expect_follows_again(self):
        """The Follow order cleared Wait: she follows the guest's copy again on both games."""
        native_followers.check(self.ctx, {"host": self.npc, "guest": self.copy}, "human", "guest")

    def expect_follows_guest(self):
        forms = {"host": self.npc, "guest": self.copy}
        until(self.ctx, "Lydia is the party's follower, behind the guest",
              lambda: native_followers.read(self.ctx, forms), lambda rows: rules.recruited(rows, self.npc), 10)


@contextmanager
def lydia_in_riverwood(ctx):
    """Lydia stands before the host in two fresh games, and the guest has joined."""
    population.fresh(ctx, "Riverwood")
    pickup.connect(ctx)
    npc, copy = place_lydia(ctx)
    try:
        yield Witnessed(ctx, npc, copy)
    finally:
        with cleanup(ctx):
            ctx.close_dialogues()


def place_lydia(ctx):
    base = int(LYDIA, 16)
    ctx.console_on("host", f"player.placeatme {base:X} 1")

    def speaker(actors):
        return one([a for a in actors if a["form"] >= CREATED_ID], "base", base)

    def ready(host, guest):
        npc = speaker(host)
        copy = representative(host, guest, npc)
        return follows(npc, copy) and copy["graph_tick"] > 0

    actors = population.observe(ctx, "Lydia has a live copy", ready, timeout=20)
    npc = speaker(actors["host"]["actors"])
    copy = one(actors["guest"]["actors"], "subject", npc["subject"])
    ctx.console_on("host", f"{npc['form']:08X}.setrestrained 1")
    return npc, copy["form"]
