"""Shared follower aliases, native pathing and arrival through load doors."""
import math
from contextlib import contextmanager
from functools import partial

from .native_followers import RECRUIT
from .actors import bodies_loaded, spawn_actor
from .combat import stillness
from .dialogue import activate, option
from .physics import place_before
from ..checks import Missing, actors, followers
from ..checks.inventory import equals, point
from ..common import FOLLOWER_QUEST, HOME_CELL, INN_DOOR_INSIDE, LYDIA
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..utilities import log


@contextmanager
def lydia_follows_guest(ctx, cell=None):
    """The guest recruits a new Lydia through dialogue. She is dismissed and removed at the end."""
    with recruited(ctx, cell=cell) as (npc, _, _):
        yield GuestsFollower(ctx, npc)


class GuestsFollower:
    def __init__(self, ctx, npc):
        self.ctx, self.npc = ctx, npc

    def expect_follows(self, who):
        """Whom the host's game has her walk after."""
        follows(self.ctx, self.npc, "guest" if who == "guest" else 0x14)

    def expect_arrived_with_party(self):
        wait_destination(self.ctx, self.npc)
        travelling_copy(self.ctx, self.npc)

    def expect_still_recruited(self):
        check(self.ctx, "travel keeps the shared follower alias", alias(self.ctx),
              lambda value: equals(value, self.npc, "alias"))


def guest_dies(ctx):
    ctx.console_on("guest", "player.kill")
    expect_guest_dead(ctx, True, 10)


def expect_guest_recovers(ctx):
    """Nobody fights, so the guest comes back beside the host."""
    expect_guest_dead(ctx, False, 30)


def expect_guest_dead(ctx, dead, seconds):
    until(ctx, f"the guest is {'dead' if dead else 'alive again'}",
          lambda: ctx.is_dead(ctx.player_snapshot("guest")), lambda value: equals(value, dead, "guest dead"), seconds)


def guest_leads_party_outside(ctx):
    """The guest opens the inn's door. The host is brought along."""
    host_before = ctx.player_cell("host")
    ctx.look_apart()
    ctx.travel("guest", partial(ctx.activate_on, "guest", INN_DOOR_INSIDE), ctx.player_cell("guest"))
    ctx.follows("host", host_before)
    ctx.players_together("outside the inn with a guest-anchored NPC follower")


def recruit(ctx, game, target):
    ctx.close_dialogues()
    place_before(ctx, game, target, 110)
    activate(ctx, game, target)
    option(ctx, game, RECRUIT)
    ctx.pick_with_keys(game, RECRUIT)


def go_home(ctx):
    if any(ctx.player_cell(game) != 0x32AE7 for game in ("", "client")):
        ctx.both_go(HOME_CELL)


def alias(ctx):
    row = ctx.game("").rpc({"cmd": "quest", "quest": FOLLOWER_QUEST}) or {}
    if not row.get("ok") or not isinstance(row.get("aliases"), list):
        raise Inconclusive("no follower quest aliases")
    try:
        return followers.alias(row["aliases"], 0)
    except Missing as error:
        raise Inconclusive(str(error)) from error


@contextmanager
def recruited(ctx, game="client", cell=None):
    ctx.close_dialogues()
    if cell:
        ctx.both_go(cell)
    else:
        go_home(ctx)
    check(ctx, "empty vanilla follower slot", alias(ctx), lambda value: equals(value, 0, "slot"), setup=True)
    npc = spawn_actor(ctx, LYDIA)
    try:
        sid = until(ctx, "the follower gets a session id", lambda: ctx.host_npc_state(npc).get("session_id"),
                    actors.assigned, 10, setup=True)
        copy = ctx.copy_of("client", sid)
        bodies_loaded(ctx, npc, copy, "the follower and its copy finish fading in")
        recruit(ctx, game, copy if game else npc)
        until(ctx, "vanilla recruitment fills the shared follower alias", lambda: alias(ctx),
              lambda value: equals(value, npc, "alias"), 10)
        ctx.close_dialogues()
        yield npc, sid, copy
    finally:
        release_follower(ctx, npc)


def release_follower(ctx, npc):
    with cleanup(ctx):
        if not ctx.game_state("client").get("online"):
            ctx.rejoin_client()
    with cleanup(ctx):
        ctx.close_dialogues()
    with cleanup(ctx):
        ctx.dismiss_follower(npc)
    with cleanup(ctx):
        ctx.remove_host_npc(npc)
    with cleanup(ctx):
        go_home(ctx)


def follows(ctx, npc, member, timeout=15):
    def target():
        expected = member
        world = (ctx.game("").read_status(live=True) or {}).get("world")
        if not isinstance(world, dict) or not world.get("20"):
            raise Missing("no host world")
        if member == "guest":
            expected, _ = actors.guest_copy(world)
        actor = world.get(str(npc))
        return dict(expected=expected or 0, absent=actor is None,
                    follow_target=((actor or {}).get("ai") or {}).get("follow_target"))

    until(ctx, "the follower's native pathing target is the requested member", target, followers.follow_target, timeout)


def destination(status, npc):
    world = status.get("world") or {}
    actor = world.get(str(npc))
    return dict(player_cell=((world.get("20") or {}).get("placement") or {}).get("cell"),
                absent=actor is None, follower_cell=((actor or {}).get("placement") or {}).get("cell"))


def wait_destination(ctx, npc):
    until(ctx, "the native follower reaches the party's destination",
          lambda: destination(ctx.game("").read_status(live=True) or {}, npc), followers.same_cell, 30)


def travelling_copy(ctx, npc):
    current = until(ctx, "the travelling follower has a session id",
                    lambda: ctx.host_npc_state(npc).get("session_id"), actors.assigned, 10)
    return ctx.copy_of("client", current)


def watch_arrival(ctx, npc, other, before, onto_guest):
    spot = check(ctx, "guest's arrival spot", ctx.my_position("client"), actors.positioned)
    peak = dict(guest=0.0, host=0.0)

    def arrival():
        guest, host = (ctx.game(game).read_status(live=True) or {} for game in ("client", ""))
        copies = host.get("actors") or {}
        seen = copies.get(str(ctx.other_player(copies))) or {}
        positions = dict(guest=(guest.get("player") or {}).get("position"), host=seen.get("actual"))
        record_drift(ctx, spot, positions, peak)
        return dict(positions=positions, other_cell=((guest if other else host).get("player") or {}).get("cell"),
                    **destination(host, npc))

    until(ctx, "the party is back in the inn", arrival, lambda row: followers.returned(row["other_cell"], before), 60)
    until(ctx, "the follower comes back in", arrival, followers.same_cell, 30)
    if onto_guest:
        ctx.player_command("", {"cmd": "move_actor", "actor": npc, "position": ctx.other_player_position("")})
    copy = travelling_copy(ctx, npc)

    def landing():
        guest = ctx.game("client").read_status(live=True) or {}
        at = (guest.get("player") or {}).get("position")
        record_drift(ctx, spot, {"guest": at}, peak)
        return dict(guest=at, copy=actor_position(guest, copy))

    if onto_guest:
        until(ctx, "the follower's copy lands on the guest", landing, lambda row: followers.landed(row["copy"], spot), 10)

    places = {}
    resting = {name: stillness(lambda name=name: places[name]) for name in ("copy", "npc", "guest")}

    def settling():
        host = ctx.game("").read_status(live=True) or {}
        copies = host.get("actors") or {}
        at = (copies.get(str(ctx.other_player(copies))) or {}).get("actual")
        record_drift(ctx, spot, {"host": at}, peak)
        places.update(landing(), npc=actor_position(host, npc), host=at)
        for name, value in places.items():
            point(value, name)
        return dict(positions=places.copy(), peak=peak.copy(), rested={name: rest()["still"] >= 1.5 for name, rest in resting.items()})

    row = until(ctx, "everyone settles on both games", settling, followers.settled, 20)
    for who, member in (("guest", "copy"), ("host", "npc")):
        gap = math.dist(row["positions"][member][:2], row["positions"][who][:2])
        log(f"[{who}] guest drifted up to {peak[who]:.0f} from its spot, follower {gap:.0f} from it")


def actor_position(status, actor):
    return (((status.get("world") or {}).get(str(actor)) or {}).get("placement") or {}).get("position")


def record_drift(ctx, spot, positions, peak):
    gaps = []
    for game, at in positions.items():
        try:
            peak[game] = max(peak[game], followers.drift(at, spot))
        except Missing as error:
            gaps.append(f"{game}: {error}")
    if followers.shoved(peak):
        check(ctx, "arrival keeps the guest on its spot", peak.copy(), followers.shoved)
    if gaps:
        raise Missing(" | ".join(gaps))
