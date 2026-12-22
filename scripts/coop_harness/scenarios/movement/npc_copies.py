"""The guest joins the host in Riverwood's inn and sees each NPC once, as the host has it: indoors, through the door and
back, seated, at work and walking. When it leaves, its own innkeeper and chicken return. Joining again and leaving at
once leaves nothing behind."""
from ...actions.inn_visit import MARKET, MarketVisit, riverwood_inn
from ...common import BANNERED_MARE, OUTDOOR_CELL
from ...registry import Round


# hand-written: this walk takes in ten earlier scenarios, three of them recorded
# recorded: 20261124-232504-copies-keep-place-on-arrival.jsonl, 13 calls (scripts/check_scenarios.py)
# recorded: 20261116-200857-copy-holds-furniture-prop.jsonl, 8 calls (scripts/check_scenarios.py)
# recorded: 20261206-012036-seated-owner-copy-sits.jsonl, 7 calls (scripts/check_scenarios.py)
NAME = "npc-copies"
TAGS = ("ai", "animation", "cells", "copies", "furniture", "gate", "movement", "npc", "session", "spawn", "travel")
FIXTURE = "loaded"
CELL = "RiverwoodSleepingGiantInn"
REQUIREMENTS = ("general/same-on-every-game:R1", "general/same-on-every-game:R3", "general/same-on-every-game:R4", "features/session:R4", "features/animation:R4", "general/arriving-later:R6", "general/close-enough:R5", "features/movement:R1", "features/movement:R2", "general/close-enough:R2", "features/movement:E4", "features/actors:E13", "general/arriving-later:R1", "general/arriving-later:R2", "features/animation:E9", "general/same-on-every-game:R5")
TESTS = ("test_actor_evidence",)


def run(ctx):
    visit = riverwood_inn(ctx)
    guest_joins_the_inn(visit)
    guest_leads_through_the_door_and_back(visit)
    npcs_walk_work_and_get_up(visit)
    plains_guard_is_the_hosts(visit)
    guest_leaves_and_gets_its_own_inn_back(visit)
    guest_rejoins_and_leaves_at_once(visit)


def guest_joins_the_inn(visit):
    visit.guest_spawns_a_chicken()
    visit.guest_joins()
    visit.host_spawns_a_chicken()
    visit.expect_orgnar_and_only_the_hosts_chicken()

    visit.host_moves_orgnar()
    visit.expect_orgnars_copy_follows()
    visit.expect_same_inn_for_15_seconds()


def guest_leads_through_the_door_and_back(visit):
    with visit.nobody_streaks_on_arrival():
        visit.guest_leads_outside()
    visit.expect_only_the_hosts_npcs_for_15_seconds()
    visit.expect_embry_sits_down()
    visit.expect_same_names_levels_and_races()

    with visit.nobody_streaks_on_arrival():
        visit.guest_leads_back_inside()


def npcs_walk_work_and_get_up(visit):
    visit.party_travels_to_riverwood()
    visit.expect_only_the_hosts_npcs_for_15_seconds()
    visit.expect_copies_hold_their_tools()
    visit.expect_npcs_get_up_without_shaking()


def plains_guard_is_the_hosts(visit):
    visit.party_meets_the_plains_guard()
    visit.expect_guard_has_the_hosts_name_and_level()


def guest_leaves_and_gets_its_own_inn_back(visit):
    visit.party_returns_to_the_inn()
    visit.expect_walking_seen_on_both_games()

    visit.guest_leaves()
    visit.expect_guests_own_orgnar_and_chicken()
    visit.expect_orgnar_takes_up_his_day()
    visit.expect_no_copies_left()


def guest_rejoins_and_leaves_at_once(visit):
    visit.guest_rejoins_and_leaves_at_once()
    visit.expect_first_copy_gone()


def market_and_shop(ctx):
    """Twenty of the guest's market residents become copies, and Lucan resumes his own work when the guest leaves."""
    visit = MarketVisit(ctx)
    visit.start_at_noon()
    visit.guest_joins()
    visit.expect_twenty_adopted_for_15_seconds()

    visit.enter_bannered_mare()
    for cell in (OUTDOOR_CELL, BANNERED_MARE):
        with visit.nobody_streaks_on_arrival():
            visit.guest_leads_to(cell)
    visit.return_to_market()
    visit.expect_market_after_return()

    visit.rejoin_at_lucans_shop()
    visit.leave_lucan_idle()
    visit.expect_lucan_takes_up_his_day()


ROUNDS = (Round("npc-copies-exterior", market_and_shop, "loaded", cell=MARKET),)
