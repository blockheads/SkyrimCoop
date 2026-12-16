"""The world goes on while the guest reads its journal, and the journal cannot change the host's difficulty.

With both journals open, a falling NPC still drops to the floor on both games.
"""
from ...actions.menus import amren, journal


# hand-written: watch time, gravity and difficulty while the real journal stays open
NAME = "guest-journal-keeps-world-running"
TAGS = ("gate", "menus", "physics", "ui", "world")
FIXTURE = "baseline"
REQUIREMENTS = ("features/time:R2", "features/tools:R4", "features/physics:R1", "general/same-on-every-game:R1")
TESTS = ("test_menu_evidence",)


def run(ctx):
    guest_reads_alone(ctx)
    both_read_while_amren_falls(ctx)


def guest_reads_alone(ctx):
    with journal(ctx, "guest") as guest_journal:
        guest_journal.expect_world_runs()
        guest_journal.try_other_difficulty()
        guest_journal.expect_host_difficulty()


def both_read_while_amren_falls(ctx):
    with amren(ctx) as npc, journal(ctx, "host") as host_journal, journal(ctx, "guest") as guest_journal:
        npc.lift()
        npc.expect_lifted()
        npc.expect_landed()
        host_journal.expect_still_open()
        guest_journal.expect_still_open()
