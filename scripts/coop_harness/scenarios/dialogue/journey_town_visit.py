"""The guest buys from Belethor with its own gold, and the party splits the fine for the guest's theft.

After a wait they share, the host loads an earlier save and brings both players back as they were in it."""
from ...actions.theft import guards_chest
from ...actions.town_visit import town_visit


# hand-written: one party carries its purchases, crime, clock and characters from the shop through a reload
NAME = "journey-town-visit"
TAGS = ("barter", "crime", "dialogue", "join", "journey", "known-gap", "save", "time")
FIXTURE = "baseline"
REQUIREMENTS = ("features/dialogue:R1", "features/dialogue:R5", "features/dialogue:R8", "party/each-players-own:R3", "party/each-players-own:R4", "party/each-players-own:R5", "party/each-players-own:R8", "party/the-partys:R6", "features/time:R1", "features/session:R2", "features/session:R3", "general/arriving-later:R1", "party/party-payment:R1", "party/party-payment:R4")
TESTS = ("test_travel_evidence",)


def run(ctx):
    with town_visit(ctx) as visit:
        guest_shops_at_belethors(visit)
        visit.go_home()
        party_pays_for_the_guests_theft(ctx)
        visit.guest_waits_past_midnight()
        party_returns_to_an_earlier_save(visit)


def guest_shops_at_belethors(visit):
    visit.go_to_belethor()
    visit.guest_talks_to_belethor()
    visit.expect_host_dialogue_closed()
    visit.guest_asks_whats_for_sale()
    visit.guest_buys_first_item()
    visit.expect_guest_paid_and_got_it()
    visit.guest_leaves_shop()
    visit.expect_paid_once()


def party_pays_for_the_guests_theft(ctx):
    with guards_chest(ctx) as guard:
        guard.stock()
        guard.guest_steps_into_view()
        guard.guest_takes_all()
        fine = guard.expect_party_charged()
        guard.expect_dialogue_on_both()

        purses = guard.snapshot_purses()
        guard.guest_picks("fine")
        guard.expect_party_released_by_guard()
        guard.expect_bounty_cleared()
        guard.expect_fine_split(purses, fine)


def party_returns_to_an_earlier_save(visit):
    visit.guest_carries_sweet_rolls()
    saved = visit.host_saves()
    visit.party_plays_on(saved)
    visit.host_loads(saved)
    visit.expect_loaded_from_guests_store()
    visit.expect_restored(saved)
