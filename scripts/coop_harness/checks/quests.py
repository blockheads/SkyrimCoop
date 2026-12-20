"""Evidence from both journals, quest roles and the two directions of GiftMenu."""
from . import Missing, compare_each
from .inventory import menu_state, number
from .story import expected, integer, present, values

RUNNING, COMPLETED, FAILED = 1, 2, 0x40
STAGE_WAIT = 0x80  # TESQuest kStageWait (CommonLib): its start is still filling aliases and running its first stage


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


def journal_value(row, who, key, synced):
    if key in ("flags", "stage"):
        return integer(row.get(key), f"{who} {key}")
    if key == "done":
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
    return row[key]


def journal_problems(rows, *, synced=False):
    """quest_status exposes displayed roles and history. The quest probe includes all alias fills."""
    def compare(key):
        host = journal_value(rows["host"], "host", key, synced)
        guest = journal_value(rows["guest"], "guest", key, synced)
        return [] if host == guest else [f"{key} host {host}, guest {guest}"]

    extra = ("locations", "aliases") if synced else ("roles", "history")
    return compare_each(("flags", "stage", "done", "objectives", *extra), compare)


def same_words(said, *holding):
    """Both journals name the same things and counts. Skyrim writes [...] for a word it cannot find."""
    host, guest = values(said, "host"), values(said, "guest")
    if not host or not all(isinstance(line, str) and line for line in [*host, *guest]):
        raise Missing(f"unreadable objectives {said}")
    if any("[...]" in line for line in host):
        raise Missing(f"the host's own objective is not worded: {host}")
    missing = [f"the host's objective lacks {text!r}: {host}" for text in holding if not any(text in line for line in host)]
    return missing + ([] if host == guest else [f"objectives host {host}, guest {guest}"])


def job_problems(rows, said, item):
    """A role filled with a created item stays with the host, as long as the guest's journal names it the same."""
    worded = same_words(said)
    mine, theirs = ((rows[who].get("aliases") or {}).get(item) for who in ("host", "guest"))
    if not worded and isinstance(mine, tuple) and theirs == 0:
        rows = {who: dict(row, aliases={k: v for k, v in row["aliases"].items() if k != item}) for who, row in rows.items()}
    return worded + journal_problems(rows, synced=True)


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


def host_ahead(rows, flag):
    """A guest whose journal already matches cannot show what joining brought."""
    problems = flags(rows["host"], flag, True)
    if not problems and not journal_problems(rows):
        problems.append("the guest already has the host's journal")
    return problems


def admitted(rows):
    return at_stage(rows["guest"], 15, "guest") + journal_problems(rows) + quiet(rows["guest"], no_stages=True)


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


def guest_world_script_ignored(rows):
    """A guest's world script cannot set a shared quest's stage: both journals stay reset and no fragment runs."""
    host, guest = rows["host"], rows["guest"]
    return (reset(rows) + done(guest, 15, "guest", False) + quiet(guest)
            + expected(integer(host.get("stage"), "host stage"), 0, "host stage")
            + expected(integer(guest.get("stage"), "guest stage"), 0, "guest stage")
            + expected(integer(host.get("fragments"), "host fragments"), 0, "host fragments"))


def host_script_stage(rows):
    """The host's world script set stage 15: both journals keep it, the host ran its fragment once, the guest none."""
    host, guest = rows["host"], rows["guest"]
    return (at_stage(host, 15, "host") + at_stage(guest, 15, "guest") + journal_problems(rows) + quiet(guest)
            + expected(integer(host.get("fragments"), "host fragments"), 1, "host fragments"))


def completed(rows, *, joined=False):
    return flags(rows["host"], COMPLETED, True) + journal_problems(rows) + quiet(rows["guest"], no_stages=joined)


def reset(rows):
    host = rows["host"]
    return (flags(host, COMPLETED, False) + done(host, 15, "host", False) + done(host, 20, "host", False)
            + journal_problems(rows))


def stopped(rows):
    return flags(rows["host"], 0x81, False) + journal_problems(rows)


def radiant(rows, *, joined=False):
    # Its start done on the host: a stop before it left both games at 0x80 (native-quests 20261220-042909).
    problems = (flags(rows["host"], RUNNING, True) + flags(rows["host"], STAGE_WAIT, False) + journal_problems(rows)
                + quiet(rows["guest"], no_stages=joined))
    if not any(not location and ref != 0x14 for _, location, ref in rows["host"]["roles"]):
        problems.append("host has no non-player reference role")
    return problems


def speaker(quest, form):
    return (flags(quest, RUNNING, True)
            + present(role_list(quest, "native_roles"), [3, False, form], "host native roles"))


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


def healed(health, full):
    return [] if number(health, "Vilkas's health") >= full else [f"health {health}, expected at least {full}"]


def advanced_once(rows, stage):
    """The host ran the stage a single time. The guest recorded it without running anything."""
    host, guest = rows["host"], rows["guest"]
    problems = done(host, stage, "host") + done(guest, stage, "guest") + journal_problems(rows) + quiet(guest)
    for who, field in (("host", "stages"), ("host", "fragments"), ("guest", "stages"), ("guest", "skipped")):
        problems += expected(integer(rows[who].get(field), f"{who} {field}"), 1, f"{who} {field}")
    return problems


def failed_once(rows, stage):
    return advanced_once(rows, stage) + flags(rows["host"], FAILED, True)


def ready_at(rows, stage):
    """Both journals agree on the starting stage, so a later change belongs to the action."""
    return at_stage(rows["host"], stage, "host") + journal_problems(rows)


def started_once(runs):
    """A quest the story manager starts runs its opening script on the host alone."""
    return (expected(integer(runs.get("host"), "host fragments"), 1, "host fragments")
            + expected(integer(runs.get("guest"), "guest fragments"), 0, "guest fragments"))


def about(rows, alias, refs):
    """The quest runs on both games with its role naming the same person. Only the host fills the alias. A guest's
    own stays empty and its game shows the host's (rewrite-quests.md, An alias fill runs gameplay)."""
    problems = []
    for who, ref in refs.items():
        problems += flags(rows[who], RUNNING, True, who)
        field, label = ("native_roles", "native") if who == "host" else ("roles", "shown")
        problems += present(role_list(rows[who], field), [alias, False, ref], f"{who} {label} roles")
    return problems + journal_problems(rows)


def settled(rows, stage):
    return done(rows["host"], stage, "host") + done(rows["guest"], stage, "guest") + journal_problems(rows)


def unmarried(ranks):
    """A spouse from an earlier run would already offer every line."""
    return [f"already the {who}'s lover" for who in ("host", "guest") if integer(ranks.get(who), f"{who} rank", -4) == 4]
