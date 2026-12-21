"""The guest becomes a Vampire Lord, lands, hovers again and turns back while the host watches.
The host's screen shows the same race, clothes and height off the floor, and the host stays human."""
from ...actions.vampire_lord import guest_with_vampire_powers


# hand-written: Dawnguard's scripts drive the change, so it needs two fresh games and the drawn skeleton
NAME = "guest-vampire-lord"
TAGS = ("animation", "copies", "magic", "scripts")
FIXTURE = "loaded"
CELL = "QASmoke"
REQUIREMENTS = ("party/each-players-own:R6", "party/each-players-own:R9", "general/same-on-every-game:R1")
TESTS = ("test_magic_evidence", "test_vampire_lord")


def run(ctx):
    with guest_with_vampire_powers(ctx) as lord:
        lord.guest_transforms()
        lord.expect_first_hover()
        lord.guest_toggles_hover()
        lord.expect_standing()
        lord.guest_toggles_hover()
        lord.expect_hovering()
        lord.guest_reverts()
        lord.expect_human()
