"""An NPC is removed while its copy on the guest still waits for the animation of its next step. The guest's game loads
on and does not freeze. Nor does it crash when a whole town's idles queue up the same way."""
from ...actions.clip_loads import guest_clips_held
from ...common import OUTDOOR_CELL
from ...registry import Round


# recorded: 20261117-201818-copy-deleted-while-clips-load.jsonl, 7 calls (scripts/check_scenarios.py)
# recorded: 20261128-145904-instant-clip-load-replaced.jsonl, 5 calls (scripts/check_scenarios.py)
NAME = "copy_deleted_while_clips_load"
TAGS = ("animation", "copies", "matrix")
FIXTURE = "baseline"
REQUIREMENTS = ("features/animation:E16",)
TESTS = ("test_movement_evidence",)


def run(ctx):
    with guest_clips_held(ctx) as clips:
        clips.npc_goes_as_its_copy_turns()
        clips.expect_no_load_holds_a_dead_lock()
        clips.expect_loads_finish()


def town_idles(ctx):
    """Riverwood's copies go through their idles while the guest's clips wait. Every one still loads afterwards."""
    with guest_clips_held(ctx, at=OUTDOOR_CELL) as clips:
        clips.expect_idles_load(seconds=45)


ROUNDS = (Round("instant_clip_load_replaced", town_idles, "scene"),)
