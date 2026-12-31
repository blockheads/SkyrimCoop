"""Lucan leaning at his counter, watched on both games before, during and after the guest's absence."""
from contextlib import contextmanager
import math

from . import visit_exit
from ..checks import Missing, counter, dialogue as rules, visits
from ..checks.session import field
from ..common import HOME_CELL, LUCAN
from ..errors import Inconclusive, cleanup
from ..evidence import check, observing, sample, until
from ..objects import AnimTrace

COUNTER_IDLES = "AnimObjectCounter"
CROSSES_ARMS = "AnimObjectCounterRightToArm"
ARMS_CROSSED = "AnimObjectCounterIdleArmsLoopRight"


@contextmanager
def lucans_shop(ctx):
    """Both players in the shop at noon, with Lucan's copy playing on the guest's game."""
    ctx.console_on("", "set gamehour to 12")
    ctx.both_go("Lucan's shop", "coc RiverwoodRiverwoodTrader")  # by the door: players at his counter block him from it
    lucan = Lucan(ctx)
    try:
        lucan.expect_copy_plays()
        yield lucan
    finally:
        if not lucan.guest_away:
            with cleanup(ctx):
                ctx.both_go(HOME_CELL)


class Lucan:
    def __init__(self, ctx):
        self.ctx = ctx
        self.owner = self.copy = self.visit = self.trace = None
        self.guest_away = False
        self.crossings = ()

    # The guest's absence

    def guest_leaves(self):
        ctx = self.ctx
        with observing("the visiting character at Lucan's counter"):
            self.visit = field(ctx.player_command("guest", {"cmd": "status"}), "session", dict)
            guest = ctx.player_command("guest", {"cmd": "character"})
            counts = {key: field(guest, key, int) for key in ("level", "gold")}
            field(self.visit, "port", int)
            field(self.visit, "request", str)
        row = until(ctx, "one visiting character on the host",
                    lambda: dict(records=ctx.player_command("host", {"cmd": "save_records"}), counts=counts),
                    visits.record_problems, 15, setup=True)
        (self.identity,), _ = visits.guest_matches(row["records"], counts)
        mark = ctx.log_mark("guest")
        self.guest_away = True
        ctx.player_command("guest", {"cmd": "disconnect"})
        visit_exit.wait_status(ctx, "guest", "back in solo play",
                               lambda s: visits.departed_problems(s, self.visit), 195, closed_since=mark)
        until(ctx, "the original copy's animation is gone from the guest", lambda: self.graphs("guest"),
              lambda rows: counter.graph_retired(rows, self.owner), 10)

    def guest_rejoins(self):
        ctx = self.ctx
        ctx.joins_picking("returns to Lucan's shop", "kept", key=f"{self.identity:016x}")
        self.guest_away = False
        with observing("readmission at Lucan's counter"):
            joined = field(ctx.player_command("guest", {"cmd": "status"}), "session", dict)
        check(ctx, "the guest rejoined the same host world", joined,
              lambda row: rules.same_world(row, self.visit))
        visit_exit.wait_status(ctx, "guest", "the transferred world is ready",
                               lambda s: visits.playing_problems(s, joined, guest=True))

    # What each game shows

    def expect_at_counter_on_both_games(self):
        with self.traced("counter-before", self.forms()):
            until(self.ctx, "both games show Lucan at his counter", self.entries,
                  lambda rows: counter.plays_clip(rows, COUNTER_IDLES), 60)

    def expect_arms_crossed_while_alone(self):
        with self.traced("counter-alone", {"": {LUCAN: "Lucan"}}):
            until(self.ctx, "Lucan has his arms crossed while the guest is away", self.entries,
                  lambda rows: counter.latest_clips(rows, [ARMS_CROSSED]), 120)
        rows = self.graphs("host")
        current = next((row for row in rows if row["role"] == "owner" and row["actor"] == self.owner["actor"]), {})
        check(self.ctx, "Lucan's animation went on without the guest", current,
              lambda row: rules.graph_progress(row, self.owner))
        self.owner = current

    def expect_copy_plays(self):
        """Lucan's copy plays his animation, past anything shown before the guest left."""
        after = self.owner
        rows = until(self.ctx, "Lucan's copy plays his animation", lambda: {who: self.graphs(who) for who in ("host", "guest")},
                     lambda pair: [] if rules.counter_pair(pair["host"], pair["guest"], LUCAN, after)
                     else ["no copy on Lucan's animation"], 30)
        self.owner, copy = rules.counter_pair(rows["host"], rows["guest"], LUCAN, after)
        self.copy = copy["form"]

    @contextmanager
    def watched_from_the_front(self):
        """Both players face him across the counter. Both games are traced."""
        with self.traced("npc-counter", self.forms()):
            yaw = until(self.ctx, "Lucan's current heading", self.heading, counter.readable_heading, 10, setup=True)
            heading = math.degrees(yaw) % 360
            self.ctx.place_before("", LUCAN, 170, bearing=heading)
            self.ctx.place_before("client", self.copy, 170, bearing=heading)
            yield

    def expect_every_update_matches(self, seconds):
        self.ctx.expect(LUCAN, "stream", seconds=seconds)

    def expect_arms_crossed_twice(self):
        self.expect_crossings("", 1, 90)
        self.crossings = self.expect_crossings("", 2, 90)
        self.expect_crossings("client", 2, rules.CLIP_DELAY * 3)

    def expect_same_clips_between_crossings(self):
        """Every clip either game started, from the first crossing to a copy's delay past the second."""
        since, through = self.crossings[0], self.crossings[1] + rules.CLIP_DELAY + 0.1
        until(self.ctx, "both traces cover the second crossing", self.entries,
              lambda rows: counter.watched_through(rows, through), rules.CLIP_DELAY * 5, setup=True)
        row = dict(since=since, through=through, trace=str(self.trace.dir / "trace.json"))
        try:
            problems = counter.same_clips(self.trace.entries, self.trace.actors, since)
        except Missing as error:
            sample(self.ctx, "Lucan's clips", row, gap=str(error))
            raise Inconclusive(f"Lucan's clips: {error}") from error
        sample(self.ctx, "Lucan's clips", row, problems)
        if problems:
            raise self.ctx.failure("Lucan's clips: " + " | ".join(problems))

    # Readings

    def forms(self):
        return {"": {LUCAN: "Lucan"}, "client": {self.copy: "Lucan"}}

    @contextmanager
    def traced(self, name, actors):
        with AnimTrace(self.ctx, name, actors) as self.trace:
            yield

    def entries(self):
        self.trace.take()
        return dict(games=list(self.trace.actors), entries=self.trace.entries)

    def heading(self):
        return next((e.get("yaw") for e in reversed(self.entries()["entries"]) if e["game"] == "" and e["kind"] == "pos"), None)

    def graphs(self, who):
        return self.ctx.graph_stream(self.ctx.game(who), {})["actors"]

    def expect_crossings(self, game, needed, seconds):
        return until(self.ctx, f"[{game or 'host'}] Lucan crosses his arms {needed} time(s)",
                     lambda: counter.crossings(self.entries()["entries"], game, CROSSES_ARMS),
                     lambda times: [] if len(times) >= needed else [f"only {len(times)} crossings"], seconds)
