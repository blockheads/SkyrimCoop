"""The guest takes a bottle off the inn's bar in Orgnar's sight, the host across the room. The first time one of the
inn's two people walks up to the guest and takes it back, with no bounty.

Once the party's two warnings are spent, the same theft is charged. Both games get the bounty and its message, and
Orgnar goes for the guest, not the host.
"""
from ...actions.inn_theft import orgnars_bar
from ...registry import Round


# recorded: 20261205-170443-guest-theft-bounty-message.jsonl, 20 calls; a doubled name_players taken out, the bounty and HUD marks read before the theft made variables after review, the host's drop made a placed object, the owner's gap 150 made 100 (scripts/check_scenarios.py)
# hand-written: the give-back check was added to 20261113-121351-guest-theft-warned.jsonl during review.
# The charged theft follows 20261113-092352-guest-theft-at-bar-bounty.jsonl without its accidental grab.
NAME = "guest-theft-warned"
TAGS = ("crime", "scene")
FIXTURE = "scene"
REQUIREMENTS = ("party/the-partys:R6", "features/crime:R1", "features/crime:E5", "party/who-the-player-is:R5", "general/once:R2")
TESTS = ("test_crime_evidence",)


def run(ctx):
    with orgnars_bar(ctx, warnings_spent=0) as bar:
        bar.guest_takes_bottle()
        bar.expect_warned()
        bar.expect_bottle_given_back()
        bar.expect_no_charge()


def charged(ctx):
    """With both warnings spent, the bottle costs the party a bounty and Orgnar goes for the guest."""
    with orgnars_bar(ctx, warnings_spent=2) as bar:
        messages = bar.mark_messages()
        bar.guest_takes_bottle()
        bar.expect_party_charged()
        bar.expect_bounty_message_on_both(messages)
        bar.expect_no_further_warning()
        bar.expect_orgnar_goes_for_guest()
        bar.expect_host_left_alone(seconds=8)


ROUNDS = (Round("guest-theft-charged", charged, "scene"),)
