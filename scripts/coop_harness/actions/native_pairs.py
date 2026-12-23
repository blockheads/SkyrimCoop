"""One real mouse click at a wolf near death, followed on both games through the kill move and after it."""
import json
import math
import time
from contextlib import contextmanager

from ..checks.population import follows, one, rendered, representative
from . import arrival, native_save, pickup, population
from ..checks import PLAYERS, pairs
from ..common import (
    CREATED_ID, HOME_CELL, IRON_SWORD, KILL_MOVE_BLOW_WINDOW, MELEE_GAP, WEAPON_DRAWN, WEAPON_SHEATHED, WOLF,
)
from ..errors import Inconclusive, cleanup
from ..utilities import atomic_write, log


HALL = 0x32AE7
BODY_REST = 20  # Skyrim keeps some dead wolves twitching for up to 15 s, and only a still body goes to the host.
WOLF_SPOT = (700, 2048, 6978)  # Clear floor, facing west along the hall.


@contextmanager
def wolf_near_death(ctx):
    """A fresh party, the guest's drawn sword and a restrained wolf at 3 health. Both games' listeners are armed."""
    attacker = connect(ctx)
    subjects, ready = prepare(ctx, attacker)
    with watched_pair(ctx, subjects, ready) as watch:
        yield watch


def sheathed(rows):
    lead = rows["guest"]["attacker"]
    if lead["weapon_state"] != WEAPON_SHEATHED or lead["equipping"]:
        return ["[guest] still waiting to sheathe"]
    return []


def sword_drawn(rows):
    lead = rows["guest"]["attacker"]
    if lead["weapon"] != IRON_SWORD or lead["weapon_state"] != WEAPON_DRAWN or lead["equipping"]:
        return [f"expected a drawn sword, saw {lead}"]
    return []


class PairWatch:
    """Both native listeners count from arming until the last control check."""

    def __init__(self, ctx):
        self.ctx = ctx
        self.before = {}
        self.steps = {"armed": self.before}
        self.gaps = {}
        self.differences = {}
        self.response = None
        self.settled = False
        self.gait = None

    def require(self, step, issues):
        if issues:
            self.differences[step] = issues
            raise self.ctx.failure(f"{step}: " + " | ".join(issues))

    def read(self, step):
        rows = {who: status(self.ctx, who, "read") for who in PLAYERS}
        seen = {who: row for who, row in rows.items() if row.get("ok") and row.get("watch")}
        complete = len(seen) == len(rows)
        if complete:
            self.steps[step] = rows
        else:
            self.gaps[step] = rows
        # A duplicate or an explicit loss of identity outranks a missing reply.
        issues = [f"[{who}] {row['error']}" for who, row in rows.items() if row.get("error")]
        if self.settled and complete:
            issues += pairs.problems(self.before, rows)
        else:
            issues += pairs.participants(self.before, seen) + pairs.counts(self.before, seen, complete=False)
        self.require(step, issues)
        self.response = self.response or pairs.response(self.before, seen)
        return rows if complete else None

    def until(self, step, label, check, timeout):
        rows = None

        def observed():
            nonlocal rows
            rows = self.read(step)
            if not rows:
                return None
            self.differences[step] = check(rows)
            return rows if not self.differences[step] else None

        def explain():
            if not rows:
                missing = [who for who, row in self.gaps[step].items() if not row.get("watch")]
                detail = f"{step}: last reading missing {', '.join(missing)}"
                if prior := self.differences.get(step):
                    detail += ", earlier reading: " + " | ".join(prior)
                raise Inconclusive(detail)
            if not self.response:
                raise Inconclusive("no observed response to the guest's input")
            return " | ".join(self.differences[step])

        return self.ctx.wait_for(label, observed, timeout, explain=explain)

    def guest_clicks_attack(self):
        # /killmove would bypass Skyrim's eligibility checks.
        swing(self.ctx)

    def expect_both_games_pair(self):
        self.until("start", "both games enter the shared pair", pairs.entry, 3)

    def expect_killing_blow(self):
        self.until("blow", "guest clip reaches KillActor", pairs.contact, KILL_MOVE_BLOW_WINDOW)

    def expect_one_death(self):
        self.until("death", "final native death on both games", pairs.death, 10)

    def expect_recovered(self):
        """From here on every reading must also find the pair over and the body at rest."""
        self.until("recovered", "controls restored on both games", lambda rows: pairs.recovery(self.before, rows), 10)
        clean = self.until("rested", "the host took the resting body", pairs.rest, BODY_REST)
        self.require("rested", pairs.problems(self.before, clean))
        self.settled = True
        self.clean = clean

    def guest_walks_back(self):
        self.ctx.player_command("host", {"cmd": "gait", "reset": True})
        self.ctx.hold_key("guest", "s", 0.6)

    def expect_host_sees_walk(self):
        """The same copy moves, and its feet with it."""
        form = str(self.clean["host"]["attacker"]["form"])

        def stride(rows):
            self.gait = self.ctx.player_command("host", {"cmd": "gait"})["actors"].get(form, {})
            return pairs.walking(self.clean, rows, self.gait)

        walked = self.until("walked", "guest walks away and host sees the same copy animate again", stride, 3)
        self.require("walked", sword_drawn(walked))

    def guest_sheathes(self):
        self.ctx.key_on("guest", "r")

    def expect_sheathed(self):
        """Nothing about the kill has changed since."""
        end = self.until("end", "guest can sheathe and the pair stays settled", sheathed, 5)
        for who in PLAYERS:
            log(f"[{who}] native pair {end[who]['watch']}")


@contextmanager
def watched_pair(ctx, subjects, ready):
    watch = PairWatch(ctx)
    try:
        for who in PLAYERS:
            row = watch.before[who] = status(ctx, who, "arm", **subjects)
            if not row.get("ok") or not row.get("watch"):
                raise Inconclusive(f"[{who}] cannot arm pair listener: {row.get('error', 'no reading')}")
        watch.require("armed", pairs.participants(ready, watch.before))
        if not eligible(watch.before):
            raise Inconclusive("Guest no longer eligible to start the pair before input")
        yield watch
    finally:
        # Stop is safe even if a listener's arm reply was lost.
        for who in PLAYERS:
            with cleanup(ctx):
                status(ctx, who, "stop")
        with cleanup(ctx):
            evidence = dict(subjects=subjects, response=watch.response, steps=watch.steps, gaps=watch.gaps,
                            differences=watch.differences, gait=watch.gait)
            atomic_write(ctx.run_dir / "pair.json", json.dumps(evidence, indent=2) + "\n")


def connect(ctx):
    population.fresh(ctx, HOME_CELL)
    pickup.connect(ctx)
    arrival.healthy(ctx)
    world = native_save.shared_world({who: ctx.player_command(who, {"cmd": "status"}) for who in PLAYERS})
    games = {who: status(ctx, who, "check") for who in PLAYERS}
    if (not world or any(row["world"] != world or row["cell"] != HALL for row in games.values())
            or games["guest"]["local"] == games["host"]["local"]):
        raise ctx.failure(f"expected both players installed in one QASmoke session {games}")
    return games["guest"]["local"]


def status(ctx, who, op, **subjects):
    request = {"cmd": "pair_status", "op": op, **subjects}
    if op == "read":
        return ctx.game(who).rpc(request, timeout=0.5) or {}
    if op == "arm":
        return ctx.game(who).rpc(request) or {}
    return ctx.player_command(who, request)


def inspect_actors(ctx, label, predicate, timeout=5, **subjects):
    last = {}

    def sample():
        for who in PLAYERS:
            last[who] = status(ctx, who, "inspect", **subjects)
        return all(row["ready"] for row in last.values()) and predicate(last)

    ctx.wait_for(label, sample, timeout, explain=lambda: f"last observations {last}")
    return last


def place(ctx, who, ref, spot, heading):
    for axis, value in zip("xyz", spot):
        ctx.console_on(who, f"{ref}.setpos {axis} {value}")
    ctx.console_on(who, f"{ref}.setangle z {heading}")


def spawn(ctx):
    def actors():
        return ctx.player_command("host", {"cmd": "population"})["actors"]

    previous = {a["form"] for a in actors()}
    ctx.console_on("host", f"player.placeatme {WOLF} 1")

    def created():
        fresh = [a for a in actors() if a["form"] >= CREATED_ID and a["form"] not in previous]
        wolf = one(fresh, "base", int(WOLF, 16))
        return rendered(wolf, "local") and wolf["form"]

    form = ctx.wait_for("[host] one new local wolf", created, 10)
    ref = f"{form:08X}"
    ctx.console_on("host", f"{ref}.setrestrained 1")
    place(ctx, "host", ref, WOLF_SPOT, 270)

    def copied(host, guest):
        owner = one(host, "form", form)
        copy = representative(host, guest, owner)
        return follows(owner, copy)

    rows = population.observe(ctx, "guest sees the host wolf on the hall floor", copied)
    owner = one(rows["host"]["actors"], "form", form)
    copy = one(rows["guest"]["actors"], "subject", owner["subject"])
    return owner, copy


def staged(rows):
    for row in rows.values():
        lead, wolf = row["attacker"], row["victim"]
        if (row["blocked"] or not wolf["process"] or not 0 < wolf["health"] < 5
                or lead["weapon"] != IRON_SWORD or lead["equipping"] or lead["attacking"]):
            return False
        if any(actor["dead"] or not pairs.clear(actor) or actor["cell"] != HALL for actor in (lead, wolf)):
            return False
        if abs(math.dist(lead["position"], wolf["position"]) - MELEE_GAP) > 8:
            return False
    for part in ("attacker", "victim"):
        if math.dist(rows["host"][part]["position"], rows["guest"][part]["position"]) > 8:
            return False
    local = rows["guest"]["attacker"]
    return (rows["host"]["victim"]["restrained"] and local["ground"]
            and local["weapon_state"] == WEAPON_DRAWN)


def eligible(rows):
    guest = rows["guest"]
    return (staged(rows) and guest.get("should_attack_kill")
            and guest.get("attack_target") == guest["victim"]["form"])


def prepare(ctx, attacker):
    # Stand the observer clear of the swing. Use the real player controller for the weapon draw.
    place(ctx, "host", "player", (400, 1980, 6978), 77)
    owner, copy = spawn(ctx)
    # Restraint does not undo the movement already in progress when Skyrim spawns the wolf.
    ctx.wait_for("guest has control after arrival", lambda: ctx.takes_input("guest"), 10)
    ctx.place_before("guest", copy["form"], MELEE_GAP, bearing=270)
    subjects = dict(attacker=attacker, victim=owner["subject"])
    ctx.console_on("guest", f"player.additem {IRON_SWORD:08X} 1")
    ctx.console_on("guest", f"player.equipitem {IRON_SWORD:08X}")

    def equipped(rows):
        lead = rows["guest"]["attacker"]
        return (lead["weapon"] == IRON_SWORD and lead["ground"] and not lead["equipping"]
                and lead["weapon_state"] in (WEAPON_SHEATHED, WEAPON_DRAWN))

    rows = inspect_actors(ctx, "both lives published and the sword equipped", equipped, 10, **subjects)
    if rows["guest"]["attacker"]["weapon_state"] == WEAPON_SHEATHED:
        ctx.key_on("guest", "r")
    rows = inspect_actors(ctx, "guest draws the sword", lambda r: equipped(r)
                          and r["guest"]["attacker"]["weapon_state"] == WEAPON_DRAWN, **subjects)
    wolf = rows["host"]["victim"]
    if (wolf["form"] != owner["form"] or rows["guest"]["victim"]["form"] != copy["form"]
            or rows["guest"]["attacker"]["form"] != 0x14 or wolf["health"] <= 3 or wolf["dead"]):
        raise ctx.failure(f"unexpected actors before staging the blow {rows}")
    ctx.console_on("host", f"{wolf['form']:08X}.damageav health {wolf['health'] - 3:.0f}")
    ready = inspect_actors(ctx, "active restrained wolf at 3 HP picked by the guest's killing swing",
                           eligible, **subjects)
    return subjects, ready


def swing(ctx):
    # One short press like key_on. Waiting for the pair with the button held risks a power attack.
    try:
        ctx.mouse_on("guest", "mousedown")
        time.sleep(0.1)
    except BaseException:
        with cleanup(ctx):
            ctx.mouse_on("guest", "mouseup")
        raise
    ctx.mouse_on("guest", "mouseup")
