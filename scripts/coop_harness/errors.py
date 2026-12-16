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


class GameCrash(TestFailure):
    """A crash is a confirmed failure even when it happens during launch."""


@contextmanager
def cleanup(ctx):
    """Report every cleanup error alongside the original action, even if another cleanup fails."""
    try:
        yield
    except Exception as error:
        ctx.cleanup_errors.append(error)
