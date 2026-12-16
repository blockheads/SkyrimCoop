"""Players who point at each other get no Talk prompt, and a sneaking player gets no Pickpocket prompt."""
from ...actions.crosshairs import players_face_to_face


# recorded: 20261123-221334-no-prompt-over-players.jsonl, 8 calls (scripts/check_scenarios.py)
NAME = "no-prompt-over-players"
TAGS = ("copies", "dialogue")
FIXTURE = "baseline"
REQUIREMENTS = ("party/between-players:R4",)
TESTS = ("test_native_followers",)


def run(ctx):
    with players_face_to_face(ctx) as players:
        players.expect_finds_player("host", "guest")
        players.expect_no_prompt("host", "guest", "Talk")
        players.expect_finds_player("guest", "host")
        players.expect_no_prompt("guest", "host", "Talk")
        with players.sneaking("guest"):
            players.expect_no_prompt("guest", "host", "Pickpocket")
