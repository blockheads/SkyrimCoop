"""Every way the host saves and loads brings both players back, a guest's own saves and loads are refused, and
the host's save keeps an absent guest's character through a solo overwrite."""
from ...actions.party_save import party_saves


# hand-written: track both characters and the actual files through a solo overwrite and rejoin
NAME = "party-save"
TAGS = ("inventory", "join", "save", "session", "v1")
FIXTURE = "loaded"
CELL = "RiverwoodSleepingGiantInn"
REQUIREMENTS = ("features/session:R2", "features/session:R3", "features/session:R4", "general/arriving-later:R1", "party/each-players-own:R8")
TESTS = ("test_party_save", "test_save_evidence")


def run(ctx):
    with party_saves(ctx) as party:
        party.joins()
        named_saves_restore_both_players(party)
        first = older_journal_save_loads_below_a_quicksave(party)
        manual = journal_overwrite_restores_both_players(party, first)
        auto = door_autosave_restores_both_players(party)
        guest_cannot_save(party)
        absent_guest_survives_a_solo_overwrite(party, manual, auto)
        return {"guest": party.original}


def named_saves_restore_both_players(party):
    party.players_move_apart()
    party.plays_on(11)
    party.saves_and_loads_by_name(spawn=True)
    # The first load retired the original copies. A replay of its save would miss this gold.
    party.plays_on(11)
    party.saves_and_loads_by_name(spawn=False)


def older_journal_save_loads_below_a_quicksave(party):
    party.plays_on(11)
    characters = party.readies_characters()
    with party.expect_guest_receives_save():
        first = party.saves_in_journal()

    party.plays_on(11)
    with party.expect_no_world_update():
        quick = party.quicksaves()
    party.plays_on(3)
    party.quickloads()
    party.expect_restored(quick)

    party.plays_on(3)
    party.moves_past(characters)
    party.loads_from_journal(row=1)
    party.expect_restored(first)
    party.expect_characters(characters)
    party.deletes(quick)
    return first


def journal_overwrite_restores_both_players(party, first):
    party.plays_on(13)
    manual = party.overwrites(first)
    party.plays_on(3)
    party.loads_from_journal()
    party.expect_restored(manual)
    return manual


def door_autosave_restores_both_players(party):
    party.plays_on(11)
    auto = party.takes_inn_door()
    outside = party.expect_outside_inn()
    party.plays_on(3)
    party.loads_from_journal()
    party.expect_restored(auto)
    party.expect_outside_inn(outside)
    return auto


def guest_cannot_save(party):
    with party.expect_guest_save_refused():
        party.guest_saves_in_journal()
    with party.expect_guest_save_refused():
        party.guest_quicksaves()
    party.expect_still_together()


def absent_guest_survives_a_solo_overwrite(party, manual, auto):
    # A balance absent from every save and from the guest's own solo game.
    party.plays_on(17)
    character = party.guest_character()
    party.guest_leaves()
    party.expect_guest_home()
    party.stops_hosting()
    party.expect_guest_kept()

    party.deletes(auto)  # Leave exactly one save to overwrite.
    party.host_earns(19)
    solo = party.overwrites(manual)
    party.host_earns(7)
    party.loads_from_journal()
    party.expect_solo_restored(solo)

    party.hosts_again()
    party.expect_guest_kept()
    offered = party.guest_rejoins(character)
    party.expect_rejoined(character, offered)
