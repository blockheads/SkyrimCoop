"""The host raises a dead draugr. It gets up on both games and follows the host, and the guest finds it up and in the same
place after leaving and joining again. Killed, it falls on both."""
from ...actions.corpses import slain_draugr


# recorded: 20261203-113043-reanimated-copy-follows.jsonl, 14 calls (scripts/check_scenarios.py)
# Trimmed by hand: the export also took the session's Bleak Falls Barrow ambush steps (that wake synced fine); the
# guest stands south and the host walks north: the draugr's ash pile (ReanimateAshPile) must lie off both players'
# home spots, where cleanup puts them back.
# hand-written: the rejoin, from reanimated-npc-kept-on-rejoin (merged here). It passed before any change: a check that
# the join keeps the zombie up
NAME = "reanimated-npc-stands-on-copies"
TAGS = ("death", "join", "magic")
FIXTURE = "baseline"
REQUIREMENTS = ("features/magic:R2", "general/same-on-every-game:R1", "general/arriving-later:R2")
TESTS = ("test_magic_evidence",)


def run(ctx):
    with slain_draugr(ctx) as zombie:
        zombie.host_raises()
        zombie.expect_up_on_both()
        zombie.host_walks_off()
        zombie.expect_follows_host()
        zombie.expect_stands_in_one_place()

        zombie.guest_rejoins()
        zombie.expect_up_on_both()
        zombie.expect_stands_in_one_place()

        zombie.kill()
        zombie.expect_dead_on_both()
