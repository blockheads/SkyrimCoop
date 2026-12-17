"""Both players press Activate on one free horse. The host's press wins and the guest is left on its feet."""
from contextlib import contextmanager

from . import native_mounts
from .exchanges import exchanges
from .expectations import agreement
from .magic import reading
from ..checks import combat, denials
from ..checks.exchanges import refusal
from ..checks.mounts import PLAYERS, identities
from ..common import ACTIVATE_KEY, FLOAT_TOLERANCE, LOW_PELVIS, OUTDOOR_CELL, RAISED_PELVIS
from ..errors import Inconclusive, cleanup
from ..evidence import observing, sample, until

LINE_DELAY_MS = 150  # each way, so both games start a get-on before either hears of the other's
GUEST = PLAYERS["guest"]


@contextmanager
def race_for_horse(ctx):
    """A free Riverwood horse with a player at each flank, both offered Ride."""
    try:
        with observing("stage both players at a new Riverwood horse"):
            race = line_up(ctx)
        yield race
    finally:
        with cleanup(ctx):
            ctx.unstage()


def line_up(ctx):
    ctx.both_go(OUTDOOR_CELL)
    subject = native_mounts.shared_horse(ctx, native_mounts.place_horse(ctx))
    forms = {who: native_mounts.read(ctx, who, subject)["horse"]["form"] for who in PLAYERS}
    ctx.staged().append(("npc", forms["host"]))
    ctx.name_handle("horse", forms)
    for who in PLAYERS:
        native_mounts.approach(ctx, subject, who)
    return HorseRace(ctx, subject, forms)


class HorseRace:
    def __init__(self, ctx, subject, forms):
        self.ctx, self.subject = ctx, subject
        self.free = identities(until(ctx, "both players see Ride on the same free horse", self.seats,
                                     denials.ready_to_race, 8, setup=True))
        self.horse = denials.target({who: reading(ctx, who, "actor", actor=form)["actor"]
                                     for who, form in forms.items()})
        self.seated = self.messages = None

    def seats(self):
        return {who: native_mounts.read(self.ctx, who, self.subject) for who in PLAYERS}

    @contextmanager
    def over_the_internet(self):
        """Delay the line between the games and keep what they say about the ride."""
        try:
            self.ctx.line_delay(LINE_DELAY_MS)
            with exchanges(self.ctx) as self.messages:
                yield
            self.ctx.check_line_delay()
        finally:
            with cleanup(self.ctx):
                self.ctx.line_delay(0)

    def both_press_activate(self):
        """Skyrim acts on E's release. Both edges land in the same frame on the two games."""
        with observing("simultaneous Activate presses"):
            try:
                self.activate(down=True)
            finally:
                self.activate(down=False)

    def activate(self, *, down):
        lanes = [lambda who=who: self.ctx.key(who, ACTIVATE_KEY, down) for who in PLAYERS]
        landed = self.ctx.together(lanes, sync="frame", lead=0.4 if down else 0.12)
        sample(self.ctx, "Activate down" if down else "Activate up", landed)
        if self.ctx.landed_apart(landed) is None:
            raise Inconclusive(f"missing Activate timing for one or both games: {landed}")

    def expect_guest_refused(self):
        until(self.ctx, "the guest loses its press on this horse", self.messages,
              lambda row: refusal(row, "ride", target=self.horse), 5)

    def expect_host_rides(self):
        self.seated = until(self.ctx, "only the host holds the saddle and steering on both games", self.seats,
                            lambda rows: denials.race_result(rows, self.free), 15)

    def expect_guest_on_its_feet(self):
        """A refused get-on can leave a crouched skeleton behind."""
        def bodies():
            return {who: reading(self.ctx, who, "actor", actor=row["riders"][GUEST]["form"]).get("actor")
                    for who, row in self.seated.items()}

        until(self.ctx, "the guest stands upright on both games", bodies,
              lambda rows: denials.standing(rows, LOW_PELVIS, RAISED_PELVIS, FLOAT_TOLERANCE), 10)

    def guest_backs_away(self):
        ctx, start = self.ctx, self.seated["guest"]["riders"][GUEST]["position"]
        ctx.press("client", "back")
        try:
            until(ctx, "the guest can walk back from the saddle", lambda: ctx.my_position("client"),
                  lambda at: combat.moved(at, start, 30, horizontal=True), 5)
        finally:
            with cleanup(ctx):
                ctx.release("client", "back")

    def expect_horse_is_hosts(self):
        self.ctx.horse_owned_by("horse", "host")

    def host_gets_off(self):
        self.ctx.get_off("")

    def expect_horse_free(self):
        until(self.ctx, "the same horse is free on both games", self.seats,
              lambda rows: denials.race_result(rows, self.free, riding=False), 15)
        agreement(self.ctx, "horse")
