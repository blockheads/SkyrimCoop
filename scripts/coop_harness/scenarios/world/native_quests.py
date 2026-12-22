"""Quest stages, completion and random targets reach the guest's journal when it joins and during play.

Only the host runs a stage's script, and a guest's own script cannot set a shared stage.
"""
from ...actions.pickup import connect
from ...actions.native_quests import fresh_quests
from ...registry import Round


# hand-written: compare both journals across admission and the host's live quest updates
NAME = "native-quests"
TAGS = ("quest", "quests", "scripts", "world")
FIXTURE = "loaded"
CELL = "QASmoke"
REQUIREMENTS = ("party/the-partys:R1", "general/arriving-later:R1", "general/arriving-later:R3", "general/once:R1", "general/same-on-every-game:R3", "general/same-on-every-game:R5", "party/who-the-player-is:R1")
TESTS = ("test_native_quests", "test_story_evidence")


def run(ctx):
    with fresh_quests(ctx) as (lute, claw, companions):
        lute.host_resets()
        lute.host_sets_stage(15)
        lute.expect_only_host_at_stage_15()
        claw.host_starts()
        claw.host_completes()
        claw.expect_only_host_completed()
        companions.host_stops()
        companions.host_starts()
        companions.expect_only_host_started()

        connect(ctx)
        lute.expect_joined_at_stage_15()
        claw.expect_joined_completed()
        companions.expect_joined_with_host_targets()

        lute.guest_tries_stage(20)
        lute.expect_guest_refused()
        lute.host_sets_stage(20)
        lute.expect_objective_shown()
        lute.host_completes()
        lute.expect_completed()
        lute.host_resets()
        lute.expect_reset()

        # A guest's world script (no caller, no player's action) is not a personal stage request: the host's runs it.
        lute.guest_world_script_sets_stage(15)
        lute.expect_guest_world_script_ignored()
        lute.host_world_script_sets_stage(15)
        lute.expect_host_ran_its_script_stage()
        lute.host_resets()
        lute.expect_reset()

        companions.host_stops()
        companions.expect_stopped()


def job_starts_in_session(ctx):
    """The host starts the job after the guest joined: the guest takes its random targets live. A fresh process: Skyrim
    (vanilla too) leaves CR03 in StageWait when it is started again after a stop (docs/re/systems/quest-change-form.md)."""
    with fresh_quests(ctx) as (_, _, companions):
        connect(ctx)
        companions.host_starts()
        companions.expect_host_targets()
        companions.host_stops()
        companions.expect_stopped()


ROUNDS = (Round("native-quests-job-in-session", job_starts_in_session, FIXTURE, CELL),)
