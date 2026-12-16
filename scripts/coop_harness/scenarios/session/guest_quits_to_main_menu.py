"""The guest quits to the main menu through its Journal. The host plays on alone, and the guest joins again."""
from ...actions.quit import expect_host_plays_on_alone, guest_joins_again, guest_quits_to_main_menu


# hand-written: the Journal's own Quit and fade must run while the host keeps playing
NAME = "guest-quits-to-main-menu"
TAGS = ("gate", "restart", "session")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R4",)
TESTS = ("test_v1_evidence",)


def run(ctx):
    guest_quits_to_main_menu(ctx)
    expect_host_plays_on_alone(ctx)
    guest_joins_again(ctx)
