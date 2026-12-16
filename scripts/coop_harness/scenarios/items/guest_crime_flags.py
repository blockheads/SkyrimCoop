"""The guest assaults Orgnar, and the whole party is the hold's enemy on both games. A stranger who heard no alarm
attacks the guest on sight, until the party pays the fine.

A hold can also hold the party its enemy without a bounty, and only the host can lift that.
"""
from ...actions.assault import orgnar_and_guest


# hand-written: the assault is Skyrim's own alarm with the guest as attacker, so Orgnar survives to be replaced by a stranger
NAME = "guest-crime-flags"
TAGS = ("crime", "items", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("party/the-partys:R6", "party/who-the-player-is:R5", "features/crime:R1", "features/crime:R2", "party/party-payment:R1")
TESTS = ("test_crime_evidence",)


def run(ctx):
    with orgnar_and_guest(ctx) as assault:
        only_the_host_lifts_a_holds_grudge(assault)
        strangers_turn_on_the_guest_until_it_pays(assault)


def only_the_host_lifts_a_holds_grudge(assault):
    assault.set_hold_enemy("host", True)
    assault.expect_hold_enemy(True)
    assault.set_hold_enemy("guest", False)
    assault.expect_still_hold_enemy()
    assault.set_hold_enemy("host", False)
    assault.expect_hold_enemy(False)


def strangers_turn_on_the_guest_until_it_pays(assault):
    assault.guest_assaults_orgnar()
    fine = assault.expect_party_criminal()
    assault.stranger_arrives()
    assault.expect_stranger_attacks_guest()

    purses = assault.snapshot_purses()
    assault.guest_pays_fine()
    assault.expect_bounty_cleared()
    assault.expect_stranger_calms_down()
    assault.expect_fine_split(purses, fine)
