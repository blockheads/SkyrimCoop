"""The party's travels. One player leads by a door, the map or a script and the other arrives with it."""
import time
from contextlib import contextmanager

from .exchanges import exchanges
from .followers import follows, recruited, wait_destination, watch_arrival
from .travel import arrival, arrival_view, arrivals_cursor, arrivals_since, fade, starting_cell, walk_back, walk_off_stack
from .world import calendars
from ..checks import OTHER, PLAYERS, Missing, travel, world
from ..checks.exchanges import door_events, guest_door
from ..checks.inventory import equals
from ..checks.session import differences
from ..common import HOME_CELL, INN, INN_DOOR_INSIDE, INN_DOOR_OUTSIDE
from ..errors import cleanup
from ..evidence import check, until
from ..pace import PACE, played
from .magic import status

ARRIVAL_GAP = 500.0  # both players from the door that a script names


@contextmanager
def party_trip(ctx, start=None):
    """Both players begin in the start cell and go home afterwards."""
    home = starting_cell(ctx, "host")
    trip = PartyTrip(ctx)
    try:
        if start:
            trip.go_to(start)
        yield trip
        ctx.hold()
    finally:
        with cleanup(ctx):
            if any(ctx.player_cell(who) != home for who in PLAYERS):
                ctx.both_go(HOME_CELL)


class PartyTrip:
    def __init__(self, ctx):
        self.ctx = ctx
        self.trips = {}

    # Staging

    def go_to(self, cell, command=None):
        self.ctx.both_go(cell, command)

    def go_where_fast_travel_works(self):
        """No predator lives at this farm: the map refuses the whole party's trip while one player fights."""
        self.go_to("Chillfurrow Farm", "cow Tamriel 6 -3")

    def look_apart(self):
        self.ctx.look_apart()

    # One player travels and the other is taken along unasked

    def _lead(self, leader, move):
        ctx, follower = self.ctx, OTHER[leader]
        before = {who: starting_cell(ctx, who) for who in PLAYERS}
        ctx.travel(leader, move, before[leader])
        ctx.follows(follower, before[follower])
        ctx.players_together(f"the {follower} arrives with the {leader}")

    def leave_inn(self, leader):
        self._lead(leader, lambda: self.ctx.activate_on(leader, INN_DOOR_INSIDE))

    def enter_inn(self, leader):
        self._lead(leader, lambda: self.ctx.activate_on(leader, INN_DOOR_OUTSIDE))

    def script_moves_guest_to_inn_door(self):
        """A script of the guest's own deed moves its body, as a quest's MoveTo does."""
        target = [{"form": INN_DOOR_INSIDE}, 0.0, 0.0, 0.0, True]
        self._lead("guest", lambda: self.ctx.player_script_call("guest", "ObjectReference", "MoveTo", target, on=0x14))

    def fast_travel_to_riverwood(self, leader):
        before = check(self.ctx, "host clock before the trip", self.ctx.calendar("host"), travel.clock, setup=True)
        start = {who: dict(cell=starting_cell(self.ctx, who), arrivals=arrivals_cursor(self.ctx, who)) for who in PLAYERS}
        self._lead(leader, lambda: self.ctx.console_on(leader, f"fasttravel {INN_DOOR_OUTSIDE:X}"))
        self.trips[leader] = dict(before=before, start=start)

    def expect_shown_on_arrival(self, leader):
        """Each game shows the other player only once that player's own game has arrived, within a second of both
        being there, where that player stands (general/arriving-later R6)."""
        ctx, start = self.ctx, self.trips[leader]["start"]
        until(ctx, f"after the {leader}'s trip, each game shows the other player once its game arrived",
              lambda: {who: arrivals_since(ctx, who, start[who]["arrivals"]) for who in PLAYERS},
              lambda events: travel.shown_on_arrival(events, {who: start[who]["cell"] for who in PLAYERS}), 10)

    # What both screens show on arrival

    def expect_same_view(self):
        arrival_view(self.ctx, "on arrival")

    def expect_guest_sees_npcs(self):
        def visible():
            copies = status(self.ctx, "guest").get("actors")
            if not isinstance(copies, dict):
                raise Missing("guest actor list unavailable")
            return sorted(self.ctx.remote_npcs(copies))

        until(self.ctx, "[guest] shows the host's NPCs", visible, lambda npcs: [] if npcs else ["no visible NPC copies"], 30)

    @contextmanager
    def expect_guest_leads_once(self):
        """One guest request moves the party through the inn door. The host never activates the door itself."""
        ctx = self.ctx
        start = {who: ctx.engine_events(who)[1] for who in PLAYERS}
        with exchanges(ctx) as read:
            yield
            until(ctx, "guest led the door trip and arrived", read, guest_door, 10)
            events = {}
            for who in PLAYERS:
                window, _ = ctx.engine_events(who, start[who], strict=True)
                events[who] = [event for event in window if event["kind"] == "activate"]
            check(ctx, "the host followed without activating the door", events,
                  lambda row: door_events(row, INN_DOOR_INSIDE))

    def expect_both_at_inn_door(self):
        pair = {}
        for who in PLAYERS:
            door = self.ctx.world_state(who, [INN_DOOR_INSIDE]).get(INN_DOOR_INSIDE) or {}
            pair[who] = dict(position=self.ctx.my_position(who), target=door.get("position"))
        check(self.ctx, "both players stand at the door the script named", pair,
              lambda rows: travel.at_door(rows, ARRIVAL_GAP))

    # The trip's hours

    def expect_hours_pass(self, leader):
        """The trip advances the host's clock and the guest keeps the same date and hour."""
        ctx, trip = self.ctx, self.trips[leader]
        trip["after"] = until(ctx, "the trip takes at least half an hour", lambda: ctx.calendar("host"),
                              lambda clock: travel.advanced(clock, trip["before"]), 10)
        until(ctx, "both games show the same date", lambda: calendars(ctx), world.calendar_problems, 10)
        until(ctx, "both games show the same hour", lambda: calendars(ctx), travel.hour_agreement, 10)

    def expect_equal_hours(self):
        """The same road takes as long whoever leads. Hours counted once per player would double one trip."""
        check(self.ctx, "both trips take the same time", self.trips, travel.equal_trips)

    # One player alone, while the other game cannot answer

    @contextmanager
    def host_stalled(self):
        """Record the host's copy on the guest and the stop in the plugin log's wall-clock milliseconds."""
        with self.ctx.game_stalled("host"):
            start = time.time_ns() // 1_000_000
            yield
            copy = self.ctx.player_copy("guest")
            end = time.time_ns() // 1_000_000
            if copy:
                self.ctx.host_stop = (start, end, f"{copy:08X}")

    def guest_takes_the_door_out(self):
        """The host lets the door open, so it has to answer until the guest's load begins."""
        ctx = self.ctx
        self.inn = starting_cell(ctx, "guest")
        ctx.activate_on("guest", INN_DOOR_INSIDE)
        until(ctx, "[guest] its way out begins", lambda: dict(menus=sorted(ctx.menus("guest")), cell=ctx.player_cell("guest")),
              lambda row: travel.leaving(row, self.inn), 30)

    def expect_guest_outside(self):
        arrival(self.ctx, "guest", self.inn, "out of the inn", 30)
        fade(self.ctx, "guest")

    def guest_goes_back_in(self):
        ctx = self.ctx
        ctx.activate_on("guest", INN_DOOR_OUTSIDE)
        until(ctx, "[guest] back in the inn", lambda: ctx.player_cell("guest"),
              lambda cell: equals(travel.cell(cell), self.inn, "cell"), 30)

    def expect_together_in_inn(self):
        self.ctx.players_together("back in the inn")
        fade(self.ctx, "host")

    def expect_party_stays(self, seconds):
        """No late trip may carry either player off again."""
        end = played() + seconds
        while played() < end:
            cells = {who: self.ctx.player_cell(who) for who in PLAYERS}
            check(self.ctx, "the party stays in the inn", cells,
                  lambda row: differences(row, dict.fromkeys(PLAYERS, self.inn)))
            PACE.watch(self.ctx.games)
            time.sleep(0.2)

    # Players who share one spot

    def expect_guest_walks_off_host(self, cell):
        """Both arrive on one spot with one view. The guest then walks clear and neither player is moved."""
        self.copy = walk_off_stack(self.ctx, cell)

    def expect_host_blocks_guest(self):
        """Once apart, the guest walks back and cannot pass through the host."""
        walk_back(self.ctx, self.copy)

    @contextmanager
    def lydia_follows_host(self):
        """The host recruits Lydia in the inn through her own dialogue. She is dismissed and removed afterwards."""
        with recruited(self.ctx, game="", cell=INN) as (npc, _, _):
            follows(self.ctx, npc, 0x14)
            yield Follower(self.ctx, npc)


class Follower:
    def __init__(self, ctx, npc):
        self.ctx, self.npc = ctx, npc

    def expect_arrived(self):
        wait_destination(self.ctx, self.npc)

    def guest_goes_in_first(self):
        ctx = self.ctx
        self.outside = starting_cell(ctx, "host")
        ctx.travel("guest", lambda: ctx.activate_on("guest", INN_DOOR_OUTSIDE), starting_cell(ctx, "guest"))

    def expect_lands_on_guest_without_shoving(self):
        """The host and Lydia follow. She is put on the guest's spot and neither game sees the guest pushed off it."""
        watch_arrival(self.ctx, self.npc, "", self.outside, True)
