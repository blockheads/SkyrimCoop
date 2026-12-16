"""The guest holds Flames on the host's Lydia. The host sees the guest cast, both games show her burn with the same
health, and the fire goes out on both once the guest lets go."""
from ...actions.fights import lydia_facing_flames


# hand-written: the copy's health is compared all through the stream, where a second application would show
NAME = "flames-client-hits-host-npc"
TAGS = ("combat", "magic", "values")
FIXTURE = "baseline"
REQUIREMENTS = ("general/own-game-first:R3", "features/magic:R1", "general/once:R1", "features/combat:R2", "general/same-on-every-game:R4", "general/same-on-every-game:R1", "general/same-on-every-game:R2")
TESTS = ("test_combat_evidence", "test_magic_evidence")


def run(ctx):
    with lydia_facing_flames(ctx) as lydia:
        with lydia.guest_casting_flames():
            lydia.expect_guest_seen_casting()
            lydia.expect_only_host_hurts_her()
            lydia.expect_burning()
        lydia.expect_hit_shown()
        lydia.expect_fire_out()
