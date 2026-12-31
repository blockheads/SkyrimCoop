"""The tankard on the Sleeping Giant Inn's table, carried, taken and dropped with the keyboard."""
import math
import time

from . import pickup
from .input import aim_angles, key
from ..checks import PLAYERS, bodies, carry
from ..checks.inventory import counts, ready
from ..errors import Inconclusive
from ..evidence import check, observing, sample, until
from ..pace import played

TANKARD = 0x00060185
INN = 0x000133C6
HOLD, TAP = 1.0, 0.12
TRY_SECONDS = 3
SKYRIM_GRABS = 0.22  # fZKeyDelay: the press became a hold at 0.21, 0.21 and 0.22 s
GIVE_BACK = 0.1  # the limit for the mod to take it from the host's hand again
RELEASE_SECONDS = 0.6  # a refused hold's release could still pick it up


def tankard_in_the_inn(ctx):
    """Both players connected and beside the table, the tankard loose on it."""
    pickup.connect(ctx)
    guest = (ctx.game("guest").read_status() or {}).get("player_id")
    if type(guest) is not int or guest <= 1:
        raise Inconclusive(f"missing guest player number ({guest!r})")
    place_at_tankard(ctx)
    tankard = Tankard(ctx, guest)
    tankard.loose = until(ctx, "one copy on each game and a loose tankard", tankard.read,
                          lambda rows: carry.loose(rows, guest), 10, setup=True)
    until(ctx, "guest takes input before the grab", lambda: ctx.takes_input("guest"), ready, 10, setup=True)
    return tankard


class Tankard:
    """`loose` and `held` are both games' readings before the grab and once the guest has it."""

    def __init__(self, ctx, guest):
        self.ctx, self.guest = ctx, guest
        self.loose = self.held = None

    def read(self):
        with observing("tankard reading"):
            return {who: read(self.ctx, who) for who in PLAYERS}

    def read_carried(self):
        """The pose can catch up. A lost grip or replacement copy cannot recover on a later poll."""
        rows = self.read()
        if problems := carry.uninterrupted(rows, self.loose, self.guest, self.held):
            sample(self.ctx, "guest keeps the original grip and copy", rows, problems)
            raise self.ctx.failure("Carry interrupted: " + " | ".join(problems))
        return rows

    def guest_grabs(self):
        aim(self.ctx, "guest")
        key(self.ctx, "guest", "e", HOLD)

    def expect_guest_holds(self):
        self.held = until(self.ctx, "guest holds the tankard", self.read,
                          lambda rows: carry.carrying_problems(rows, self.loose, self.guest), 10)

    def guest_walks_backward(self):
        """The host looks on, so its game draws the guest's feet."""
        ctx, seen = self.ctx, self.held["host"]
        self.walker = check(ctx, "guest skeleton before walking", seen["copies"][0], carry.skeleton)
        check(ctx, "host can see the tankard", seen, carry.aim_points, setup=True)
        look(ctx, "host", *aim_angles(seen["eye"], self.walker["root"], 45))
        ctx.player_command("host", {"cmd": "gait", "reset": True})
        key(ctx, "guest", "s", 0.42)

    def expect_host_sees_guest_walk(self):
        def gait():
            actors = self.ctx.player_command("host", {"cmd": "gait"}).get("actors") or {}
            return dict(copy=self.walker, gait=actors.get(str(self.walker["form"])))

        until(self.ctx, "host sees the guest walking before the turn", gait, carry.walking, 2)

    def guest_turns(self):
        heading = (math.degrees(self.held["guest"]["yaw"]) + 16) % 360
        self.ctx.console_on("guest", f"player.setangle z {heading:.3f}")

    def expect_moved_with_guest(self):
        until(self.ctx, "host sees the same copy and tankard move", self.read_carried,
              lambda rows: carry.pose(rows, self.guest) + carry.travel(self.held["host"], rows["host"]), 10)

    def host_holds_activate_on_it(self):
        """Skyrim's own handler grabs it first, and the mod must take it from that hand within GIVE_BACK. Every later frame
        is checked for the host's hand, and every frame from the start for the guest's."""
        aim(self.ctx, "host")
        self.attempt = self.ctx.act_both({
            "client": {"name": "keeps holding the tankard", "until": [{"for": TRY_SECONDS}],
                       "keep": [{"holding": TANKARD}], "seconds": TRY_SECONDS + 1, "allow_menus": True},
            "": {"name": "tries to grab it", "ready": ["takes_input"], "buttons": ["activate"],
                 "until": [{"for": TRY_SECONDS}], "keep": [{"holding": 0}], "keep_after": SKYRIM_GRABS + GIVE_BACK, "seconds": TRY_SECONDS + 1}})
        self.let_go = played()

    def expect_still_with_guest(self):
        check(self.ctx, "guest alone keeps the tankard",
              dict(host=self.attempt.get(""), guest=self.attempt.get("client")), bodies.exclusive)
        until(self.ctx, "host hold refused without a pickup",
              lambda: dict(rows=self.read_carried(), seconds=played() - self.let_go),
              lambda row: carry.pose(row["rows"], self.guest) + carry.lasted(row["seconds"], RELEASE_SECONDS), 10)

    def host_taps_activate_on_it(self):
        aim(self.ctx, "host")
        key(self.ctx, "host", "e", TAP)

    def expect_only_host_has_it(self):
        until(self.ctx, "fresh host tap clears both hands and credits only the host", self.read,
              lambda rows: carry.released(self.loose, rows), 10)

    def guest_lifts(self):
        """Slowly. A sudden turn can break the grip."""
        lift = self.ctx.act("guest", {
            "name": "lift the tankard", "turn": {"pitch": -24, "rate": 30},
            "keep": [{"holding": TANKARD}], "until": ["aimed"], "seconds": 10}, expect=None)
        check(self.ctx, "guest keeps hold through the lift", lift, bodies.action_done)

    def expect_lifted(self):
        rows = until(self.ctx, "both bodies lift", self.read_carried,
                     lambda rows: bodies.lifted(rows, self.loose, self.guest), 10)
        self.high = rows["guest"]["body"][2]

    def guest_lets_go(self):
        key(self.ctx, "guest", "e", TAP)

    def expect_falls_on_both_games(self):
        rows = until(self.ctx, "guest writes the released flight", self.read,
                     lambda rows: bodies.flight(rows, self.guest), 4)
        self.flight = rows["guest"]["physics"]["action"]

    def expect_same_rest(self):
        rows = until(self.ctx, "host confirms one quiet orientation and position", self.read,
                     lambda rows: bodies.reliable_rest(rows, self.flight, self.high), 30)  # a tankard on its side rolls on
        self.rest = rows["guest"]["physics"]["action"]

    def expect_stays_at_rest(self):
        time.sleep(1)
        check(self.ctx, "tankard stays at the reliable rest", self.read(),
              lambda rows: bodies.reliable_rest(rows, self.flight, self.high, self.rest))


def read(ctx, who):
    return ctx.player_command(who, {"cmd": "carry_status", "object": TANKARD})


def look(ctx, who, yaw, pitch):
    ctx.console_on(who, f"player.setangle z {yaw:.3f}")
    ctx.console_on(who, f"player.setangle x {pitch:.3f}")


def aim(ctx, who):
    row = read(ctx, who)
    if type(row.get("first_person")) is not bool:
        raise Inconclusive(f"[{who}] camera mode unavailable")
    if not row["first_person"]:
        key(ctx, who, "f", TAP)
        row = until(ctx, f"[{who}] first person", lambda: read(ctx, who),
                    lambda row: ready(row.get("first_person")), 4, setup=True)
    # The body's origin may lie on the tabletop. Try the same four heights before pressing E.
    for lift in (5, 0, 9, -3):
        check(ctx, f"[{who}] aim at tankard", row, carry.aim_points, setup=True)
        look(ctx, who, *aim_angles(row["eye"], row["body"], lift))
        row = read(ctx, who)
        sample(ctx, f"[{who}] crosshair on {TANKARD:08X}", dict(lift=lift, target=row.get("target")))
        if row.get("target") == TANKARD:
            return
    raise Inconclusive(f"[{who}] could not aim at {TANKARD:08X}, last target {row.get('target')}")


def place_at_tankard(ctx):
    cells = {who: read(ctx, who).get("cell") for who in PLAYERS}
    check(ctx, "load both games with --cell RiverwoodSleepingGiantInn", cells,
          lambda row: counts(row, dict(host=INN, guest=INN)), setup=True)
    for who, x, y in (("host", -290, -232), ("guest", -340, -337)):
        ctx.console_on(who, f"player.setpos x {x}")
        ctx.console_on(who, f"player.setpos y {y}")
