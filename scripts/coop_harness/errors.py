"""Failures retain the original checkpoint and evidence before fixture restoration."""
import time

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
