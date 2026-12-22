"""Each player hits the other with a sword, an arrow and a Firebolt. Every one lands once and starts no fight. Then the
host kills the guest, first with a plain swing and then with a kill move, and both games name the killer."""
from ...actions.duels import duel, plain_swings
from ...actions.fallen import falling_player


# hand-written: each hit is compared with the damage its attacker's game asked for
NAME = "friendly-fire-guest-lands-once"
TAGS = ("animation", "combat", "death", "gate", "magic", "physics", "values")
FIXTURE = "baseline"
REQUIREMENTS = ("party/between-players:R1", "general/once:R1", "general/own-game-first:R3", "party/between-players:R3", "features/death:R1", "features/spectating:R1", "features/respawn:R1", "features/physics:R1", "features/kill-moves:R3", "general/once:R3", "general/close-enough:R6")
TESTS = ("test_combat_evidence",)


def run(ctx):
    every_weapon_lands_once(ctx, attacker="guest", victim="host")
    every_weapon_lands_once(ctx, attacker="host", victim="guest")
    plain_swing_kills(ctx, attacker="host", victim="guest")
    kill_move_kills(ctx, attacker="host", victim="guest")


def every_weapon_lands_once(ctx, *, attacker, victim):
    with duel(ctx, attacker=attacker, victim=victim) as fight:
        fight.hits_with_sword()
        fight.expect_one_hit()
        fight.hits_with_arrow()
        fight.expect_one_hit()
        fight.hits_with_firebolt()
        fight.expect_one_firebolt()


def plain_swing_kills(ctx, *, attacker, victim):
    with plain_swings(ctx), duel(ctx, attacker=attacker, victim=victim) as fight, falling_player(ctx, victim) as player:
        fight.steps_up_with_sword()
        fight.wounds_victim()
        fight.swings()
        player.expect_dead(seconds=5)
        fight.expect_no_kill_move()
        fight.expect_killer_named()
        player.expect_watching()
        player.expect_back()
        player.expect_in_control()


def kill_move_kills(ctx, *, attacker, victim):
    with duel(ctx, attacker=attacker, victim=victim) as fight, falling_player(ctx, victim) as player:
        fight.steps_behind_with_sword()
        fight.wounds_victim()
        with fight.backstab_on_the_move() as backstab:
            backstab.expect_death_after_the_blow()
            player.expect_dead()
            backstab.expect_same_fall()
        fight.expect_killer_named()
        player.expect_back()
        player.expect_in_control()
        player.expect_bodies_stand()
