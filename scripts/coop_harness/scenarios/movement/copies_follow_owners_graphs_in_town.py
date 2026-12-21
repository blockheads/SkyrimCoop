"""In Whiterun's market the guest sees only the host's NPCs, and every one of them, a dog too, animates as it does on the
host. That holds when the guest's own game walks Aela up to it, and when the guest leaves and rejoins.
Both players then see the city gate and any swinging load doors close and return to the market."""
from ...actions.town import whiterun_market


# recorded: 20261109-100347-guest_shows_only_hosts_npcs.jsonl, 19 calls (scripts/check_scenarios.py)
NAME = "copies_follow_owners_graphs_in_town"
TAGS = ("animation", "copies", "guest", "matrix", "scene", "session")
FIXTURE = "scene"
REQUIREMENTS = ("general/same-on-every-game:R1", "features/animation:R3", "general/close-enough:R5", "general/same-on-every-game:R3", "general/arriving-later:R6")
TESTS = ("test_movement_evidence",)


def run(ctx):
    with whiterun_market(ctx) as market:
        market.expect_only_host_npcs(seconds=60)

        with market.clock_stopped():
            market.bring_a_dog()
            market.expect_copies_follow_graphs(seconds=120, copies=10)

        market.aela_walks_up_on_guest_alone()
        market.expect_only_host_npcs(seconds=10)

        market.guest_rejoins()
        market.expect_only_host_npcs(seconds=20)
        market.watch_city_doors_close()
