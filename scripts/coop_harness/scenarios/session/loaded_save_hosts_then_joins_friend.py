"""A player who loaded a save and hosts alone accepts a friend's invite. It leaves its own session and joins the
friend's, whose chat announces it."""
from ...actions.steam_visits import steam_friends


# hand-written: needs two Steam accounts with an invite in each direction
NAME = "loaded-save-hosts-then-joins-friend"
TAGS = ("session", "steam", "two-accounts", "ui")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R1", "features/tools:R2")
TESTS = ("test_join_evidence",)


def run(ctx):
    with steam_friends(ctx) as friends:
        friends.guest_loads_own_save()
        own_lobby = friends.guest_hosts_alone()

        visit = friends.guest_accepts_invite()
        visit.expect_left_lobby(own_lobby)
        visit.expect_host_told()
        visit.guest_leaves()
        visit.expect_host_plays_on()
