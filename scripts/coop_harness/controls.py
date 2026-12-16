"""Evidence from native harness replies, shared by direct RPCs, scenarios and recordings."""
import sys
import threading
from collections import Counter


class Controls:
    """One game's counts. A scenario and a recording can take independent slices, including both worker lanes."""

    def __init__(self, game):
        self.game = game or "host"
        self._lock = threading.Lock()
        self._counts = Counter()

    def reply(self, request, reply):
        use = reply.get("harness") if isinstance(reply, dict) else None
        use = use if isinstance(use, dict) else {}
        route, staging = use.get("route"), use.get("staging")
        if staging is False and route in ("input", "observation"):
            # Polls need no per-command transcript. Count requests, never assume that an input took effect.
            with self._lock:
                self._counts[route] += 1
            return
        command = request.get("cmd")
        command = command if isinstance(command, str) and command.isidentifier() else "unknown"
        result = "no reply"
        if isinstance(reply, dict):
            result = "ok" if reply.get("ok") is True else "refused" if reply.get("ok") is False else "unknown"
        staged = staging is True and isinstance(route, str) and route.isidentifier()
        self._note(command, route if staged else "unclassified", result)

    def file(self, name):
        """A control file was written. The game can still fail to consume it."""
        self._note(name, "file", "written")

    def external(self, device):
        """A display input was sent. Only a later observation can establish its effect."""
        with self._lock:
            self._counts[device] += 1

    def _note(self, command, route, result):
        with self._lock:
            self._counts[self.game, command, route, result] += 1
        if route != "unclassified":
            print(f"[staging] {self.game} {command} via {route} ({result})", file=sys.stderr, flush=True)

    def snapshot(self):
        with self._lock:
            return self._counts.copy()


def mark(ctx):
    counts = Counter()
    for game in ctx.games:
        counts.update(game.controls.snapshot())
    return counts


def evidence(ctx, start):
    counts = mark(ctx) - start
    result = {"input": counts.pop("input", 0), "observation": counts.pop("observation", 0),
              "staging": [], "unclassified": []}
    for device in ("keyboard", "mouse"):
        if amount := counts.pop(device, 0):
            result[device] = amount
    for (game, command, route, outcome), count in sorted(counts.items()):
        group = "unclassified" if route == "unclassified" else "staging"
        result[group].append(dict(game=game, cmd=command, route=route, result=outcome, count=count))
    return result


def describe(controls):
    """A short transcript line, also safe to place beside an exported call."""
    parts = [f"input={controls['input']}", f"observations={controls['observation']}"]
    parts += [f"{device}={controls[device]}" for device in ("keyboard", "mouse") if controls.get(device)]
    for group in ("staging", "unclassified"):
        if rows := controls[group]:
            names = ", ".join(sorted({row["cmd"] for row in rows}))
            parts.append(f"{group}={sum(row['count'] for row in rows)} ({names})")
    return ", ".join(parts)
