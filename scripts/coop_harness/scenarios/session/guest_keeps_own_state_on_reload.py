"""The host quickloads the party. Each player keeps its own favorites and the guest its view, injury and blessing. The
guest's restored key equips Flames, and its favorites, blessing and hands survive a rejoin."""
from ...actions.personal_state import personal_states


# recorded: 20261123-204109-guest-keeps-own-state-on-reload.jsonl, 42 calls (scripts/check_scenarios.py)
# hand-written: checks both players' settings together around one quickload
NAME = "guest_keeps_own_state_on_reload"
TAGS = ("join", "load", "records", "save", "session")
FIXTURE = "baseline"
REQUIREMENTS = ("features/session:R2", "features/session:R3", "party/each-players-own:R2", "party/each-players-own:R6")
TESTS = ("test_join_evidence",)


def run(ctx):
    with personal_states(ctx) as players:
        players.guest_walks_in_third_person()
        players.guest_is_blessed_and_hurt()
        players.players_choose_favorites()
        players.expect_host_keeps_guest_sword()

        players.host_quickloads()
        players.expect_both_restored()
        players.guest_presses_flames_key()
        players.expect_flames_beside_axe()

        players.guest_rejoins()
        players.expect_guest_kept_favorites_and_blessing()
        players.expect_flames_beside_axe()
