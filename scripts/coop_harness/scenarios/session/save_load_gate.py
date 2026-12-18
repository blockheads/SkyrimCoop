"""The host loads its game in five ways while the guest's follower is with them. Each time the party plays on through a
minute's fight: neither game freezes or stays in slow motion, the follower stays with the guest and nobody loses an item."""
from ...actions.reloads import guests_follower


# hand-written: the first playtest froze after a reload (v1-playtest-todo.md), so every kind of load is followed by play
NAME = "save-load-gate"
TAGS = ("heavy", "matrix", "save", "v1")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R3", "general/arriving-later:R1", "features/followers:R2",
                "features/time:R3")
TESTS = ("test_v1_evidence",)


def run(ctx):
    with guests_follower(ctx) as party:
        party.expect_follower_with_guest()

        party.host_quickloads()
        party_plays_on(party)
        party.host_loads_from_menu()
        party_plays_on(party)
        party.host_loads_by_name()
        party_plays_on(party)
        party.host_loads_after_wipe()
        party_plays_on(party)
        # Last, so the final fight takes place outside the inn.
        party.host_loads_door_autosave()
        party_plays_on(party)


def party_plays_on(party):
    party.expect_normal_speed()
    party.expect_follower_with_guest()
    bags = party.inventories()
    party.expect_fight_runs(seconds=60)
    party.expect_same_world()
    party.expect_inventories(bags)
    # The native package may take longer to find its target after combat.
    party.expect_follower_with_guest(seconds=30)
