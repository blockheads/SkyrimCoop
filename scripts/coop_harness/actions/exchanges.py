"""Read the guest's requests and the host's replies during one player action."""
from contextlib import contextmanager

from .magic import reading
from ..checks import Missing, exchanges as rules
from ..errors import Inconclusive, cleanup
from ..evidence import sample


@contextmanager
def exchanges(ctx):
    def query(op):
        row = reading(ctx, "client", "exchanges", op=op)
        try:
            rules.window(row)
        except Missing as error:
            raise Inconclusive(f"guest exchanges: {error}") from error
        return row

    try:
        query("begin")
        yield lambda: query("read")
    finally:
        with cleanup(ctx):
            sample(ctx, "guest exchanges through the last observation", query("end"))
