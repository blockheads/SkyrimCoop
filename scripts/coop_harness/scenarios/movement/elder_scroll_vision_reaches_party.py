"""Reading the Elder Scroll at the Throat of the World takes both players into the vision, with the guest following the
host.

The vision is a scripted fight that Skyrim keeps in motion (tag host-moving-bodies): a corpse still awake on the host
at the end comparison's deadline is listed as not compared; awake on the guest only, or asleep and apart, fails.
Last motion of the vision's corpses, seconds after they appear (2026-12-18):

    one game, boot 1     1019A9/DE 37.2   DD/F2/F3 25.7
    one game, boot 2     1019A9/DE 38.4   DD/F2/F3 36.4
    one game, boot 3     1019A9/DE 37.6   F2/F3 13.8, DD 0.9
    host in a session    1019A9/DE 37.8   DD/F2/F3 15.1

Cell trace 20261218-055116 (one game): MQ206 stage 35 (the fight) at 29.2 s after setstage, 40 at 41.5 s, 42 at
55.0 s. The corpses' island (A9, DE and their weapons) woke at 38.9 s with no event on any of them, only Hakon and
the dragon hitting each other; in a session bodies were still waking 30 s after stage 40."""
from ...actions.main_quest import throat_of_the_world


# hand-written: the trip's messages have to be recorded from before the Scroll is read
NAME = "elder-scroll-vision-reaches-party"
TAGS = ("late-save", "quests", "scripts", "travel", "host-moving-bodies")
FIXTURE = "saved-story"
SAVE = "LateAfterElderKnowledge"
REQUIREMENTS = ("party/who-the-player-is:R6", "features/travel:R1")
TESTS = ("test_story_evidence",)


def run(ctx):
    with throat_of_the_world(ctx) as scroll:
        scroll.host_reads_it()
        scroll.expect_party_in_the_vision()
        scroll.expect_guest_followed_the_host()
