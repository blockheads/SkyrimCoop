"""Players sneaking before each other."""
from contextlib import contextmanager
from time import monotonic

from ..checks import Missing, stealth
from ..checks.dialogue import after_frames
from ..checks.inventory import equals
from ..errors import cleanup
from ..evidence import check, sample, until
from .dialogue import frame
from .locomotion import installed_copy, other_player, wait_frames
from .magic import reading


@contextmanager
def sneaking(ctx, *players):
    """These players sneak, and stand up again on the way out."""
    try:
        for who in players:
            ctx.sneak(who, True)
        yield
    finally:
        for who in players:
            with cleanup(ctx):
                ctx.sneak(who, False)


class WatchedSneaker:
    """One player's Sneak key, and the copy the other player sees."""

    def __init__(self, ctx, who):
        self.ctx, self.who, self.watcher = ctx, who, other_player(who)
        self.copy = installed_copy(ctx, self.watcher)

    def expect_copy_sneaks(self):
        self._follows("sneaks", True)

    def expect_copy_stands(self):
        self._follows("stands up", False)

    def _follows(self, verb, expected):
        until(self.ctx, f"[{self.watcher}] the {self.who}'s copy {verb}", self._read,
              lambda row: stealth.copy_sneaks(row, self.copy, expected), 5)

    def expect_copy_keeps_sneaking(self, frames=60):
        """The copy's own update would stand it up again: it must not in any frame we see."""
        ctx, start = self.ctx, frame(self.ctx, self.watcher)
        started = monotonic()

        def still_sneaking():
            row = self._read()
            if problems := stealth.copy_sneaks(row, self.copy, True):
                sample(ctx, f"[{self.watcher}] the copy while its owner sneaks", row, problems)
                raise ctx.failure(f"[{self.watcher}] the {self.who}'s copy stopped sneaking: " + " | ".join(problems))
            return dict(frame=row["frame"], elapsed=monotonic() - started)

        def held(row):
            return after_frames(row["frame"], start, frames) or ([] if row["elapsed"] >= 1 else ["under one second"])

        until(ctx, f"[{self.watcher}] the {self.who}'s copy sneaks for a second and {frames} frames", still_sneaking,
              held, 10)

    def _read(self):
        status = self.ctx.game(self.watcher).read_status(live=True) or {}
        if not isinstance(status.get("actors"), dict):
            raise Missing(f"[{self.watcher}] no copy list")
        copy = self.ctx.other_player(status["actors"])
        state = ((status.get("world") or {}).get(str(copy)) or {}).get("state") or {}
        return dict(copy=copy, sneaking=state.get("sneaking"), frame=(status.get("frames") or {}).get("frames"))


def face_other(ctx, who):
    ctx.face(who, installed_copy(ctx, who))


def settle_face_to_face(ctx):
    for who in ("host", "guest"):
        face_other(ctx, who)
    wait_frames(ctx, "host", "both sneak for 120 frames", 120, 10)


def expect_eye_hidden(ctx, who):
    check(ctx, f"[{who}] sneaking eye hidden", meter(ctx, who), stealth.hidden_eye)


def expect_unseen_by_other(ctx, sneaker):
    """The other player's copy stands close and faces the sneaker, yet the eye leaves it out and stays hidden."""
    copy = installed_copy(ctx, sneaker)

    def sightline():
        known = reading(ctx, sneaker, "crime", action="knowledge", actor=copy, target=0x14)
        status = ctx.game(sneaker).read_status(live=True) or {}
        actor = (status.get("actors") or {}).get(str(copy)) or {}
        return dict(high=known.get("high"), excluded=known.get("not_on_meter"), copy=actor.get("actual"),
                    rotation=actor.get("rotation"), player=(status.get("player") or {}).get("position"))

    seen = until(ctx, f"[{sneaker}] the nearby copy in high process faces the sneaker", sightline, stealth.watching,
                 10, setup=True)
    check(ctx, f"[{sneaker}] the other player is left out of the stealth eye", seen,
          lambda row: equals(row["excluded"], True, "not_on_meter"))
    check(ctx, f"[{sneaker}] stays hidden while watched", meter(ctx, sneaker),
          lambda row: stealth.hidden_eye(row, watching=True))


def meter(ctx, who):
    return reading(ctx, who, "crime", action="stealth_meter")
