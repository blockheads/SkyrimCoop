"""Who a fight holds, what each player's screen shows of it and whether the party is out of it again."""
from . import Missing, compare_each, difference
from .combat import elapsed, require
from .inventory import equals, integer, menu_state, number


def in_combat(rows, active):
    """Each player and each player's copy. One reading per body, so a copy cannot speak for its owner."""
    return compare_each(rows, lambda who: equals(rows[who].get("in_combat"), active, f"{who} in combat"))


def regen(rows, rates):
    """The combat rate replaces the resting one on the owner and on every copy."""
    def rate(who):
        value = number(rows[who].get("regen"), f"{who} stamina regen")
        wanted = rates[who]
        return [] if abs(value - wanted) <= 0.001 * max(1, wanted) else [
            f"{who} regains {value:g} stamina a second, expected {wanted:g}"]

    return compare_each(rates, rate)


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
