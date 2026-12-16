"""The host puts its tempered, enchanted and named sword in a chest, and the guest takes that same sword out."""
from ...actions.heirloom_chest import heirloom_chest


# hand-written: only a take through the real menu can lose or copy the sword's extra data
NAME = "guest-container-take-keeps-extra-data"
TAGS = ("gate", "inventory", "objects")
FIXTURE = "baseline"
REQUIREMENTS = ("features/items:R2", "general/same-on-every-game:R1", "general/once:R1")
TESTS = ("test_v1_evidence",)


def run(ctx):
    with heirloom_chest(ctx) as chest:
        chest.host_stores_heirloom()
        chest.guest_opens()
        chest.expect_heirloom_inside()
        chest.guest_takes_heirloom()
        chest.expect_only_guest_has_heirloom()
        chest.expect_one_sword_gained()
