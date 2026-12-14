"""Shared follower aliases, native pathing and arrival through load doors."""
import math
from contextlib import contextmanager

from .native_followers import DISMISS, FOLLOW, RECRUIT, TRADE as TRADE, WAIT
from ..actions.actors import bodies_loaded, spawn_actor
from ..actions.dialogue import activate, option
from ..actions.inventory import open_menus
from ..checks import Missing, actors, followers
from ..checks.combat import moved, together
from ..checks.dialogue import expect
from ..checks.inventory import equals, menu_state, point
from ..common import FOLLOWER_QUEST, HOME_CELL, INN, INN_DOOR_INSIDE, INN_DOOR_OUTSIDE, LYDIA, TAB_KEY
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, until
from ..utilities import log


def guest_recruits(ctx):
    """Lydia ends her recruitment dialogue herself and walks after the guest."""
    with recruited(ctx, ends=True) as (npc, _, copy):
        follows(ctx, npc, "guest")
        before = check(ctx, "Lydia's starting position", position(ctx, "", npc), actors.positioned, setup=True)
        walk_away(ctx)
        until(ctx, "Lydia physically walks after the guest", lambda: position(ctx, "", npc),
              lambda at: moved(at, before, 150), 15)
        until(ctx, "the follower copy reaches its owner's walking position",
              lambda: dict(copy=position(ctx, "client", copy), owner=position(ctx, "", npc)),
              lambda row: together(row, 100, strict=True), 10)


def switches_anchor(ctx):
    """Anyone can ask the shared follower to wait. Follow changes its physical anchor."""
    with recruited(ctx) as (npc, _, copy):
        follows(ctx, npc, "guest")
        choose(ctx, "", npc, copy, WAIT)
        wait_value(ctx, npc, 1, "the host's wait command takes effect")
        choose(ctx, "", npc, copy, FOLLOW)
        follows(ctx, npc, 0x14)
        choose(ctx, "client", npc, copy, WAIT)
        choose(ctx, "client", npc, copy, FOLLOW)
        follows(ctx, npc, "guest")
        choose(ctx, "client", npc, copy, DISMISS)
        until(ctx, "the guest can dismiss the shared follower", lambda: alias(ctx),
              lambda value: followers.dismissed(value, npc), 15)


def dead_anchor(ctx):
    """The follower switches to the standing host until the guest recovers."""
    with recruited(ctx) as (npc, _, _):
        follows(ctx, npc, "guest")
        ctx.console_on("client", "player.kill")
        until(ctx, "the followed guest is dead", lambda: ctx.is_dead(ctx.player_snapshot("client")),
              lambda dead: equals(dead, True, "guest dead"), 10)
        follows(ctx, npc, 0x14)
        until(ctx, "the guest recovers beside the standing party", lambda: ctx.is_dead(ctx.player_snapshot("client")),
              lambda dead: equals(dead, False, "guest dead"), 30)
        follows(ctx, npc, "guest")


def saved_anchor(ctx, reference=None):
    """A host save restores the desired anchor and binds it to the new guest copy."""
    with recruited(ctx, reference=reference) as (npc, _, copy):
        follows(ctx, npc, "guest")
        ctx.console_on("", "set gamehour to 12")
        saved = ctx.save_game("", "FollowerAnchorWorld")
        ctx.wait_for("the host saves follower anchors with its world", ctx.saves_written(saved), 15)
        choose(ctx, "", npc, copy, WAIT)
        choose(ctx, "", npc, copy, FOLLOW)
        follows(ctx, npc, 0x14)
        ctx.close_dialogues()
        ctx.console_on("", "set gamehour to 17")
        before = until(ctx, "the party advances beyond the saved hour", lambda: player_status(ctx, "client"),
                       followers.advanced, 10)
        ctx.console_on("", "load FollowerAnchorWorld")
        until(ctx, "the saved follower world loads and the guest rejoins", lambda: restored_party(ctx, npc),
              lambda row: followers.restored(row, before["world"], npc), 120)
        follows(ctx, npc, "guest")


def hireling_recruits(ctx):
    """Only the guest pays the hire fee, once, and becomes the hired follower's anchor."""
    before = ctx.party_gold()
    start_golds = ctx.player_golds()
    ctx.set_party_gold(max(before, 1000))
    try:
        funded = ctx.party_gold()
        with recruited(ctx, base="B9982", topic=0xBCC84) as (npc, _, _):
            follows(ctx, npc, "guest")
            ctx.wait_golds("only the guest pays the hire fee, once", {"client": funded - 500, "": funded})
    finally:
        with cleanup(ctx):
            ctx.set_golds(start_golds, wait=False)


def dog_recruits(ctx):
    """The dog joins the animal slot on activation and follows the guest."""
    with recruited(ctx, base="109487", slot=1, topic=None) as (npc, _, _):
        follows(ctx, npc, "guest")


def travels_with_anchor(ctx):
    """A guest-anchored follower travels through the inn door without another recruitment."""
    with recruited(ctx, cell=INN) as (npc, _, _):
        follows(ctx, npc, "guest")
        host_before = ctx.player_cell("")
        ctx.look_apart()
        ctx.travel("client", lambda: ctx.activate_on("client", INN_DOOR_INSIDE), ctx.player_cell("client"))
        ctx.follows("", host_before)
        ctx.players_together("outside the inn with a guest-anchored NPC follower")
        wait_destination(ctx, npc)
        follows(ctx, npc, "guest")
        travelling_copy(ctx, npc)
        check(ctx, "travel keeps the shared follower alias", alias(ctx), lambda value: equals(value, npc, "alias"))


def arrives_on_spot(ctx, leader="client", recruiter="client", onto_guest=False):
    """The guest stays on its arrival spot on both games even if the follower lands on it."""
    other = "" if leader else "client"
    with recruited(ctx, game=recruiter, cell=INN) as (npc, _, _):
        follows(ctx, npc, "guest" if recruiter else 0x14)
        before = ctx.player_cell(other)
        ctx.travel(leader, lambda: ctx.activate_on(leader, INN_DOOR_INSIDE), ctx.player_cell(leader))
        ctx.follows(other, before)
        ctx.players_together("outside the inn with the follower")
        wait_destination(ctx, npc)
        before = ctx.player_cell(other)
        ctx.travel(leader, lambda: ctx.activate_on(leader, INN_DOOR_OUTSIDE), ctx.player_cell(leader))
        watch_arrival(ctx, npc, other, before, onto_guest)


def approach(ctx, game, target):
    try:
        ctx.place_before(game, target, 110)
    except GameCrash:
        raise
    except TestFailure as error:
        raise Inconclusive(f"could not reach follower {target:X}: {error}") from error


def choose(ctx, game, npc, copy, topic):
    ctx.close_dialogues()
    target = copy if game else npc
    approach(ctx, game, target)
    activate(ctx, game, target)
    option(ctx, game, topic)
    ctx.pick_with_keys(game, topic)
    if topic in (WAIT, FOLLOW):
        wait_value(ctx, npc, 1 if topic == WAIT else 0, "the follower's command completes")


def wait_value(ctx, npc, expected, label):
    until(ctx, label, lambda: ctx.actor_value("", npc, 95), lambda value: expect("Wait", value, expected), 10)


def go_home(ctx):
    if any(ctx.player_cell(game) != 0x32AE7 for game in ("", "client")):
        ctx.both_go(HOME_CELL)


def alias(ctx, slot=0):
    row = ctx.game("").rpc({"cmd": "quest", "quest": FOLLOWER_QUEST}) or {}
    if not row.get("ok") or not isinstance(row.get("aliases"), list):
        raise Inconclusive("no follower quest aliases")
    try:
        return followers.alias(row["aliases"], slot)
    except Missing as error:
        raise Inconclusive(str(error)) from error


@contextmanager
def recruited(ctx, game="client", base=None, slot=0, topic=RECRUIT, outdoors=False, reference=None, cell=None, ends=False):
    ctx.close_dialogues()
    if cell:
        ctx.both_go(cell)
    elif outdoors:
        ctx.both_go("Whiterun plains", "cow Tamriel 0 -4")
    else:
        go_home(ctx)
    check(ctx, "empty vanilla follower slot", alias(ctx, slot), lambda value: equals(value, 0, "slot"), setup=True)
    original = None
    if reference:
        original = check(ctx, "placed follower's original state", ctx.actor_place("", reference),
                         actors.original_placement, setup=True)
    npc = reference or spawn_actor(ctx, base or LYDIA)
    try:
        if reference:
            ctx.console_on("", f"{npc:X}.enable")
            ctx.player_command("", {"cmd": "move_actor", "actor": npc, "position": ctx.my_position("")})
        sid = until(ctx, "the follower gets a session id", lambda: ctx.host_npc_state(npc).get("session_id"),
                    actors.assigned, 10, setup=True)
        copy = ctx.copy_of("client", sid)
        bodies_loaded(ctx, npc, copy, "the follower and its copy finish fading in")
        if topic is None:  # WEDogFollowerScript recruits on activation.
            target = copy if game else npc
            approach(ctx, game, target)
            ctx.activate_on(game, target)
        else:
            choose(ctx, game, npc, copy, topic)
        until(ctx, "vanilla recruitment fills the shared follower alias", lambda: alias(ctx, slot),
              lambda value: equals(value, npc, "alias"), 10)
        if ends:
            ctx.expect_conversation_over(10)
        ctx.close_dialogues()
        yield npc, sid, copy
    finally:
        release_follower(ctx, npc, slot, original)


def release_follower(ctx, npc, slot, original):
    for game in ("client", ""):
        with cleanup(ctx):
            if "ContainerMenu" in ctx.menus(game, required=True):
                ctx.tap_key(game, TAB_KEY)
                until(ctx, "the follower trade menu closes for cleanup", lambda: open_menus(ctx, game),
                      lambda menus: menu_state(menus, "ContainerMenu", False), 10)
    with cleanup(ctx):
        if not ctx.game_state("client").get("online"):
            ctx.rejoin_client()
    with cleanup(ctx):
        ctx.close_dialogues()
    with cleanup(ctx):
        ctx.dismiss_follower(npc, slot)
    if original is not None:
        with cleanup(ctx):
            ctx.player_command("", {"cmd": "move_actor", "actor": npc, "home": True})
        if original["disabled"]:
            with cleanup(ctx):
                ctx.console_on("", f"{npc:X}.disable")
    else:
        with cleanup(ctx):
            ctx.remove_host_npc(npc)
    with cleanup(ctx):
        go_home(ctx)


def follows(ctx, npc, member, timeout=15):
    def target():
        expected = member() if callable(member) else member
        world = (ctx.game("").read_status(live=True) or {}).get("world")
        if not isinstance(world, dict) or not world.get("20"):
            raise Missing("no host world")
        if member == "guest":
            expected, _ = actors.guest_copy(world)
        actor = world.get(str(npc))
        return dict(expected=expected or 0, absent=actor is None,
                    follow_target=((actor or {}).get("ai") or {}).get("follow_target"))

    until(ctx, "the follower's native pathing target is the requested member", target, followers.follow_target, timeout)


def position(ctx, game, actor):
    return (ctx.actor_state(game, actor).get("placement") or {}).get("position")


def walk_away(ctx):
    start = check(ctx, "guest starting position", ctx.my_position("client"), actors.positioned, setup=True)
    try:
        way = ctx.clear_way("client", list(range(0, 360, 15)), 650)
    except GameCrash:
        raise
    except TestFailure as error:
        raise Inconclusive(f"blocked guest walk: {error}") from error
    ctx.console_on("client", f"player.setangle z {way}")
    ctx.press("client", "forward")
    try:
        until(ctx, "the followed guest walks away", lambda: ctx.my_position("client"),
              lambda at: moved(at, start, 600), 15, setup=True)
    finally:
        with cleanup(ctx):
            ctx.release("client", "forward")


def player_status(ctx, game):
    status = ctx.game(game).read_status(live=True) or {}
    player, session = status.get("player") or {}, status.get("session") or {}
    actors = status.get("actors")
    return dict(world=session.get("world"), world_ready=session.get("world_ready"), player_id=status.get("player_id"),
                has_3d=player.get("has_3d"), kill_camera=status.get("kill_camera"), menus=status.get("menus"),
                online=(status.get("line") or {}).get("online"), hour=((status.get("game") or {}).get("time") or {}).get("hour"),
                others=None if not isinstance(actors, dict) else [ref for ref, actor in actors.items()
                    if actor.get("other_player") is True and actor.get("has_3d") is True
                    and isinstance(actor.get("actual"), list) and len(actor["actual"]) == 3])


def restored_party(ctx, npc):
    host, guest = player_status(ctx, ""), player_status(ctx, "client")
    row = dict(host=host, guest=guest)
    if guest["online"] and host["world_ready"]:
        row.update(slot=alias(ctx), wait=ctx.actor_value("", npc, 95))
    return row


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
    resting = {name: ctx.comes_to_rest(lambda name=name: places[name], still=1.5) for name in ("copy", "npc", "guest")}

    def settling():
        host = ctx.game("").read_status(live=True) or {}
        copies = host.get("actors") or {}
        at = (copies.get(str(ctx.other_player(copies))) or {}).get("actual")
        record_drift(ctx, spot, {"host": at}, peak)
        places.update(landing(), npc=actor_position(host, npc), host=at)
        for name, value in places.items():
            point(value, name)
        return dict(positions=places.copy(), peak=peak.copy(), rested={name: bool(rest()) for name, rest in resting.items()})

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
