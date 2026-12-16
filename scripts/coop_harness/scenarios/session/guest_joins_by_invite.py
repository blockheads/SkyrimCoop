"""A friend in a game of its own accepts a Steam invite. Each player sees the other in the party list, and the host
plays on when the friend leaves."""
from ...actions.steam_visits import steam_friends


# hand-written: needs two Steam accounts and Steam's own invite
NAME = "guest-joins-by-invite"
TAGS = ("network", "session", "spawn", "steam", "two-accounts", "ui")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R1", "features/session:R4", "features/tools:R3")
TESTS = ("test_session_probes", "test_join_evidence",)


def run(ctx):
    with steam_friends(ctx) as friends:
        visit = friends.guest_accepts_invite()
        visit.expect_panels_show_each_other()
        visit.guest_leaves()
        visit.expect_host_plays_on()
