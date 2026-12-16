"""The host learns from an ingredient it eats and a sword it disenchants. It still knows both after its game restarts
from a save and after the guest rejoins, and the guest learns neither."""
from ...actions.knowledge import undiscovered


# hand-written: both discoveries share one save, restart and guest return
NAME = "host-enchantment-knowledge-control"
TAGS = ("heavy", "inventory", "restart", "save")
FIXTURE = "baseline"
REQUIREMENTS = ("party/each-players-own:R2", "features/session:R3")
TESTS = ("test_knowledge",)


def run(ctx):
    with undiscovered(ctx) as discoveries:
        discoveries.host_eats_ingredient()
        discoveries.host_disenchants_sword()
        discoveries.expect_host_knows_both("after closing both menus")
        discoveries.expect_guest_learned_nothing("by the host's discoveries")

        discoveries.host_restarts_from_save()
        discoveries.expect_host_knows_both("in the restarted game")
        discoveries.guest_rejoins()
        discoveries.expect_host_knows_both("after the guest rejoins")
        discoveries.expect_guest_learned_nothing("after it rejoins")
