"""The host resurrects a dead NPC with a console command. The NPC then draws its sword and swings at the host on both
games."""
from ...actions.fights import fighter


# hand-written: a player has no way to resurrect an NPC, so the console does it
NAME = "death-host-npc"
TAGS = ("spawn", "values")
FIXTURE = "baseline"
REQUIREMENTS = ("general/same-on-every-game:R1", "general/same-on-every-game:R2", "general/arriving-later:R1")
TESTS = ("test_combat_evidence",)


def run(ctx):
    with fighter(ctx) as npc:
        npc.takes_sword()
        npc.is_killed()
        npc.expect_dead()
        npc.lies_still()
        npc.is_resurrected()
        npc.expect_alive()
        npc.stands_up()

        npc.rearms_with_sword_only()
        npc.expect_copy_holds_sword()
        with npc.attacking_host():
            npc.expect_draws_and_swings()
