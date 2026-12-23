"""The guest's three-word Unrelenting Force hits the host, on the ground with ten health left. The host turns to ash, its
game keeps running and it comes back whole. Its next kill move kills the wolf, not the host: a revived player died of its
old killer (EndKillMove 38614)."""
from ...actions.fights import wolf_facing_host
from ...actions.shouts import host_lying_wounded


# hand-written: the host's game froze here. GameTests covers the other direction, only this one kills the host's own player
NAME = "shout-disintegrates-lying-host"
TAGS = ("combat", "death", "friendly-fire", "magic")
FIXTURE = "baseline"
REQUIREMENTS = ("party/between-players:R1", "party/between-players:R2", "party/who-the-player-is:R4", "features/death:R1")
TESTS = ("test_magic_evidence",)


def run(ctx):
    with host_lying_wounded(ctx) as host:
        host.hit_by_guests_shout()
        host.expect_turns_to_ash()
        host.expect_game_keeps_running()
        host.expect_comes_back_whole()

    with wolf_facing_host(ctx) as wolf:
        wolf.host_starts_kill_move()
        wolf.expect_dead()
        wolf.expect_host_outlives_kill_move()
