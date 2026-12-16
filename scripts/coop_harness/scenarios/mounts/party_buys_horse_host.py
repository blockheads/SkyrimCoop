"""The host buys a horse at the Whiterun stables and both players pay half. The guest gets on it, and it is no theft."""
from ...actions.ownership import whiterun_stables


# hand-written: the stable's own sale, name and faction on both games
NAME = "party-buys-horse-host"
TAGS = ("cells", "dialogue", "known-gap", "movement", "ownership")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R8", "features/mounts:R1", "party/party-payment:R4", "general/same-on-every-game:R1", "party/party-payment:R1")
TESTS = ("test_ownership",)


def run(ctx):
    with whiterun_stables(ctx) as stables:
        stables.host_buys_horse()
        stables.expect_price_split()
        stables.expect_partys_horse()
        stables.expect_name_on_both_games()

        stables.guest_aims_at_horse()
        stables.guest_gets_on()
        stables.expect_guest_riding()
        stables.expect_no_bounty()
