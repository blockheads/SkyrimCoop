"""The party fast travels, enters the inn and goes on to a barrow, where the guest's step moves a pressure plate.

Each player kills a wolf and gets the credit. The guest keeps what it loots from the body and the chest, gold
included, and both journals follow one quest."""
from ...actions.dungeon import dungeon_trip
from ...common import GOLD, SWEETROLL


# hand-written: follow one party through travel, two fights, two containers and a quest without a reset between them
NAME = "journey-dungeon-trip"
TAGS = ("cells", "combat", "inventory", "journey", "magic", "objects", "quest", "travel")
FIXTURE = "baseline"
REQUIREMENTS = ("features/travel:R1", "features/time:R1", "party/who-the-player-is:R1", "general/same-on-every-game:R1", "party/each-players-own:R3", "party/each-players-own:R5", "party/each-players-own:R8", "party/the-partys:R1", "general/once:R1")
TESTS = ("test_travel_evidence",)


def run(ctx):
    with dungeon_trip(ctx) as trip:
        party_travels_to_the_inn(trip)
        guest_steps_on_a_plate(trip)
        trip.go_home()
        host_kills_a_wolf_the_guest_loots(trip)
        guest_kills_a_wolf_with_firebolt(trip)
        guest_empties_the_chest(trip)
        quest_advances_for_both(trip)


def party_travels_to_the_inn(trip):
    # Not the river: its wolves fight the host on arrival and Skyrim refuses the trip (20261220-052054, 052443).
    trip.go_to("Chillfurrow Farm", "cow Tamriel 6 -3")
    trip.fast_travel_to_riverwood("host")
    trip.expect_hours_pass("host")

    trip.look_apart()
    trip.enter_inn("guest")
    trip.expect_same_view()


def guest_steps_on_a_plate(trip):
    trip.go_to_barrow()
    trip.guest_crosses_plate()
    trip.expect_guest_plate_quiet()
    trip.expect_together()


def host_kills_a_wolf_the_guest_loots(trip):
    with trip.wolf(sweet_rolls=2) as wolf:
        wolf.killed_with_sword_by_host()
        wolf.expect_kill_credited()
        wolf.expect_same_body()
        wolf.attacker_sheathes()

        bags = trip.bags()
        wolf.looted_by_guest()
        wolf.expect_body_empty()
        bags.expect_gained(SWEETROLL, guest=2, host=0)


def guest_kills_a_wolf_with_firebolt(trip):
    with trip.wolf() as wolf:
        wolf.killed_with_firebolt_by_guest()
        wolf.expect_kill_credited()
        wolf.expect_same_body()
        wolf.attacker_sheathes()


def guest_empties_the_chest(trip):
    bags = trip.bags()
    gold = trip.fill_chest(sweet_rolls=2, gold=50)
    trip.guest_empties_chest()
    trip.expect_chest_empty()
    bags.expect_gained(SWEETROLL, guest=2, host=0)
    bags.expect_gained(GOLD, guest=gold, host=0)


def quest_advances_for_both(trip):
    trip.reset_lute_quest()
    # A guest's world script is not a personal stage request (Dispatch::PapyrusCall::Suppress): the host's runs it.
    trip.guest_world_script_sets_stage(15)
    trip.expect_guest_world_script_ignored()
    trip.host_world_script_sets_stage(15)
    trip.expect_stage_done(15)
    trip.expect_host_ran_its_script_stage()
    trip.host_sets_stage(20)
    trip.expect_stage_done(20)
    trip.expect_objective_and_one_stage_script()
