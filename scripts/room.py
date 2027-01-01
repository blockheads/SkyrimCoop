"""Room on this machine for the commands scripts/check.py and scripts/lint.py run at once."""
import contextlib
import heapq
import itertools
import os
import re
import threading
from pathlib import Path


def free_gb():
    """Memory other programs leave free; a guess where the system does not say (Windows)."""
    try:
        return int(re.search(r"MemAvailable:\s+(\d+)", Path("/proc/meminfo").read_text())[1]) / 2**20
    except (OSError, TypeError):
        return 10


class Room:
    """The cores and memory to share. A command waits its turn, in the order given, until they hold it."""

    def __init__(self, cores=None, gb=None):
        self.cores = self.free_cores = cores or os.cpu_count() or 4
        self.gb = self.free_gb = gb or max(2, free_gb() - 2)  # leave the desktop some
        self.changed, self.waiting, self.arrivals = threading.Condition(), [], itertools.count()

    @contextlib.contextmanager
    def take(self, order=0, cores=1, gb=.5):
        cores, gb = min(cores, self.cores), min(gb, self.gb)  # one too big for the machine runs alone
        ticket = order, next(self.arrivals)
        with self.changed:
            heapq.heappush(self.waiting, ticket)
            self.changed.wait_for(lambda: self.waiting[0] == ticket and cores <= self.free_cores and gb <= self.free_gb)
            heapq.heappop(self.waiting)
            self.free_cores, self.free_gb = self.free_cores - cores, self.free_gb - gb
            self.changed.notify_all()
        try:
            yield
        finally:
            with self.changed:
                self.free_cores, self.free_gb = self.free_cores + cores, self.free_gb + gb
                self.changed.notify_all()
