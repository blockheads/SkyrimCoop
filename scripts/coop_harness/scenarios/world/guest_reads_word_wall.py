"""Whoever looks at Bleak Falls Barrow's word wall first teaches both players the word and wakes the draugr, even when
the guest was there before and looked away."""
from ...actions.bleak_falls import word_wall


# recorded: 20261127-215304-guest-reads-word-wall.jsonl, 19 calls (scripts/check_scenarios.py)
NAME = "guest-reads-word-wall"
TAGS = ("own-checks", "scene")
FIXTURE = "scene"
REQUIREMENTS = ("party/the-partys:R3", "party/who-the-player-is:R3", "features/world:E7", "features/world:E8")
TESTS = ("test_story_evidence",)


def run(ctx):
    with word_wall(ctx) as wall:
        guest_reads_it(wall)
        wall.start_over()
        guest_looks_away_first(wall)
        wall.start_over()
        host_reads_it(wall)


def guest_reads_it(wall):
    wall.looks("guest")
    wall.expect_read_by_party()


def guest_looks_away_first(wall):
    wall.guest_looks_at_the_draugr()
    wall.expect_still_unread()
    wall.looks("host")
    wall.expect_read_by_party()


def host_reads_it(wall):
    wall.looks("host")
    wall.expect_read_by_party()
