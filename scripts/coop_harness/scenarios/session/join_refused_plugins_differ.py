"""A guest with one mod too many asks to join. Both players are told why it cannot, and the guest joins once its mods
match. A full party refuses it just as clearly."""
from ...actions.refused_join import guest_joins, guest_with_extra_mod


# hand-written: the two games really load different plugins, and the refusal is read and clicked at the main menu
NAME = "join-refused-plugins-differ"
TAGS = ("join", "restart", "session", "ui")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R6",)
TESTS = ("test_session_evidence",)


def run(ctx):
    with guest_with_extra_mod(ctx) as guest:
        guest.asks_host()
        guest.expect_extra_mod_named()
        guest.expect_host_told()
        guest.expect_host_undisturbed()
        guest_reads_the_reason(guest)

        guest.asks_full_party()
        guest.expect_party_full()
        guest_reads_the_reason(guest)
    guest_joins(ctx)


def guest_reads_the_reason(guest):
    guest.expect_reason_shown()
    guest.copies_reason()
    guest.expect_reason_copied()
    guest.goes_back()
    guest.expect_at_main_menu()
