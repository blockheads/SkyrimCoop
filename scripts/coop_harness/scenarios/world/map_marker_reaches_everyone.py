"""Either player places the party's one marker on the map, and the other's map shows it at the same spot. The guest then
removes the host's marker for both."""
from ...actions.hud import shared_map_pin


# hand-written: each pin is placed and removed with the map's own keys, and compared by where it stands in the world
NAME = "map-marker-reaches-everyone"
TAGS = ("ui", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R9",)
TESTS = ("test_interface_evidence",)


def run(ctx):
    with shared_map_pin(ctx) as pin:
        pin.start_without_one()
        pin.place("guest")
        pin.expect_shown("host")
        pin.remove("host")
        pin.expect_gone("guest")

        pin.place("host")
        pin.expect_shown("guest")
        pin.remove("guest")
        pin.expect_gone("host")
