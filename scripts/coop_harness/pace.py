"""How long a wait has lasted for the slower game. Physics advances at most 1/60 s a frame, so at 24 frames a second a
fall takes 2.5 times as long, and a wait allows it that."""
import threading
from time import monotonic

FRAMES = 60.0   # a second of play at full speed
SLOWEST = 1 / 3  # a frozen game still runs out of time
EVERY = 0.5     # seconds between two readings of a game
STALE = 2.0     # a game not read for this long (a load, a closed game) slows nothing


class Pace:
    def __init__(self):
        self.lock = threading.Lock()
        self.readings = {}  # game: when, frame, frames a second
        self.at, self.total = monotonic(), 0.0

    def watch(self, games):
        """Read each game's frame counter, twice a second at most."""
        for game in games:
            reading = self.readings.get(game.name)
            if reading is None or monotonic() - reading[0] >= EVERY:
                clock = game.rpc({"cmd": "clock"}, timeout=1.0) or {}
                if clock.get("ok"):
                    self.saw(game.name, clock["frame"])

    def saw(self, game, frame):
        with self.lock:
            self._advance()
            before = self.readings.get(game)
            speed = FRAMES
            if before and self.at - before[0] < STALE and frame >= before[1]:
                speed = (frame - before[1]) / max(self.at - before[0], 1e-3)
            self.readings[game] = self.at, frame, speed

    def played(self):
        """Seconds of play so far: real seconds at full speed, fewer while a game is slow."""
        with self.lock:
            self._advance()
            return self.total

    def _advance(self):
        now = monotonic()
        speeds = [speed for at, _, speed in self.readings.values() if now - at < STALE]
        self.total += (now - self.at) * max(SLOWEST, min([FRAMES, *speeds]) / FRAMES)
        self.at = now


PACE = Pace()
played = PACE.played
