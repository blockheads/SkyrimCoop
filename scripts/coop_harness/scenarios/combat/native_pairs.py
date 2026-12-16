"""The guest clicks once at a wolf near death. Both games play the same kill move and one death, then the guest walks
back and sheathes its sword."""
from ...actions.native_pairs import wolf_near_death


# hand-written: one click has to last through the animation, the death and the player's next moves on both games
NAME = "native-pairs"
TAGS = ("animation", "combat", "death", "physics")
FIXTURE = "loaded"
CELL = "QASmoke"
REQUIREMENTS = ("general/same-on-every-game:R1", "general/once:R1", "general/close-enough:R6", "party/each-players-own:R5", "features/kill-moves:R3")
TESTS = ("test_native_pairs",)


def run(ctx):
    with wolf_near_death(ctx) as pair:
        pair.guest_clicks_attack()
        pair.expect_both_games_pair()
        pair.expect_killing_blow()
        pair.expect_one_death()
        pair.expect_recovered()

        pair.guest_walks_back()
        pair.expect_host_sees_walk()
        pair.guest_sheathes()
        pair.expect_sheathed()
