"""Lydia turns to whichever player talks to her.

When the guest leaves a conversation they share, she looks at the host.
"""
from ...actions.party_dialogue import conversation
from ...common import LYDIA


# recorded: 20261113-090948-npc-looks-at-guest-talker.jsonl, 7 calls (scripts/check_scenarios.py)
# recorded: 20261113-101954-npc-turns-body-to-guest-talker.jsonl, 12 calls (scripts/check_scenarios.py)
# hand-written: the host joins and the guest leaves, from npc-turns-when-talker-leaves (merged here, same staging)
NAME = "npc-looks-at-guest-talker"
TAGS = ("ai", "dialogue")
FIXTURE = "baseline"
REQUIREMENTS = ("features/dialogue:R7", "features/head-tracking:R1", "features/head-tracking:R3", "features/head-tracking:R4")
TESTS = ("test_native_followers", "test_graph_drives")


def run(ctx):
    with conversation(ctx, LYDIA, host_gap=150) as lydia:
        lydia.enter("host")
        lydia.expect_faces("host")
        lydia.leave("host")

        lydia.enter("guest")
        lydia.expect_faces("guest")
        lydia.expect_looks_at("guest")

        lydia.enter("host")
        lydia.leave("guest")
        lydia.expect_looks_at("host")
