"""The guest restyles and renames its character in the race menu, then becomes a vampire. The host sees each new look."""
from ...actions.looks import changing_looks


# hand-written: compares the chosen face, body and tints with the host's copy
NAME = "guest-changes-looks-in-session"
TAGS = ("join", "session", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("general/same-on-every-game:R4", "party/each-players-own:R1", "features/actors:E4", "features/actors:E16")
TESTS = ("test_join_evidence",)


def run(ctx):
    with changing_looks(ctx) as guest:
        guest.restyles_in_race_menu()
        guest.expect_host_sees_new_face()

        guest.becomes_vampire()
        guest.expect_host_sees_vampire()
