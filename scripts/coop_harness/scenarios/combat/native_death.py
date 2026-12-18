"""When both players are dead nothing loads until the host picks a save, and that load brings both back alive, at normal
speed. The same save loaded in ordinary play brings back the guest still dead. It follows the host out of the inn and
comes back there with all it had but its timed blessing."""
from ...actions.native_death import inn_party


# hand-written: one save made during a death is loaded both after a wipe and in ordinary play
NAME = "native-death"
TAGS = ("death", "save", "travel")
FIXTURE = "loaded"
CELL = "RiverwoodSleepingGiantInn"
REQUIREMENTS = ("features/respawn:R1", "features/respawn:R2", "features/respawn:R3", "features/spectating:R3", "features/spectating:R4", "features/session:R3", "features/time:R3", "general/arriving-later:R1")
TESTS = ("test_combat_evidence", "test_party_save")


def run(ctx):
    with inn_party(ctx) as party:
        party.joins()
        party.guest_readies_firebolt_and_blessing()
        party.guest_dies()
        party.expect_guest_counting()
        party.expect_guest_recorded_dead()
        saved = party.saves_in_journal()
        party.expect_guest_counting(seconds=2)

        host_loads_after_a_wipe(party, saved)
        party.plays_on(3)
        dead_guest_follows_the_host_outside(party, saved)


def host_loads_after_a_wipe(party, saved):
    party.host_dies()
    party.expect_wipe_waits_for_the_host()
    party.loads_from_journal()
    party.expect_restored(saved)
    party.expect_both_alive()
    party.expect_normal_speed()


def dead_guest_follows_the_host_outside(party, saved):
    party.loads_from_journal()
    party.expect_loaded()
    party.expect_guest_counting()
    party.host_takes_door()
    party.expect_dead_guest_follows()
    party.expect_guest_back_outside()
    party.expect_only_blessing_lost()
    party.keeps_door_autosave()
    party.expect_restored(saved)
