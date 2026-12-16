"""The guest leads the party into the Bannered Mare. The host starts the inn's quests once for everyone, and the guest's
game starts none."""
from ...actions.story_arrivals import watched_story


# hand-written: only the story manager's own tickets show which arrival started a quest
NAME = "guest-location-change-starts-story"
TAGS = ("cells", "quest", "story", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("party/who-the-player-is:R1", "general/once:R1", "general/same-on-every-game:R3")
TESTS = ("test_story_evidence",)


def run(ctx):
    with watched_story(ctx) as arrival:
        arrival.guest_enters_the_inn()
        arrival.expect_host_starts_quests_once()
        arrival.expect_guest_starts_none()
