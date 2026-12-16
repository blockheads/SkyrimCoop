"""The world stands still while a save is written."""
from . import Missing
from .session import field


def updates(row):
    """A frozen update or live overlap is a finding even if another counter is unavailable."""
    before, after = field(row, "before", dict), field(row, "after", dict)
    problems, gaps = [], []
    for name in ("total", "vm_missing", "frozen", "update_overlaps"):
        try:
            delta = field(after, name, int) - field(before, name, int)
        except Missing as error:
            gaps.append(str(error))
            continue
        if delta < 0:
            gaps.append(f"{name} counter reset across save")
        elif name == "total" and not delta:
            gaps.append("no between-frame session pump observed across the save")
        elif name == "vm_missing" and delta:
            gaps.append(f"the VM was unavailable for {delta} updates")
        elif name == "frozen" and delta:
            problems.append(f"{delta} full world updates while the VM was frozen")
        elif name == "update_overlaps" and delta:
            problems.append(f"full co-op world updates overlapped {delta} times")
    if gaps and not problems:
        raise Missing(" | ".join(gaps))
    return problems + gaps
