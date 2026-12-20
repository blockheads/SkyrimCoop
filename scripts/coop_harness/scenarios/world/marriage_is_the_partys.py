"""The ceremony marries Ysolda to the party. She is both players' spouse afterwards: the guest settles where they
live, and either of them can ask her to cook."""
from ...actions.wedding import wedding_day


# hand-written: the wedding starts from its story event, because the courtship and the temple take days of play
NAME = "marriage-is-the-partys"
TAGS = ("dragonborn", "scripts", "spawn")
FIXTURE = "loaded"
CELL = "QASmoke"
REQUIREMENTS = ("party/the-partys:R2", "party/who-the-player-is:R4", "party/the-partys:E8")
TESTS = ("test_story_evidence",)


def run(ctx):
    with wedding_day(ctx) as wedding:
        wedding.ceremony_ends()
        wedding.expect_party_married()
        wedding.guest_moves_in_with_her()
        for who in ("host", "guest"):
            wedding.expect_spouse_lines(who)
