"""Each player swings at wounded, restrained NPCs until it has played every kill move a normal swing can pick.

Both games show the pair alike, the victim falls at the blow and lies alike, and the attacker walks on. A kill cam slows
both games' clocks together. Each player has its own launch. KILL_MOVES_VICTIMS selects victims for a partial
run."""
from ...actions.kill_moves import every_kill_move
from ...checks.kill_moves import clocks_slow_together, every_move_played, nobody_died, shown_alike
from ...registry import Round


# hand-written: a sweep of the game's kill move table, with random picks no recording can replay
NAME = "kill-moves-every"
TAGS = ("combat", "copies", "heavy", "kill-move", "matrix")
FIXTURE = "baseline"
REQUIREMENTS = ("features/kill-moves:R3", "general/close-enough:R1", "general/close-enough:R6", "general/once:R1", "general/same-on-every-game:R1", "features/time:R3")
TESTS = ("test_world_evidence",)


def run(ctx):
    with every_kill_move(ctx, "guest") as kill_moves:
        kill_moves.play_all()
        kill_moves.expect(nobody_died, every_move_played, shown_alike, clocks_slow_together)


def host_swings(ctx):
    """The host swings at the same table, from a fresh start."""
    with every_kill_move(ctx, "host") as kill_moves:
        kill_moves.play_all()
        kill_moves.expect(nobody_died, every_move_played, shown_alike, clocks_slow_together)


ROUNDS = (Round("kill-moves-every-host", host_swings, FIXTURE),)
