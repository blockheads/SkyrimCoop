"""Random loot is the host's roll for everyone. The guest opens a container in the inn, finds what the host's game
rolled and takes it all. In Soljund's Sinkhole the items lying about are the ones the host's game picked.
"""
from ...actions.leveled_loot import leveled_container, placed_leveled_items


# hand-written: the container with the most leveled entries differs from one host to the next
NAME = "guest-loots-hosts-roll"
TAGS = ("cells", "inventory", "objects", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("general/same-on-every-game:R5", "features/items:E1", "party/each-players-own:R3", "general/same-on-every-game:R1")
TESTS = ("test_body_evidence",)


def run(ctx):
    with leveled_container(ctx) as container:
        container.guest_opens()
        container.expect_guest_sees_hosts_roll()
        container.guest_takes_all()
        container.expect_only_guest_gained_it()
        container.expect_empty()

    with placed_leveled_items(ctx) as items:
        items.expect_same_items_on_guest()
