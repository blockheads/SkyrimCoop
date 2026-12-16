"""Players who arrive on one spot overlap without a shove, walk apart freely and then block each other again.

Lydia landing on the guest's spot does not push the guest off it either."""
from ...actions.routes import party_trip
from ...common import HOME_CELL, INN


# hand-written: hold Forward by the live distance between the players and follow the guest's spot on both games
NAME = "party-stacks-on-arrival"
TAGS = ("cells", "followers", "npc")
FIXTURE = "baseline"
REQUIREMENTS = ("features/travel:R3", "party/between-players:R5", "features/followers:R4")
TESTS = ("test_travel_evidence",)


def run(ctx):
    with party_trip(ctx) as trip:
        players_share_a_spot(trip, INN)
        players_share_a_spot(trip, HOME_CELL)
        lydia_lands_on_the_guest(trip)


def players_share_a_spot(trip, cell):
    trip.look_apart()
    trip.go_to(cell)
    trip.expect_guest_walks_off_host(cell)
    trip.expect_host_blocks_guest()


def lydia_lands_on_the_guest(trip):
    with trip.lydia_follows_host() as lydia:
        trip.leave_inn("guest")
        lydia.expect_arrived()
        lydia.guest_goes_in_first()
        lydia.expect_lands_on_guest_without_shoving()
