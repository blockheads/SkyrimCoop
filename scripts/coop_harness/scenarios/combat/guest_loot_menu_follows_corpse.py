"""The guest takes the clothes off dead Belethor and keeps the menu open. They leave the body on both games, only the
guest gains them and the open list shows them once, as the guest's."""
from ...actions.corpses import slain_merchant


# recorded: 20261122-225822-guest-loot-menu-follows-corpse.jsonl, 20 calls, tidied: the spawn's ids, no exploration (scripts/check_scenarios.py)
NAME = "guest-loot-menu-follows-corpse"
TAGS = ("death", "inventory", "items")
FIXTURE = "baseline"
REQUIREMENTS = ("features/items:R1",)
TESTS = ("test_magic_evidence",)


def run(ctx):
    with slain_merchant(ctx) as loot:
        loot.guest_takes_clothes()
        loot.expect_only_guest_gains_clothes()
        loot.expect_open_list_shows_them_once()
