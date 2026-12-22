"""Pure checks on recorded observations from the two games."""

PLAYERS = ("host", "guest")
OTHER = {"host": "guest", "guest": "host"}


class Missing(ValueError):
    """A required field is unreadable. Its absence cannot establish a gameplay result."""


def difference(label, actual, expected):
    return [] if actual == expected else [f"{label} {actual}, expected {expected}"]


def findings(problems, gaps):
    """A known difference remains a failure even when another measurement is missing."""
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps


def compare_each(items, compare):
    """Check independent observations and retain all of their diagnostics."""
    problems, gaps = [], []
    for item in items:
        try:
            problems.extend(compare(item))
        except Missing as error:
            gaps.append(str(error))
    return findings(problems, gaps)
