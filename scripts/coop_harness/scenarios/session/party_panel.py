"""Each player's list shows the other one: its name, the host's badge, its health and its level. It stays right through a
hot reload of the mod, a level gained and a death."""
from ...actions.party_panel import PartyList


# hand-written: the list fades when nothing happens, so each reading follows a change the players can see
NAME = "party-panel"
TAGS = ("gate", "reload", "session", "ui")
FIXTURE = "baseline"
REQUIREMENTS = ("features/tools:R3", "general/same-on-every-game:R2")
TESTS = ("test_session_evidence",)


def run(ctx):
    party = PartyList(ctx)
    with party.hurt("host", "guest"):
        party.expect_everyone_listed("while hurt")
    party.reload_mod()
    party.expect_everyone_listed("after a hot reload")

    new_level_is_listed(party, "guest")
    new_level_is_listed(party, "host")

    party.dies("guest")
    party.expect_listed_dead("guest")
    party.expect_listed_alive("guest")


def new_level_is_listed(party, player):
    with party.hurt(player):
        party.expect_level_listed(player)
        party.levels_up(player)
    party.expect_level_listed(player)
    party.expect_copy_levels_up(player)
