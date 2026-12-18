"""The host presses Activate on the dead guest's body. Nothing is activated, no loot menu opens, and the guest respawns
with everything it carried. The same press on a dead NPC opens its loot."""
from ...actions.player_body import named_guest


# hand-written: the body must be named, dead and at rest before the engine would offer it as loot
NAME = "host-cannot-loot-guest"
TAGS = ("death", "gate", "inventory", "restart")
FIXTURE = "baseline"
REQUIREMENTS = ("party/between-players:R4",)
TESTS = ("test_v1_evidence",)


def run(ctx):
    with named_guest(ctx) as guest:
        guest.carries_sword()
        guest.expect_press_opens_npc_loot()
        with guest.lies_dead() as body:
            body.host_activates()
            body.expect_no_loot_menu()
            body.expect_nothing_taken()
        guest.expect_respawned()
