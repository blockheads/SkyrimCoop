"""The guest puts Volunruud's ceremonial axe in the door's relief. Both players see it stand there, and only the guest
reads that the sword is still missing."""
from ...actions.volunruud import empty_relief


# hand-written: the door's script has to hold the host's player before the guest tries it
NAME = "relief-takes-client-relics"
TAGS = ("cells", "inventory", "objects", "scripts")
FIXTURE = "baseline"
REQUIREMENTS = ("party/who-the-player-is:R2", "party/who-the-player-is:R7", "party/each-players-own:R8", "general/same-on-every-game:R2")
TESTS = ("test_story_evidence",)


def run(ctx):
    with empty_relief(ctx) as relief:
        relief.guest_tries_the_door()
        relief.expect_guest_gave_the_axe()
        relief.expect_axe_in_relief()
        relief.expect_only_guest_asked_for_the_sword()
        relief.expect_host_kept_no_axe()
