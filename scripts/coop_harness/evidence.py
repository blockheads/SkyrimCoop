"""Compare a reading once and keep the same evidence that decided the check."""
from contextlib import contextmanager

from .checks import Missing
from .errors import GameCrash, Inconclusive, TestFailure
from .pace import played
from .utilities import log


@contextmanager
def require_reading():
    """Turn only missing data into an inconclusive result. Let action failures propagate."""
    try:
        yield
    except Missing as error:
        raise Inconclusive(str(error)) from error


@contextmanager
def observing(what):
    """A refused observation or unavailable graph variable is a gap. Crashes are final."""
    try:
        yield
    except GameCrash:
        raise
    except (TestFailure, Missing, KeyError) as error:
        raise Inconclusive(f"{what}: {error}") from error


def sample(ctx, description, row, differences=(), **details):
    """Keep one checkpoint, including a valid false, zero or empty collection."""
    if observe := getattr(ctx, "observe", None):
        try:
            observe("sample", description=description, row=row, differences=list(differences), **details)
        except Exception as error:
            # Preserve an action failure even when this runs in a finally block.
            problem = Inconclusive(f"could not record {description}: {error}")
            log(str(problem))
            ctx.cleanup_errors.append(problem)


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
    """Only repeat the read, for that many seconds of play (pace.py). Keep the last complete comparison even if the next read is lost."""
    deadline = played() + seconds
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
            late = played() > deadline
            found = compare(row, problems)
        except (Missing, Inconclusive) as error:
            gap = dict(reason=str(error), row=row)
            return False
        if late:
            gap = dict(reason="reading arrived after the deadline", row=row, differences=found)
            return False
        last, differences, gap = row, found, None
        return not differences

    def explain():
        # wait_for calls this at the deadline only, never on a crash or another check's failure.
        # A complete mismatch on both sides of the deadline is still a failure.
        # A lost read or a late match leaves the moment of agreement unknown.
        if setup or not polls or (gap and not (differences and gap.get("differences"))):
            detail = gap["reason"] if gap else " | ".join(differences) or "no reading"
            raise Inconclusive(f"{description} after {seconds}s: {detail}")
        return " | ".join(differences)

    try:
        ctx.wait_for(description, agrees, seconds, explain=explain)
        return last
    finally:
        sample(ctx, description, last, differences, polls=polls, gap=gap)
