"""A friend new to the host accepts a Steam invite at the main menu and creates a character. Both games show the
same face, clothes and spells, and the next invite brings that character back."""
from ...actions.steam_visits import steam_friends


# hand-written: needs two Steam accounts and the whole character creator, which the recorder does not drive
NAME = "first-time-join-by-invite"
TAGS = ("network", "join", "save", "session", "steam", "two-accounts")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R1", "features/session:R2", "general/same-on-every-game:R4", "features/actors:E4")
TESTS = ("test_join_evidence",)


def run(ctx):
    with steam_friends(ctx, guest_at_main_menu=True) as friends:
        visit = friends.guest_accepts_invite(new_character=True)
        rinara = visit.new_character()
        rinara.expect_same_on_both_games()
        rinara.expect_starting_clothes()
        rinara.expect_starting_spells()
        rinara.expect_host_keeps()

        friends.host_saves()
        visit.guest_leaves()
        visit.expect_host_plays_on()

        friends.guest_restarts_at_main_menu()
        friends.guest_accepts_invite(returning=rinara)
        rinara.expect_returned()
