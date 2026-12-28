"""A trap hurts the player standing in it on that player's own game, whoever set it off.

One player holds the trigger of Bleak Falls Barrow's swinging blades or Morvunskar's flame jets while the other stands
in them. A wrong pull of the pillar lever shoots the puller. The guest wakes a statue whose fire burns only the guest.
"""
from ...actions.objects import fire_statue
from ...actions.traps import bleak_falls_barrow, morvunskar


# recorded: 20261123-145857-bleak-falls-traps.jsonl, 16 calls (scripts/check_scenarios.py)
# recorded: 20261123-154300-flames-hurt-both.jsonl, 6 calls (scripts/check_scenarios.py)
# recorded: 20261123-152940-darts-hurt-puller.jsonl, 5 calls (scripts/check_scenarios.py)
NAME = "scythes_hurt_both"
TAGS = ("cells", "combat", "magic", "scene", "scripts", "traps")
FIXTURE = "scene"
REQUIREMENTS = ("general/own-game-first:R3", "party/who-the-player-is:R1", "features/magic:R1", "general/same-on-every-game:R2", "party/who-the-player-is:R2", "general/same-on-every-game:R3")
TESTS = ("test_world_evidence",)


def run(ctx):
    with bleak_falls_barrow(ctx) as barrow:
        one_holds_the_trigger_and_the_other_is_hurt(barrow.blades)
        darts_hit_whoever_pulls_the_lever(barrow.darts)
    with morvunskar(ctx) as fort:
        one_holds_the_trigger_and_the_other_is_hurt(fort.flame_jets, victims=("guest", "host"))
    with fire_statue(ctx) as statue:
        statue_burns_only_the_guest(statue)


def one_holds_the_trigger_and_the_other_is_hurt(trap, victims=("host", "guest")):
    for victim in victims:
        holder = "host" if victim == "guest" else "guest"
        for _ in range(2):  # a swing can pass a standing player by
            trap.set_off(victim=victim, by=holder)
        trap.expect_hurt_at_least_once(victim, rounds=2)


def darts_hit_whoever_pulls_the_lever(darts):
    for puller in ("guest", "host"):
        for _ in range(3):
            darts.set_off(victim=puller, by=puller)
        darts.expect_hurt_at_least_once(puller, rounds=3)


def statue_burns_only_the_guest(statue):
    statue.guest_walks_into_trigger()
    statue.expect_only_the_guest_hit()
    statue.expect_guest_trigger_idle()
    statue.expect_guest_burns()
