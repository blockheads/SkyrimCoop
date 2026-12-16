"""The spike wall in Bleak Falls Barrow hurts whoever steps on its plate, every time.

The host waits rooms away while the guest steps on it. The wall used to swing once and then stay still there."""
from ...actions.traps import bleak_falls_barrow


# recorded: 20261123-134158-spike-wall-hurts-guest.jsonl, 5 calls (scripts/check_scenarios.py)
NAME = "spike_wall_hurts_both"
TAGS = ("combat", "scene", "traps")
FIXTURE = "scene"
REQUIREMENTS = ("general/own-game-first:R3", "party/who-the-player-is:R1")
TESTS = ("test_world_evidence",)


def run(ctx):
    with bleak_falls_barrow(ctx) as barrow:
        barrow.spike_wall.send_far("host")
        for player in ("guest", "host"):
            for _ in range(4):
                barrow.spike_wall.set_off(victim=player, by=player)
                barrow.spike_wall.expect_hurt(player)
