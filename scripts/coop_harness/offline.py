"""What tests without a game share. Importing it keeps a run by hand off the machine's duo lock and run history."""
import os
import tempfile
from pathlib import Path
from unittest.mock import patch

_HOME = tempfile.TemporaryDirectory(prefix="coop-offline-")
os.environ.setdefault("COOP_DUO_HOME", _HOME.name)


def own_history(test):
    """This test's runs land in a history of its own, without the checkout's older rows."""
    folder = tempfile.TemporaryDirectory()
    test.addCleanup(folder.cleanup)
    for patcher in (patch.dict(os.environ, {"COOP_DUO_HOME": folder.name}),
                    patch("coop_harness.runner.TEST_HOME", Path(folder.name))):
        patcher.start()
        test.addCleanup(patcher.stop)
