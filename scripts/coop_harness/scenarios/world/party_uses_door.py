"""Whoever opens the inn's door takes the other player along, and both arrive with the same view.

A script that then moves the guest back inside brings the host too."""
from ...actions.routes import party_trip
from ...common import INN


# hand-written: compare both cameras and watch that only the guest activates its door
NAME = "party-uses-door"
TAGS = ("cells", "gate", "objects", "spawn", "travel")
FIXTURE = "baseline"
REQUIREMENTS = ("features/travel:R1", "features/travel:R3", "general/own-game-first:R5", "general/arriving-later:R1", "party/who-the-player-is:R6")
TESTS = ("test_travel_evidence",)


def run(ctx):
    with party_trip(ctx, start=INN) as trip:
        host_leads_out(trip)
        guest_leads_in_and_out(trip)
        script_moves_the_guest(trip)


def host_leads_out(trip):
    trip.look_apart()
    trip.leave_inn("host")
    trip.expect_same_view()
    trip.expect_guest_sees_npcs()


def guest_leads_in_and_out(trip):
    trip.look_apart()
    trip.enter_inn("guest")
    trip.expect_same_view()

    trip.look_apart()
    with trip.expect_guest_leads_once():
        trip.leave_inn("guest")
        trip.expect_same_view()


def script_moves_the_guest(trip):
    trip.script_moves_guest_to_inn_door()
    trip.expect_both_at_inn_door()
