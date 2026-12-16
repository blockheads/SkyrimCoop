"""The dead guest watches the host kill a wolf with a kill move. Its view stays outside, clear and on the host throughout."""
from ...actions.fallen import falling_player
from ...actions.fights import wolf_facing_host


# hand-written: every view during the kill move is judged, not one before and one after
NAME = "spectator-watches-kill-move"
TAGS = ("camera", "combat", "death")
FIXTURE = "baseline"
REQUIREMENTS = ("features/spectating:R1",)
TESTS = ("test_combat_evidence",)


def run(ctx):
    with wolf_facing_host(ctx) as wolf, falling_player(ctx, "guest") as guest:
        guest.is_killed()
        guest.expect_watching()
        wolf.host_starts_kill_move()
        wolf.expect_clear_view_of_kill_move(guest)
        wolf.expect_dead()
        guest.expect_back()
        guest.expect_in_control()
