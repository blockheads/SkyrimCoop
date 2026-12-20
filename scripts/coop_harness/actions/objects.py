"""The guest operates scripted objects in the host's world."""
from contextlib import contextmanager

from .physics import place_before
from .inventory import count_now, guest_record
from ..checks import Missing, ownership as objects, world
from ..checks.actors import guest_copy
from ..checks.inventory import counts, equals
from ..checks.session import field
from ..common import (
    CLAW_RINGS, DOOR_CLOSED, DOOR_OPEN, HALLDIR_STAFF, HOME_CELL, REBELS_CAIRN_CELL, RED_EAGLE_SWORD, SECRET_DOOR,
    SOLJUND_CELL, SOLJUND_FIRE, SOLJUND_FIRE_DAMAGE, SOLJUND_SCRIPT, SOLJUND_TRIGGER, SWORD_BOX, SWORD_IN_STONE,
)
from ..comparisons import pose_difference, reference_differences
from ..errors import cleanup
from ..evidence import check, observing, sample, until

PLAYERS = ("host", "guest")
RING_SCRIPT = "HallofStoriesDiskScript"


def script_state(ctx, game, ref, script):
    # An empty state on a bound script is meaningful. An unanswered command is not a state.
    reply = ctx.game(game).rpc({"cmd": "script_state", "object": ref, "script": script}) or {}
    state = reply.get("state")
    return state.lower() if reply.get("ok") is True and isinstance(state, str) else None


@contextmanager
def sword_door(ctx):
    """Rebel's Cairn, its secret door closed. The guest brings Red Eagle's sword and Halldir's Staff in its bag."""
    given = []
    try:
        ctx.both_go(REBELS_CAIRN_CELL)
        for who in PLAYERS:
            place_before(ctx, who, SECRET_DOOR, 400)
        door = SwordDoor(ctx)
        check(ctx, "the secret door starts closed and nobody has the sword", door.read_start(),
              lambda row: objects.starting_door(row, DOOR_CLOSED), setup=True)
        for item in (RED_EAGLE_SWORD, HALLDIR_STAFF):
            held = count_now(ctx, "guest", 0x14, item)
            if not held:
                given.append(item)
                ctx.console_on("guest", f"player.additem {item:08X} 1")
            door.expect_guest_carries(item, max(1, held), setup=True)
        door.expect_no_host_sword(setup=True)
        door.watch_hands()
        yield door
    finally:
        for item in given:
            with cleanup(ctx):
                if held := count_now(ctx, "guest", 0x14, item):
                    ctx.console_on("guest", f"player.removeitem {item:08X} {held}")
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


class SwordDoor:
    """The sword box and the stone that open the secret door. Only the host runs their scripts."""

    def __init__(self, ctx):
        self.ctx = ctx
        self.copy = ctx.client_on_host()
        self.hands = self.events_from = None

    def read_start(self):
        ctx = self.ctx
        return dict(host=ctx.door_state("host", SECRET_DOOR), guest=ctx.door_state("guest", SECRET_DOOR),
                    swords=sum(count_now(ctx, who, 0x14, RED_EAGLE_SWORD) for who in PLAYERS))

    def guest_puts_sword_in(self):
        self.ctx.activate_on("guest", SWORD_BOX)

    def guest_takes_sword_back(self):
        self.ctx.activate_on("guest", SWORD_IN_STONE)

    def expect_open(self):
        self._expect_door(DOOR_OPEN, "opens")

    def expect_closed(self):
        self._expect_door(DOOR_CLOSED, "closes")

    def _expect_door(self, state, verb):
        until(self.ctx, f"the secret door {verb} on both games",
              lambda: {who: self.ctx.door_state(who, SECRET_DOOR) for who in PLAYERS},
              lambda row: counts(row, dict(host=state, guest=state)), 15)

    def expect_sword_in_stone(self):
        self._expect_stone(True)

    def expect_empty_box(self):
        self._expect_stone(False)

    def _expect_stone(self, inserted):
        for who in PLAYERS:
            until(self.ctx, f"[{who}] {'the sword stands in the stone' if inserted else 'the empty box is back'}",
                  lambda: dict(sword=self.ctx.ref_enabled(who, SWORD_IN_STONE),
                               box=self.ctx.ref_enabled(who, SWORD_BOX)),
                  lambda row: objects.stone(row, inserted), 5)

    def expect_guest_has_sword(self, has):
        """One sword moves, in the guest's own bag and the host's record of it. The host never gets one."""
        self.expect_guest_carries(RED_EAGLE_SWORD, int(has))
        self.expect_no_host_sword()

    def expect_no_host_sword(self, *, setup=False):
        check(self.ctx, "[host] no sword appeared", self.ctx.item_count("host", 0x14, RED_EAGLE_SWORD),
              lambda n: equals(n, 0, "swords"), setup=setup)

    def expect_guest_carries(self, item, count, *, setup=False):
        until(self.ctx, f"the guest's bag and the host's record hold {count} of {item:X}",
              lambda: dict(guest=self.ctx.item_count("guest", 0x14, item), record=guest_record(self.ctx, item)),
              lambda row: counts(row, dict(guest=count, record=count)), 5, setup=setup)

    def watch_hands(self):
        """Whatever the guest holds now, its copy on the host must hold through every step."""
        _, self.events_from = self.ctx.engine_events("host")
        self.hands = until(self.ctx, "guest and copy have matching hands without the staff", self._read_hands,
                           lambda row: objects.sword_hands(row, self.copy, HALLDIR_STAFF), 5, setup=True)["owner"]

    def expect_staff_never_equipped(self):
        """Since the last look no engine event put the staff in the copy's hand, not even for a moment."""
        hands = self._read_hands()
        events, end = self.ctx.engine_events("host", self.events_from, strict=True)
        check(self.ctx, "[host] the guest's copy never equipped the staff",
              dict(since=self.events_from, next=end, events=[e for e in events if e["kind"] in ("equip", "unequip")]),
              lambda row: objects.stayed_unequipped(row["events"], self.copy, HALLDIR_STAFF))
        check(self.ctx, "the guest and its copy keep their hands", hands,
              lambda row: objects.sword_hands(row, self.copy, HALLDIR_STAFF, self.hands))
        self.events_from = end

    def _read_hands(self):
        host, guest = self.ctx.worlds(live=True)
        with observing("guest and copy hands"):
            form, actor = guest_copy(host)
            return dict(form=form, owner=field(guest["20"], "state", dict).get("hands"),
                        copy=field(actor, "state", dict).get("hands") if form else None)


@contextmanager
def fire_statue(ctx):
    """Soljund's Sinkhole, with the guest in front of the trigger that wakes the fire statue."""
    try:
        ctx.both_go(SOLJUND_CELL)
        statue = FireStatue(ctx)
        place_before(ctx, "guest", SOLJUND_TRIGGER, 200)
        yield statue
    finally:
        for who in PLAYERS:
            with cleanup(ctx):
                ctx.console_on(who, "player.restoreav health 1000")
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


class FireStatue:
    def __init__(self, ctx):
        self.ctx = ctx
        self.copy = ctx.client_on_host()
        self.events_from = {who: ctx.engine_events(who)[1] for who in PLAYERS}

    def guest_walks_into_trigger(self):
        ctx = self.ctx
        ctx.press("guest", "forward")
        try:
            until(ctx, "[host] the trigger is polling",
                  lambda: script_state(ctx, "host", SOLJUND_TRIGGER, SOLJUND_SCRIPT),
                  lambda state: equals(state, "polling", "trigger"), 10)
        finally:
            with cleanup(ctx):
                ctx.release("guest", "forward")

    def expect_only_the_guest_hit(self):
        watch_statue(self.ctx, self.events_from["host"], self.copy)

    def expect_guest_trigger_idle(self):
        check(self.ctx, "[guest] its own trigger stayed idle",
              script_state(self.ctx, "guest", SOLJUND_TRIGGER, SOLJUND_SCRIPT), objects.guest_trigger)

    def expect_guest_burns(self):
        until(self.ctx, "[guest] the host's fire burns the player",
              lambda: [dict(target=e.get("target"), effect=e.get("effect"))
                       for e in self.ctx.engine_events("guest", self.events_from["guest"], strict=True)[0]
                       if e.get("kind") == "magic_effect_apply"],
              lambda row: objects.burns(row, SOLJUND_FIRE_DAMAGE), 5)
        # A hit on the host can follow the first one on the guest. Prove absence through the burn.
        events, _ = self.ctx.engine_events("host", self.events_from["host"], strict=True)
        check(self.ctx, "only the guest was hit through the burn", events,
              lambda row: world.statue_history(row, SOLJUND_FIRE, self.copy))


def watch_statue(ctx, since, copy):
    def hits():
        targets = sorted(ctx.fire_hits(since))
        if 0x14 in targets:
            problems = objects.statue_hits(targets, copy)
            sample(ctx, "statue hit the host", targets, problems)
            raise ctx.failure(" | ".join(problems))
        return targets

    until(ctx, "[host] the statue hits only the guest character", hits, lambda row: objects.statue_hits(row, copy), 15)


@contextmanager
def claw_door_ring(ctx):
    """Both players before a claw door, one ring of it alike on both games. The ring is turned back afterwards."""
    ring = None
    try:
        ctx.before_claw_door()
        ring = Ring(ctx, next(iter(CLAW_RINGS)))
        yield ring
    finally:
        if ring:
            if ring.away:
                with cleanup(ctx):
                    ring.guest_rejoins()
            with cleanup(ctx):
                ring.turn_back()
        with cleanup(ctx):
            ctx.both_go(HOME_CELL)


class Ring:
    """One puzzle ring. Only the host runs its script, which counts through three positions."""

    def __init__(self, ctx, ref):
        self.ctx, self.ref = ctx, ref
        self.away = False
        self.pose = None
        self.expect_same_pose(seconds=5, setup=True)
        self.start = self.position = self._settled_position()

    def _settled_position(self):
        return check(self.ctx, f"[host] position of ring {self.ref:X}", self._state("host"), objects.ring_start,
                     setup=True)

    def _state(self, who):
        return script_state(self.ctx, who, self.ref, RING_SCRIPT)

    def guest_turns(self):
        self.position = objects.turned(self.position)
        self.ctx.activate_on("guest", self.ref)

    def host_turns(self):
        self.position = objects.turned(self.position)
        self.ctx.console_on("host", f"{self.ref:X}.activate player")

    def guest_leaves(self):
        self.ctx.disconnect_client()
        self.away = True

    def guest_rejoins(self):
        self.ctx.rejoin_client()
        self.away = False

    def expect_next_symbol(self):
        until(self.ctx, f"[host] the ring turns to {self.position}", lambda: self._state("host"),
              lambda state: equals(state, self.position, "ring position"), 10)

    def expect_same_pose(self, *, seconds=10, setup=False):
        pair = until(self.ctx, "the ring has the same pose and record on both games",
                     lambda: {who: self.ctx.world_state(who, [self.ref]).get(self.ref) for who in PLAYERS},
                     lambda row: world.ring_turn(row, self.pose, reference_differences, pose_difference),
                     seconds, setup=setup)
        self.pose = pair["host"]["pose"]

    def expect_guest_script_idle(self):
        check(self.ctx, "[guest] the ring's own script stayed idle", self._state("guest"),
              lambda state: equals(state, "", "guest ring position"))

    def expect_guest_script_as_hosts(self):
        """After a rejoin both games' ring scripts hold the last host turn's state: the guest's from the host's save
        image (20261217-142600: position03, turned while it was away). Equal but wrong states fail too."""
        def turned_to(states):
            problems = []
            for who, state in states.items():
                if state is None:
                    raise Missing(f"{who} ring script state unreadable")
                problems += equals(state, self.position, f"{who} ring script state")
            return problems

        check(self.ctx, "[guest] the ring's script holds the host's last turn after the rejoin",
              {who: self._state(who) for who in PLAYERS}, turned_to)

    def turn_back(self):
        self.position = self._settled_position()
        for _ in range(2):
            if self.position == self.start:
                return
            self.host_turns()
            self.expect_next_symbol()
        check(self.ctx, "the original ring position is restored", self.position,
              lambda position: equals(position, self.start, "ring position"))
