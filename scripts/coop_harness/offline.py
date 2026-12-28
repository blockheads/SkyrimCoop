"""What tests without a game share. Importing it keeps a run by hand off the machine's duo lock and run history."""
import json
import os
import tempfile
from pathlib import Path
from unittest.mock import Mock, patch

from .errors import TestFailure

_HOME = tempfile.TemporaryDirectory(prefix="coop-offline-")
os.environ.setdefault("COOP_DUO_HOME", _HOME.name)


class Failed(TestFailure):
    """What `ctx.failure` and a wait's deadline raise here, so a test expecting it accepts no Inconclusive or crash."""


def polls(times=3):
    """A wait_for that reads `times` times, then fails as the real one does at its deadline."""
    def wait(description, predicate, timeout, launcher=None, *, explain=None, _game=None):
        for _ in range(times):
            if result := predicate():
                return result
        raise Failed(f"Timed out after {timeout}s: {description}" + (f" ({explain()})" if explain else ""))
    return wait


def offline(times=3, **extra):
    """A session without games. `samples` holds what it observed, which must be the JSON a run can write."""
    samples = []

    def observe(event, **data):
        if event == "sample":
            samples.append(json.loads(json.dumps(data, allow_nan=False)))

    # A named mock keeps its own calls without adding them to the session's.
    return Mock(failure=Failed, games=(), cleanup_errors=[], samples=samples, observe=Mock(name="observe", side_effect=observe),
                wait_for=Mock(name="wait_for", side_effect=polls(times)), **extra)


def own_history(test):
    """This test's runs land in a history of its own, without the checkout's older rows."""
    folder = tempfile.TemporaryDirectory()
    test.addCleanup(folder.cleanup)
    for patcher in (patch.dict(os.environ, {"COOP_DUO_HOME": folder.name}),
                    patch("coop_harness.runner.TEST_HOME", Path(folder.name))):
        patcher.start()
        test.addCleanup(patcher.stop)
