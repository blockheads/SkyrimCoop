"""On-demand observations of the running harness. No cached status-file readings."""


def read(ctx, instance, *, reset=False):
    reply = ctx.player_command(instance, {"cmd": "counters", "reset": reset})
    rows = reply.get("counters") or {}
    if type(rows.get("session pump us", {}).get("count")) is not int:
        raise ctx.failure(f"[{instance or 'host'}] missing between-frame pump observations")
    return reply


def value(ctx, instance, name, field="count"):
    row = read(ctx, instance)["counters"].get(name)
    if not row or type(row.get(field)) is not int:
        raise ctx.failure(f"[{instance or 'host'}] missing {field} for {name}")
    return row[field]
