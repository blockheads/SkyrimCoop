"""Compare a reading once and keep the same evidence that decided the check."""
from time import monotonic

from .checks import Missing
from .errors import Inconclusive


def sample(ctx, description, row, differences=(), **details):
    """Keep one checkpoint, including a valid false, zero or empty collection."""
    if observe := getattr(ctx, "observe", None):
        observe("sample", description=description, row=row, differences=list(differences), **details)


def compare(row, problems):
    if row is None:
        raise Missing("no reading")
    return list(problems(row))


def check(ctx, description, row, problems, *, setup=False):
    """Judge a single event or a result which must already hold."""
    try:
        differences = compare(row, problems)
    except Missing as error:
        sample(ctx, description, row, gap=str(error))
        raise Inconclusive(f"{description}: {error}") from error
    sample(ctx, description, row, differences)
    if differences:
        message = f"{description}: " + " | ".join(differences)
        raise Inconclusive(message) if setup else ctx.failure(message)
    return row


def until(ctx, description, read, problems, seconds, *, setup=False):
    """Only repeat the read. Keep the last complete comparison even if the next read is lost."""
    deadline = monotonic() + seconds
    last = None
    differences = []
    gap = None
    polls = 0

    def agrees():
        nonlocal last, differences, gap, polls
        polls += 1
        row = None
        try:
            row = read()
            if monotonic() > deadline:
                raise Missing("reading arrived after the deadline")
            found = compare(row, problems)
        except (Missing, Inconclusive) as error:
            gap = dict(reason=str(error), row=row)
            return False
        last, differences, gap = row, found, None
        return not differences

    def explain():
        # wait_for calls this at the deadline only, never on a crash or another check's failure.
        if gap or setup or not polls:
            detail = gap["reason"] if gap else " | ".join(differences) or "no reading"
            raise Inconclusive(f"{description} after {seconds}s: {detail}")
        return " | ".join(differences)

    try:
        ctx.wait_for(description, agrees, seconds, explain=explain)
        return last
    finally:
        sample(ctx, description, last, differences, polls=polls, gap=gap)
