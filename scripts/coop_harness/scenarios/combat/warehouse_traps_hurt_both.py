"""Each kind of trap in the game's trap warehouse hurts the player caught in it on that player's own game.

Both players meet the fire plate, falling rocks and poison gas. The mace swings at the guest, and the host pulls the
lever that drops the logs on the guest."""
from ...actions.traps import trap_warehouse
from ...registry import Round


# recorded: 20261123-185606-warehouse-traps-hurt-both.jsonl, 10 calls (scripts/check_scenarios.py)
NAME = "warehouse_traps_hurt_both"
TAGS = ("magic", "matrix", "physics", "scene", "traps")
FIXTURE = "scene"
REQUIREMENTS = ("general/own-game-first:R3", "party/who-the-player-is:R1", "features/magic:R1")
TESTS = ("test_world_evidence",)


def run(ctx):
    with trap_warehouse(ctx) as warehouse:
        caught(warehouse.fire_plate, "guest")
        caught(warehouse.rocks, "guest")
        caught(warehouse.mace, "guest")
        caught(warehouse.fire_plate, "host")
        caught(warehouse.logs, "guest", by="host")
        for _ in range(2):
            caught(warehouse.gas_plate, "guest")
        warehouse.gas_plate.send_far("guest")  # The host starts from the same place.
        for _ in range(2):
            caught(warehouse.gas_plate, "host")


def rocks_hurt_host(ctx):
    """In its own launch: rocks from the guest's trap can roll onto the host's tripwire."""
    with trap_warehouse(ctx) as warehouse:
        caught(warehouse.rocks, "host")


ROUNDS = (Round("warehouse-rocks-hurt-host", rocks_hurt_host, FIXTURE),)


def caught(trap, victim, *, by=None):
    trap.set_off(victim=victim, by=by or victim)
    trap.expect_hurt(victim)
