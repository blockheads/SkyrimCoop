"""The party shares its followers, and each one walks after the player who last gave it an order.

The guest recruits Lydia and a dog, the host tells her to wait and follow, and the guest trades and dismisses her.
"""
from ...actions.native_followers import DISMISS, FOLLOW, RECRUIT, WAIT, meet_dog, meet_lydia


# hand-written: follower aliases and orders are read from the engine on fresh games
NAME = "native-followers"
TAGS = ("dialogue", "followers", "inventory", "npc")
FIXTURE = "loaded"
CELL = "QASmoke"
REQUIREMENTS = ("features/followers:R1", "features/followers:R2", "features/followers:R3", "party/each-players-own:R8", "party/the-partys:R9", "party/who-the-player-is:R1", "features/dialogue:R5", "general/same-on-every-game:R4")
TESTS = ("test_native_followers", "test_actor_evidence")


def run(ctx):
    lydia = meet_lydia(ctx)
    lydia.tell("guest", RECRUIT)
    lydia.expect_conversation_over()
    lydia.expect_follows("guest")
    lydia.guest_walks_away()
    lydia.expect_walks_after_guest()
    lydia.guest_returns_to_host()

    dog = meet_dog(ctx)
    dog.activate("guest")
    dog.expect_follows("guest")

    lydia.tell("host", WAIT)
    lydia.expect_waiting()
    lydia.tell("host", FOLLOW)
    lydia.expect_stops_waiting()
    lydia.end_conversation()
    lydia.expect_follows("host")
    dog.expect_follows("guest")

    with lydia.guest_trades():
        lydia.expect_pack_private_to_guest()

    lydia.tell("guest", DISMISS)
    lydia.expect_dismissed()
    dog.expect_follows("guest")
    lydia.end_conversation()
