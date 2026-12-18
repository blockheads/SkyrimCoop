"""Failures retain the original checkpoint and evidence before fixture restoration."""
import time
from contextlib import contextmanager

class TestFailure(RuntimeError):
    verdict = "FAIL"

    def __init__(self, *args):
        super().__init__(*args)
        self.time = time.time()
        self.status = {}
        self.phase = None
        self.checkpoint = None


class Inconclusive(TestFailure):
    """The scenario could not reach its action or measure a required outcome."""
    verdict = "INCONCLUSIVE"


class LaunchDeath(TestFailure):
    """A game died in Wine's start-up before our DLL loaded, shown by a named signature (signature)."""

    def __init__(self, game, signature, crashes=()):
        super().__init__(f"{game or 'host'} died in Wine's start-up before our DLL loaded: {signature}")
        self.game, self.signature, self.crashes = game, signature, list(crashes)  # game: the instance name


class GameCrash(TestFailure):
    """A crash is a confirmed failure even when it happens during launch."""


@contextmanager
def cleanup(ctx):
    """Report every cleanup error alongside the original action, even if another cleanup fails."""
    try:
        yield
    except Exception as error:
        ctx.cleanup_errors.append(error)
