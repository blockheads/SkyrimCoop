"""Who a fight holds, what each player's screen shows of it and whether the party is out of it again."""
from . import Missing, compare_each, difference
from .combat import elapsed, require
from .inventory import equals, integer, menu_state, number


def in_combat(rows, active):
    """Each player and each player's copy. One reading per body, so a copy cannot speak for its owner."""
    return compare_each(rows, lambda who: equals(rows[who].get("in_combat"), active, f"{who} in combat"))


# Each player's copy is on the other game (party_aggro.party's rows).
COPY_OF = {"host": "the guest game's copy", "guest": "the host game's copy"}
OTHER = {"host": "guest", "guest": "host"}


def fight_with(rows, target, detection):
    """The player the NPC is after is in the fight on its own game and as a copy on the other. The other player, the
    bystander, holds the same native flag on its owner and its copy, and holds it once the NPC detects it: Skyrim adds a
    player to an NPC's fight only on detection (39765, 39747, 44704) or an attack (combat-targets.md)."""
    bystander = OTHER[target]

    def flag(who):
        return equals(rows[who].get("in_combat"), True, f"{who} in combat")

    def agrees(_):
        owner, copy = (rows[who].get("in_combat") for who in (bystander, COPY_OF[bystander]))
        for who, value in ((bystander, owner), (COPY_OF[bystander], copy)):
            if type(value) is not bool:
                raise Missing(f"{who} in combat unreadable ({value!r})")
        problems = [] if owner == copy else [
            f"the {bystander}'s copy disagrees with its owner: in combat {owner} on its own game, {copy} on the other"]
        if integer(detection, f"the NPC's detection of the {bystander}") > 0 and not owner:
            problems.append(f"the NPC detects the {bystander} (level {detection}) but the {bystander} is not in combat")
        return problems

    return compare_each((target, COPY_OF[target], bystander), lambda who: agrees(who) if who == bystander else flag(who))


def native_regen(rows, combat, resting, fixed):
    """38460's stamina rate on each player and copy: the combat multiplier only while that body's own native flag says
    it fights, nothing of ours (actor-values.md). `fixed` names bodies whose rate is known outright, such as the NPC."""
    def rate(who):
        if who in fixed:
            wanted = fixed[who]
        else:
            active = rows[who].get("in_combat")
            if type(active) is not bool:
                raise Missing(f"{who} in combat unreadable ({active!r})")
            wanted = combat if active else resting
        value = number(rows[who].get("regen"), f"{who} stamina regen")
        return [] if abs(value - wanted) <= 0.001 * max(1, wanted) else [
            f"{who} regains {value:g} stamina a second, expected {wanted:g}"]

    return compare_each(rows, rate)


def lines_with(lines, reason):
    return sum(type(line) is str and reason in line for line in require(lines, "chat lines", list))


def refused(lines, before, reason):
    """A new party chat line giving the refusal."""
    count = lines_with(lines, reason)
    return [] if count > before else [f"no new line '{reason.strip()}' ({count} now, {before} before)"]


def shown_since(reply, before, text):
    """The harness's HUD lines (the last 32 and a running count): `text` among those shown after `before`."""
    messages = require(reply.get("messages"), "HUD messages", list)
    shown, before = integer(reply.get("shown"), "HUD lines shown"), integer(before, "HUD lines shown before")
    new = messages[max(0, len(messages) - (shown - before)):] if shown > before else []
    return [] if text in new else [f"no new HUD line '{text}' (new: {new})"]


def wait_answer(native, owner, in_combat):
    """Who gets Skyrim's own Wait refusal near a party enemy (40443, 41402): every player on the game that owns the NPC,
    which answers 37534 for the party, and elsewhere a player the NPC copy's fight lists, which is that player's flag."""
    if type(in_combat) is not bool:
        raise Missing(f"in combat unreadable ({in_combat!r})")
    wanted = owner or in_combat
    if native == wanted:
        return []
    why = "the NPC's owner" if owner else f"a player {'in' if in_combat else 'not in'} combat beside a copy"
    return [f"Skyrim {'refused' if native else 'did not refuse'} the wait for {why}"]


def fought(row, players):
    """A fight lists each candidate of its group. The two players can be among others."""
    rows = require(row.get("candidates"), "combat candidates", list)
    seen = {integer(candidate.get("actor"), "candidate") for candidate in rows}
    return [f"{who} is not among the NPC's targets" for who, form in players.items() if form not in seen]


def left_to_fight(row, survivor):
    """Ten seconds bring a dead player back once nobody fights, so the fight must outlast them."""
    return (equals(row.get("target"), survivor, "NPC target") + equals(row.get("host_down"), True, "host still down")
            + elapsed(row.get("elapsed"), 12))


def eyes(rows, shows, within):
    def eye(who):
        value = number(rows[who].get("shows"), f"{who} eye")
        return [] if abs(value - shows) <= within else [f"{who} eye shows {value}, expected {shows} within {within}"]

    return compare_each(("host", "guest"), eye)


def compass(rows, enemies):
    def marks(who):
        row = rows.get(who)
        if row is None:
            raise Missing(f"{who} compass unreadable")
        return difference(f"{who} compass enemies", integer(row.get("enemies"), f"{who} enemies"), enemies)

    return compare_each(("host", "guest"), marks)


def listed_once(row, name):
    """A freed entry left in the open list shows the same item twice."""
    if problems := menu_state(row.get("menus"), "ContainerMenu", True):
        return problems
    entries = require(row.get("entries"), "menu entries", list)
    if any(type(entry) is not str for entry in entries):
        raise Missing(f"unreadable entry in {entries}")
    return difference(f"{name} listed", entries.count(name), 1)
