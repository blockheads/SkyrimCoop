"""The guest sneaks behind a closed door and empties Orgnar's chest unseen, while the host stands before him at the bar.
Nobody attacks the host for it and nobody is charged.

In a playtest on 2026-11-22 Orgnar and Delphine judged the host for the guest's theft and attacked.
"""
from ...actions.inn_theft import orgnars_room


# recorded: 20261122-211134-guest-hidden-theft-host-seen.jsonl, 24 calls (scripts/check_scenarios.py)
NAME = "guest-hidden-theft-host-seen"
TAGS = ("crime", "scene")
FIXTURE = "scene"
REQUIREMENTS = ("features/crime:R1", "features/crime:E2", "party/each-players-own:R10")
TESTS = ("test_crime_evidence",)


def run(ctx):
    with orgnars_room(ctx) as room:
        room.expect_only_host_seen()
        room.guest_empties_chest()
        room.expect_theft_judged()
        room.expect_nobody_reacts(seconds=8)
