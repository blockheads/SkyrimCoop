"""Both games' story managers while the guest leads the party into a new place."""
from contextlib import contextmanager

from .pickup import PLAYERS
from .story import story_trace
from ..checks import story
from ..checks.story import expected
from ..common import BANNERED_MARE, HOME_CELL, STORY_NODE_PASSED
from ..errors import cleanup
from ..evidence import check, until


@contextmanager
def watched_story(ctx):
    try:
        for who in PLAYERS:
            ctx.player_command(who, {"cmd": "story_trace", "on": True})
        yield Arrival(ctx)
    finally:
        for who in PLAYERS:
            with cleanup(ctx):
                ctx.player_command(who, {"cmd": "story_trace", "on": False})
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


class Arrival:
    def __init__(self, ctx):
        self.ctx = ctx
        self.copy = ctx.client_on_host()
        for who in PLAYERS:
            story_trace(ctx, who)  # a read drains what came before
        self.since = {who: ctx.engine_events(who)[1] for who in PLAYERS}

    def guest_enters_the_inn(self):
        before = {who: self.ctx.player_cell(who) for who in PLAYERS}
        self.ctx.console_on("guest", f"coc {BANNERED_MARE}")
        for who, cell in before.items():
            until(self.ctx, f"[{who}] arrived in {BANNERED_MARE}", lambda: self.ctx.player_cell(who),
                  lambda now: story.changed(now, cell), 60)

    def expect_host_starts_quests_once(self):
        """The host raises an arrival for each player. Only the first one it handles starts quests."""
        tickets, outcomes = {}, []

        def drain():
            captured, decisions = story_trace(self.ctx, "host")
            for _, _, event, actor in captured:
                if actor in (self.copy, 0x14):
                    tickets["guest" if actor == self.copy else "host"] = event
            outcomes.extend(decisions or ())
            return dict(tickets, observed=decisions is not None)

        first = until(self.ctx, "the host raised both arrivals", drain, story.arrivals, 30)
        ids = [tickets["guest"], tickets["host"]]
        order = until(self.ctx, "the host handled both arrivals",
                      lambda: self.ctx.story_processing_order("host", set(ids), self.since["host"]),
                      lambda row: story.processed(row, ids), 15)
        check(self.ctx, "only the first arrival started quests", order, story.arrival_order)
        last = drain()
        if order[0][0] == tickets["guest"]:
            mine = [row for row in outcomes if row[0] == tickets["guest"]]
            check(self.ctx, "a story passed its conditions for the guest's character",
                  dict(outcomes=mine if first["observed"] and last["observed"] else None),
                  lambda row: story.node_passed(row, tickets["guest"], STORY_NODE_PASSED))

    def expect_guest_starts_none(self):
        captured, _ = story_trace(self.ctx, "guest")
        arrivals = check(self.ctx, "the guest's game raised its own arrival",
                         [event for _, _, event, actor in captured if actor == 0x14],
                         lambda events: [] if events else ["no guest arrival"])
        row = until(self.ctx, "the guest's story manager handled its arrival",
                    lambda: dict(event=arrivals[-1], started=self.ctx.story_event_outcome(
                        "guest", arrivals[-1], self.since["guest"])),
                    story.event_handled, 15)
        check(self.ctx, "the guest starts no quest of its own", row["started"],
              lambda started: expected(started, False, "started quest"))
