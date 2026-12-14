"""Replay journal dispatch, story-manager tickets and the two directions of GiftMenu."""
from . import Missing
from .inventory import menu_state
from .story import expected, integer, present, values


def done(quest, stage, who, wanted=True):
    stages = values(quest, "done")
    for entry in stages:
        integer(entry, f"{who} done stage")
    return present(stages, stage, f"{who} done", wanted=wanted)


def at_stage(quest, stage, who):
    current = integer(quest.get("stage"), f"{who} stage")
    return expected(current, stage, f"{who} current stage") + done(quest, stage, who)


def flags(quest, mask, active, who="host"):
    bits = integer(quest.get("flags"), f"{who} quest flags")
    return expected(bool(bits & mask), active, f"{who} flags {bits:#x} & {mask:#x}")


def role_list(quest, field):
    roles = values(quest, field)
    for role in roles:
        if not isinstance(role, (list, tuple)) or len(role) != 3 or type(role[1]) is not bool:
            raise Missing(f"invalid {field} entry {role}")
        integer(role[0], "alias")
        integer(role[2], "reference", 1)
    return roles


def journal_problems(rows, *, synced=False):
    """quest_status exposes displayed roles and history. The quest probe includes all alias fills."""
    host, guest = rows["host"], rows["guest"]
    fields = ("flags", "stage", "done", "objectives") + (("locations", "aliases") if synced else ("roles", "history"))
    problems = []
    for key in fields:
        for who, row in (("host", host), ("guest", guest)):
            if key in ("flags", "stage"):
                integer(row.get(key), f"{who} {key}")
            elif key == "done":
                for stage in values(row, key):
                    integer(stage, f"{who} done stage")
            elif synced:
                if not isinstance(row.get(key), dict) or None in row[key].values():
                    raise Missing(f"unreadable {who} {key}")
                if key != "aliases":
                    for value in row[key].values():
                        integer(value, f"{who} {key}")
            elif key == "roles":
                role_list(row, key)
            else:
                for entry in values(row, key):
                    if not isinstance(entry, (list, tuple)) or len(entry) != 2 or None in entry:
                        raise Missing(f"invalid {who} {key} entry {entry}")
                    for item in entry:
                        integer(item, f"{who} {key}")
        if host[key] != guest[key]:
            problems.append(f"{key} host {host[key]}, guest {guest[key]}")
    return problems


def quiet(guest, *, no_stages=False):
    problems = expected(integer(guest.get("fragments"), "guest fragments"), 0, "guest fragments")
    if no_stages:
        problems += expected(integer(guest.get("stages"), "guest stages"), 0, "guest stages")
    return problems


def before_admission(rows):
    host, guest = rows["host"], rows["guest"]
    problems = at_stage(host, 15, "host") + done(guest, 15, "guest", False)
    if integer(guest.get("stage"), "guest stage") == 15:
        problems.append("guest already at stage 15")
    if not integer(host.get("stages"), "host stages"):
        problems.append("no host stage dispatch")
    return problems


def admitted(rows):
    problems = at_stage(rows["guest"], 15, "guest") + journal_problems(rows) + quiet(rows["guest"], no_stages=True)
    if not integer(rows["host"].get("snapshot_pages"), "snapshot pages"):
        problems.append("host sent no snapshot pages")
    return problems


def guest_attempt(rows):
    guest = rows["guest"]
    return (journal_problems(rows) + at_stage(guest, 15, "guest") + quiet(guest, no_stages=True)
            + done(guest, 20, "guest", False))


def displayed(rows, prior_fragments):
    host, guest = rows["host"], rows["guest"]
    problems = journal_problems(rows) + at_stage(guest, 20, "guest") + quiet(guest)
    problems += present(guest["objectives"], [20, 1], "guest objectives")
    if not integer(guest.get("listed"), "guest listed"):
        problems.append("objective absent from guest journal")
    stages = integer(host.get("stages"), "host stages")
    if not stages:
        problems.append("no host stage dispatch")
    for field in ("stages", "skipped"):
        problems += expected(integer(guest.get(field), f"guest {field}"), stages, f"guest {field}")
    if not integer(host.get("fragments"), "host fragments") and not integer(prior_fragments, "earlier host fragments"):
        problems.append("host ran no fragment at either stage")
    return problems


def completed(rows):
    return flags(rows["host"], 2, True) + journal_problems(rows) + quiet(rows["guest"])


def reset(rows):
    return flags(rows["host"], 2, False) + done(rows["host"], 20, "host", False) + journal_problems(rows)


def stopped(rows):
    return flags(rows["host"], 0x81, False) + journal_problems(rows)


def radiant(rows):
    problems = flags(rows["host"], 1, True) + journal_problems(rows) + quiet(rows["guest"])
    if not any(not location and ref != 0x14 for _, location, ref in rows["host"]["roles"]):
        problems.append("host has no non-player reference role")
    return problems


def arrival_problems(rows, guest_id, origin):
    """Ticket and handle numbers are local to a game. Only compare destination locations across games."""
    host, guest = rows["host"], rows["guest"]
    target = integer(guest.get("player_location"), "guest location")
    problems = expected(integer(host.get("player_location"), "host location"), target, "host location")
    if not target or target == integer(origin, "guest origin"):
        problems.append(f"guest has not reached a new location ({target})")
    local = integer(host.get("player_handle"), "host handle", 1)
    visitor = integer(guest.get("player_handle"), "guest handle", 1)
    handles = {local, *(integer(handle, "copy handle", 1) for handle in values(host, "copies"))}

    def tickets(game, participants):
        found = []
        for ticket in values(game, "arrivals"):
            if (integer(ticket.get("location"), "arrival location") == target
                    and integer(ticket.get("handle"), "arrival handle") in participants):
                if any(type(ticket.get(field)) is not bool for field in ("visited", "done", "started")):
                    raise Missing(f"unreadable arrival {ticket}")
                found.append(ticket)
        return found

    own = tickets(guest, {visitor})
    if not own:
        problems.append("no guest player arrival at the destination")
    for index, ticket in enumerate(own):
        for key in ("done", "visited", "started"):
            problems += expected(ticket[key], key == "done", f"guest arrival {ticket.get('id', index)} {key}")
    group = tickets(host, handles)
    arrived = {ticket["handle"] for ticket in group}
    if local not in arrived or len(arrived) < 2:
        problems.append(f"expected host and copy arrivals, got {sorted(arrived)}")
    for ticket in group:
        if not ticket["done"]:
            problems.append(f"host arrival for {ticket['handle']} unfinished")
    judged = [ticket for ticket in group if ticket["visited"]]
    problems += expected(len(judged), 1, "host visits")
    problems += expected(sum(ticket["started"] for ticket in group), 1, "host quest starts")
    for ticket in judged:
        problems += expected(ticket["started"], True, "visited ticket started a quest")
        if ticket["handle"] != local:
            problems += expected(ticket.get("guest"), integer(guest_id, "guest id", 1), "arrival guest")
    return problems


def speaker(quest, form):
    return flags(quest, 1, True) + present(role_list(quest, "native_roles"), [3, False, form], "host native roles")


def needs_potion(quest, who):
    return at_stage(quest, 10, who) + done(quest, 20, who, False)


def supplies_ready(quest, form):
    return speaker(quest, form) + done(quest, 40, "host") + done(quest, 50, "host", False)


def stock_problems(row, wanted):
    counts = values(row, "counts")
    if len(counts) != len(wanted):
        raise Missing(f"expected {len(wanted)} counts, got {counts}")
    problems = []
    for who, count, goal in zip(("host", "guest", "Alvor"), counts, wanted):
        problems += expected(integer(count, f"{who} count"), integer(goal, f"{who} baseline"), f"{who} count")
    if "recorded" in row:
        problems += expected(integer(row["recorded"], "host guest record"), counts[1], "host guest record")
    if "copied" in row:
        problems += expected(integer(row["copied"], "Alvor copy"), counts[2], "Alvor copy")
    return problems


def transfer(row, before, *, supplies=False):
    # Valdr can drink the potion. Alvor's stage 47 alone precedes the transfer.
    if "recorded" not in row or (supplies and "copied" not in row):
        raise Missing("transfer needs the host record and the applicable copy count")
    expected_counts = (before[0], before[1] + 1, before[2] - 1) if supplies else (before[0], before[1] - 1)
    stage = 47 if supplies else 20
    return (done(row["host"], stage, "host") + done(row["guest"], stage, "guest") + quiet(row["guest"])
            + stock_problems(row, expected_counts))


def interrupted(row, before):
    if "recorded" not in row:
        raise Missing("interruption needs the guest's host record")
    return (needs_potion(row["host"], "host") + needs_potion(row["guest"], "guest")
            + stock_problems(row, before))


def gift_entries(row):
    if problems := menu_state(row.get("menus"), "GiftMenu", True):
        return problems
    entries = values(row, "entries")
    if any(not isinstance(entry, str) for entry in entries):
        raise Missing("unreadable GiftMenu entry")
    return [] if entries else ["gift list is empty"]


def gift_calls(stacks):
    return [stack for stack in stacks if any(frame.lower() == "actor.showgiftmenu" for frame in stack["frames"])]


def gift_stack_problems(row):
    calls = row["calls"]
    if len(calls) != 1 or not calls[0]["id"]:
        return [f"expected one identifiable Actor.ShowGiftMenu, found {len(calls)} calls in "
                f"{row['count']} stacks, host frames {row['related']}"]
    return []


def greeting(row):
    problems = []
    for who in ("host", "guest"):
        problems += expected(row[who].get("open"), False, f"{who} GiftMenu open")
        problems += expected(row[who].get("talking"), True, f"{who} talking to Lydia")
    return problems


def initial_counts(counts):
    for who, count in zip(("host", "guest", "Alvor"), counts):
        integer(count, f"{who} count")
    return []


def filled(quest, alias, ref):
    aliases = quest.get("aliases")
    if not isinstance(aliases, dict):
        raise Missing("no quest aliases")
    fill = aliases.get(alias, aliases.get(str(alias), [0]))
    if not isinstance(fill, (list, tuple)) or not fill:
        raise Missing(f"unreadable alias {alias}")
    return expected(integer(fill[0], "alias reference"), ref, f"alias {alias}")


def running_roles(quest):
    problems = flags(quest, 1, True)
    if not isinstance(quest.get("aliases"), dict):
        raise Missing("no CR03 aliases")
    if not quest["aliases"]:
        problems.append("CR03 has no aliases")
    return problems


def underway(quest, save):
    if not integer(quest.get("flags"), "quest flags") & 1 and not values(quest, "done"):
        return [f"quest not under way, boot the duo with duo --save {save}"]
    return []


def fragments(row):
    problems = expected(integer(row.get("guest"), "guest fragments"), 0, "guest fragments")
    if "host" in row and not integer(row["host"], "host fragments"):
        problems.append("host ran no fragment")
    if "objective" in row:
        problems += expected(row["objective"], 1, "guest objective 20")
    return problems


def trial(quest, *, passed=False):
    problems = done(quest, 110, "Vilkas counted someone else's hit", False)
    if passed:
        problems += done(quest, 150, "Vilkas trial")
    return problems
