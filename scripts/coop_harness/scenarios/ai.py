"""What the guest and its player see when the host's Vilkas changes his AI."""
from contextlib import contextmanager

from ..checks import actors
from ..checks.inventory import equals
from ..checks.session import differences
from ..common import POTENTIAL_MARRIAGE, SANDBOX_1024, SANDBOX_256, VILKAS
from ..errors import Inconclusive, cleanup
from ..evidence import check, until


def scenario_copy_runs_owners_package(ctx):
    """Dialogue reads the condition. Plugins also read the running slot directly."""
    try:
        ctx.stage_host_npc(VILKAS)
        for package in (SANDBOX_256, SANDBOX_1024):
            ctx.player_command("", {"cmd": "put_package", "actor": VILKAS, "package": package})
            check(ctx, f"[host] Vilkas runs {package:X}", ctx.is_current_package("", VILKAS, package),
                  lambda current: equals(current, True, "GetIsCurrentPackage"), setup=True)
            until(ctx, f"[guest] Vilkas runs {package:X}", lambda: guest_package(ctx, package),
                  lambda row: actors.package(row, package), 3)
    finally:
        with cleanup(ctx):
            ctx.release_host_npc(VILKAS)


def guest_package(ctx, package):
    # ai_state and ai belong to the same actor snapshot.
    row = ctx.actor_state("client", VILKAS)
    return dict(package=(row.get("ai_state") or {}).get("package"),
                current=ctx.is_current_package("client", VILKAS, package),
                running_package=(row.get("ai") or {}).get("running_package"))


def scenario_copy_in_owners_combat(ctx):
    """The copy must expose IsInCombat, GetCombatState and the persistent target handle."""
    with fighting_vilkas(ctx):
        ctx.console_on("", f"{VILKAS:X}.startcombat player")
        wait_combat(ctx, "", VILKAS, True, 5, setup=True)
        until(ctx, "[guest] Vilkas fights the host's character", lambda: combat_pair(ctx), actors.combat_copy, 3)
        ctx.console_on("", f"{VILKAS:X}.stopcombat")
        wait_combat(ctx, "", VILKAS, False, 5, setup=True)
        wait_combat(ctx, "client", VILKAS, False, 3)


def combat_pair(ctx):
    guest = ctx.game("client").read_status(live=True) or {}
    if not isinstance(guest.get("actors"), dict):
        raise Inconclusive("no guest copy list")
    vilkas = (guest.get("world") or {}).get(str(VILKAS)) or {}
    return dict(host=combat_state(ctx, "", VILKAS), guest=vilkas.get("ai_state"),
                host_player=ctx.other_player(guest["actors"]) or 0)


def scenario_guest_player_in_switched_combat(ctx):
    """A direct fight sends a combat event. Changing the target mid-fight does not."""
    with fighting_vilkas(ctx, guest=True):
        guest = ctx.client_on_host()
        ctx.console_on("", f"{VILKAS:X}.startcombat {guest:X}")
        target(ctx, guest)
        guest_fight(ctx, "when targeted directly")

        ctx.console_on("", f"{VILKAS:X}.startcombat player")
        target(ctx, 0x14)
        wait_combat(ctx, "client", VILKAS, True, 3)
        check(ctx, "[guest] player stays out while Vilkas fights the host", combat_state(ctx, "client", 0x14),
              lambda row: actors.combat(row, False))

        ctx.console_on("", f"{VILKAS:X}.startcombat {guest:X}")
        # Both are targets. Move the host away so the closer guest wins.
        position = ctx.actor_place("", 0x14).get("position")
        check(ctx, "host position before the switch", position, actors.positioned, setup=True)
        ctx.console_on("", f"player.setpos x {position[0] + 1500:.0f}")
        target(ctx, guest)
        guest_fight(ctx, "after the switch")


@contextmanager
def fighting_vilkas(ctx, *, guest=False):
    try:
        ctx.stage_host_npc(VILKAS)
        ctx.freeze("", VILKAS, False)
        yield
    finally:
        # Freeze first or Vilkas takes up the fight again after stopcombat.
        with cleanup(ctx):
            ctx.freeze("", VILKAS)
        for command in (f"{VILKAS:X}.stopcombat", "player.stopcombat"):
            with cleanup(ctx):
                ctx.console_on("", command)
        if guest:
            with cleanup(ctx):
                ctx.console_on("client", "player.stopcombat")
        with cleanup(ctx):
            ctx.release_host_npc(VILKAS)


def combat_state(ctx, game, actor):
    state = ctx.ai_state(game, actor)
    return {key: state.get(key) for key in ("in_combat", "combat", "combat_target")}


def target(ctx, expected):
    until(ctx, f"[host] Vilkas targets {expected:X}", lambda: combat_state(ctx, "", VILKAS),
          lambda row: differences(row, dict(combat_target=expected)), 5, setup=True)


def wait_combat(ctx, game, actor, active, seconds, why="", *, setup=False):
    until(ctx, f"[{game or 'host'}] {actor:X} in combat={active} {why}".rstrip(),
          lambda: combat_state(ctx, game, actor), lambda row: actors.combat(row, active), seconds, setup=setup)


def guest_fight(ctx, why):
    wait_combat(ctx, "client", 0x14, True, 3, why)
    ctx.console_on("", f"{VILKAS:X}.stopcombat")
    wait_combat(ctx, "client", 0x14, False, 5)


def scenario_copy_holds_owners_factions(ctx):
    """A removed base faction may have rank -2. The copy must return the exact host rank."""
    faction = f"{POTENTIAL_MARRIAGE:X}"
    try:
        copy = ctx.stage_host_npc(VILKAS)
        for command, expected in ((f"addtofaction {faction} 1", 1), (f"setfactionrank {faction} 3", 3),
                                  (f"removefromfaction {faction}", None)):
            ctx.console_on("", f"{VILKAS:X}.{command}")
            rank = check(ctx, f"[host] Vilkas after {command}", read_rank(ctx, "", VILKAS),
                         lambda value: actors.faction(value, expected), setup=True)
            until(ctx, f"[guest] Vilkas after {command}", lambda: read_rank(ctx, "client", copy),
                  lambda value: actors.faction(value, rank), 3)
    finally:
        with cleanup(ctx):
            ctx.console_on("", f"{VILKAS:X}.setfactionrank {faction} 0")
        with cleanup(ctx):
            ctx.release_host_npc(VILKAS)


def read_rank(ctx, game, actor):
    reply = ctx.game(game).rpc({"cmd": "faction_rank", "actor": actor, "faction": POTENTIAL_MARRIAGE})
    return reply.get("result") if reply and reply.get("ok") else None
