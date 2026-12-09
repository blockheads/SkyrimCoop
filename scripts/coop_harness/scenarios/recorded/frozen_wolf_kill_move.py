"""A guest's kill move on a frozen NPC: the host's replay must not leave the NPC held by a kill move its graph never plays.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261118-121025-frozen-wolf-kill-move.jsonl, 13 calls (scripts/check_scenarios.py)
# hand-written: the recording kept only its passing detours; one forced kill-move blow in range, the wolf level with the
# guest, then what the host's refusal leaves (a plain swing, the pair ended), as GameTests pair_hold_flows.cpp does
import math

from ...common import KILL_MOVE_RANDOM, MELEE_GAP
from ...objects import AnimTrace

NAME = 'frozen-wolf-kill-move'
TAGS = ['copies', 'kill-move']
DOC = "A guest's kill move on a frozen NPC: the host's replay must not leave the NPC held by a kill move its graph never plays."


def run(ctx):
    try:
        ctx.name_players()
        ctx.stage({'players': {'guest': {'near': 'host_player', 'gap': 150}}, 'npcs': [{'name': 'wolf1', 'base': '23ABE'}], 'items': [{'who': 'guest', 'item': '139B9', 'count': 1, 'equip': True}]})
        wolf, copy = ctx.resolve('wolf1', 'host'), ctx.resolve('wolf1', 'guest')
        # Frozen as it spawned, the wolf's copy bobs up to 30 units under its owner (bugs.md, "A copy of an NPC frozen at
        # spawn bobs"), and a pair whose victim stands that far below its attacker never starts (kill-moves.md, "The
        # height a pair needs"). It lands thawed, then is frozen where it stands.
        ctx.freeze("", wolf, False)
        level = lambda: abs(ctx.place_of("client", copy)[2] - ctx.host_world(wolf)["placement"]["position"][2]) < 2
        rests = ctx.comes_to_rest(lambda: ctx.place_of("client", copy))
        ctx.wait_for("[client] the wolf's copy rests at its owner's height", lambda: rests() and level(), 5)
        ctx.freeze("", wolf)
        ctx.console_on("client", "set KillMoveRandom to 100")
        ctx.draw("client")
        ctx.console_on("", f"{wolf:08X}.damageav health {ctx.host_world(wolf)['values']['health'] - 3:.0f}")
        ctx.wait_on("client", "the wolf's copy shows it one hit from death",
                    lambda actors: (actors.get(str(copy), {}).get("health") or 100) < 5, 3)
        # The wolf turned to the guest's side, where the guest stands clear; the blow from its front (wolf kill moves).
        here, at = ctx.my_position("client"), ctx.place_of("client", copy)
        front = math.degrees(math.atan2(here[0] - at[0], here[1] - at[1])) % 360
        ctx.console_on("", f"{wolf:X}.setangle z {front:.0f}")
        ctx.wait_for("[client] the wolf's copy faces the guest", lambda: abs((math.degrees(
            ctx.actors_on("client")[str(copy)]["rotation"][2]) - front + 180) % 360 - 180) < 10, 5)
        ctx.place_before("client", copy, MELEE_GAP, front)
        level_with = lambda: abs(ctx.my_position("client")[2] - ctx.place_of("client", copy)[2]) < 10
        ctx.wait_for("[client] a blow now is a kill move on the wolf's copy, level with the guest", lambda: level_with() and (c := ctx.player_command(
            "client", {"cmd": "kill_move_check", "victim": copy})).get("should_attack_kill") and c.get("attack_target") == copy, 3)
        mark = ctx.log_trail("client", 1 << 62)[1]
        with AnimTrace(ctx, "frozen-wolf-kill-move", {"client": {0x14: "player", copy: "wolf"}}, video=False):
            # One blow. The host refuses a pair on its frozen wolf: the guest's player ends its pair and swings plainly
            # (42350; KillMoveService logs the swing only once its player is in no pair or kill move).
            ctx.attack("client")
            ctx.wait_for("[client] the refused kill move ends its pair and leaves a plain swing", lambda: any(
                "Kill move refused:" in row["text"] and "swings plainly" in row["text"] for row in ctx.log_trail("client", mark)[0]), 10)
        ctx.expect('wolf1', 'actor', within=5.0, game='host', value=True, field='state.dead', seconds=10.0)
        ctx.expect('wolf1', 'actor', within=5.0, game='host', value=False, field='state.deferred_kill', seconds=5.0)
    finally:
        ctx.console_on("client", f"set KillMoveRandom to {KILL_MOVE_RANDOM}")
        ctx.unstage()
