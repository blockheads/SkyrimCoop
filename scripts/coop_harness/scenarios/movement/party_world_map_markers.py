"""The players find each other: by an icon on the compass, and by name on the world map and the local map, in Riverwood
and inside its inn. Outdoors the name moves with its player while the map is open."""
from ...actions.party_markers import party_trip
from ...common import INN, OUTDOOR_CELL


# hand-written: the names and icons are read from Skyrim's own map and compass movies
NAME = "party-world-map-markers"
TAGS = ("map", "party-markers", "travel", "ui")
FIXTURE = "baseline"
REQUIREMENTS = ("features/tools:R5",)
TESTS = ("test_interface_evidence",)


def run(ctx):
    with party_trip(ctx) as party:
        party.travel(OUTDOOR_CELL)
        party.step_apart()
        for seeker, friend in (("host", "guest"), ("guest", "host")):
            party.expect_on_compass(seeker)
            with party.world_map(seeker) as world:
                world.expect_friend_named()
                world.expect_pin_follows(friend)
                world.expect_friend_named_on_local_map()

        party.travel(INN)
        party.step_apart()
        for seeker in ("host", "guest"):
            party.expect_on_compass(seeker)
            with party.world_map(seeker) as world:
                world.expect_friend_named()
                world.expect_friend_named_on_local_map()
