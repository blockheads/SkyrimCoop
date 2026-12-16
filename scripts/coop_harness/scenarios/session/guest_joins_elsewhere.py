"""A guest that left and walked off to Riverwood joins again. It is brought to the host's spot, and the host is not
pushed."""
from ...actions.arrival_trace import watched_host
from ...actions.visits import guest_elsewhere


# hand-written: traces every frame of the host through the arrival
NAME = "guest-joins-elsewhere"
TAGS = ("cells", "join", "session", "spawn", "v1")
FIXTURE = "baseline"
REQUIREMENTS = ("features/travel:R2", "features/travel:R3", "general/arriving-later:R1", "general/arriving-later:R4")
TESTS = ("test_join_evidence",)


def run(ctx):
    with guest_elsewhere(ctx) as guest:
        with watched_host(ctx) as host:
            guest.rejoins()
            guest.expect_brought_to_host()
            host.expect_not_pushed()
            host.expect_guest_on_spot()
        guest.expect_games_agree()
