"""Walking on a remote copy during a carry or after a paired animation."""


def walks(copy, gait):
    """Require travel and foot motion on the original skeleton with advancing playback."""
    return (all(gait.get(k) == copy[k] for k in ("registration", "model", "graph"))
            and gait.get("frames", 0) >= 5 and gait.get("travelled", 0) >= 40
            and gait.get("feet", 0) >= 0.35 * gait["travelled"]
            and gait.get("played_tick", 0) > gait.get("first_tick", 0) > 0)
