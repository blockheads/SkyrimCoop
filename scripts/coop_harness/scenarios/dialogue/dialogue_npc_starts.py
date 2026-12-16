"""Lydia greets the party herself, and both players see her and her list.

She does it again while the guest talks to Hulda and the host reads its journal, which closes. A third greeting
starts a conversation of its own.
"""
from ...actions.forced_greetings import lydia_and_hulda


# hand-written: the greeting is forced on the host's game, as a package does, at a chosen moment
NAME = "dialogue-npc-starts"
TAGS = ("dialogue", "gate", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("features/dialogue:R8",)
TESTS = ("test_dialogue_evidence", "test_dialogue_drives")


def run(ctx):
    with lydia_and_hulda(ctx) as (lydia, hulda):
        lydia.host.stands_beside()
        lydia.guest.stands_beside()
        lydia.greets_party()
        lydia.expect_new_conversation()
        lydia.party_leaves()

        hulda.guest.talks()
        interrupted = hulda.step()
        lydia.host_opens_journal()
        lydia.greets_party()
        second = lydia.expect_new_conversation(after=interrupted)
        lydia.party_leaves()

        lydia.greets_party()
        lydia.expect_new_conversation(after=second)
