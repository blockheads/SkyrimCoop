"""What one player pays for in Whiterun is the whole party's, and both players pay half.

The host rents a room and the guest sleeps in it. The guest buys Breezehome, and the host unlocks it with its own key,
empties a container and sleeps in the bed. None of it is a crime. An alchemy laboratory comes filled for both."""
from ...actions.ownership import breezehome_for_sale, room_to_rent


# hand-written: the seller's real lines, then the other player's use of what was bought
NAME = "party-buys-house-guest"
TAGS = ("cells", "dialogue", "known-gap", "ownership", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R8", "party/the-partys:R4", "features/dialogue:R3", "general/same-on-every-game:R1", "features/dialogue:R5", "party/party-payment:R1", "party/party-payment:R4")
TESTS = ("test_ownership",)


def run(ctx):
    host_rents_a_room(ctx)
    guest_buys_breezehome(ctx)


def host_rents_a_room(ctx):
    with room_to_rent(ctx) as room:
        room.host_talks_to_hulda()
        room.expect_room_offered()
        room.host_rents()
        room.expect_price_split()

        room.party_goes_to_inn()
        room.expect_partys_bed()
        room.guest_sleeps()
        room.expect_no_bounty()


def guest_buys_breezehome(ctx):
    with breezehome_for_sale(ctx) as house:
        house.guest_talks_to_steward()
        house.expect_guest_sees_hosts_list()
        house.guest_asks_about_house()
        house.expect_both_hear_answer()
        house.expect_guest_sees_hosts_list()
        house.guest_buys()
        house.expect_price_split()
        house.expect_key_for_everyone()

        house.host_unlocks_front_door()
        house.expect_partys_house()
        house.host_empties_container()
        house.expect_no_bounty()
        house.host_sleeps()
        house.expect_no_bounty()
        house.expect_new_furniture_filled()
