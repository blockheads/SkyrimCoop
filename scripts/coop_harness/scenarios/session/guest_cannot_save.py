"""A guest cannot save or load. The console, the quick keys, the Journal and an inn door each tell the guest alone why,
the second door stays quiet, and its Load menu is empty. Its files stay as they were and the host can still save."""
from ...actions.save_refusals import new_guest_visit


# hand-written: counts each refusal in both chats and compares the guest's save folder
NAME = "guest-cannot-save"
TAGS = ("gate", "join", "menus", "save", "session", "ui")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R3", "features/tools:R2")
TESTS = ("test_join_reload",)


def run(ctx):
    with new_guest_visit(ctx) as guest:
        saves_are_refused(guest)
        loads_are_refused(guest)
        door_autosaves_are_refused_once(guest)

        guest.expect_same_visit()
        guest.expect_own_saves_untouched()
        guest.expect_host_can_save()


def saves_are_refused(guest):
    guest.saves_in_console()
    guest.expect_save_refused("console save")
    guest.quicksaves()
    guest.expect_save_refused("quicksave")
    guest.saves_in_journal()
    guest.expect_save_refused("Journal save")


def loads_are_refused(guest):
    guest.loads_in_console()
    guest.expect_load_refused("console load")
    guest.quickloads()
    guest.expect_load_refused("quickload")
    guest.expect_empty_load_menu()


def door_autosaves_are_refused_once(guest):
    guest.goes_to_inn()
    guest.leaves_inn()
    guest.expect_save_refused("first door autosave")
    guest.enters_inn()
    guest.expect_no_second_notice("second door autosave")
