"""Valdr dies of his wounds in front of both players. His quest fails once, in both journals."""
from ...actions.valdr import wounded_valdr


# hand-written: his death script answers only for the quest's own Valdr, whom a fresh game has to meet first
NAME = "death-stage-runs-once"
TAGS = ("quest", "scripts", "spawn", "world")
FIXTURE = "loaded"
CELL = "QASmoke"
REQUIREMENTS = ("general/once:R1",)
TESTS = ("test_story_evidence",)


def run(ctx):
    with wounded_valdr(ctx) as valdr:
        valdr.dies()
        valdr.expect_dead_on_both()
        valdr.expect_quest_failed_once()
