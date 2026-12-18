"""What a game wrote to each traced body: body_trace rows' 'writes' (the adapter's observer, test builds) by kind,
and the rests among them: a place at a rest action already placed, after the body slept, is a repair."""

PLACES = ("place", "place_asleep")


def summarize(frames):
    """{reference: {"writes": {kind: count}, "rests": n, "repairs": n}} over one game's body_trace rows in order."""
    out = {}
    state = {}
    for frame in frames:
        ref = frame["id"]
        entry = out.setdefault(ref, {"writes": {}, "rests": 0, "repairs": 0})
        placed, slept = state.get(ref, (None, False))
        writes = frame.get("writes") or {}
        for kind, count in writes.items():
            entry["writes"][kind] = entry["writes"].get(kind, 0) + count
        action = (frame.get("physics") or {}).get("action")
        parts = [body for body in frame.get("bodies", []) if body]
        asleep = bool(parts) and not any(body["awake"] for body in parts)
        if any(writes.get(kind) for kind in PLACES):
            if action is not None and action == placed and slept:
                entry["repairs"] += 1
            elif action != placed:
                entry["rests"] += 1
            state[ref] = (action, False)
        else:
            state[ref] = (placed, slept or asleep)
    return out
