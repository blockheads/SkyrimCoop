"""Compare the shop, both open menus and both customers after one Skyrim purchase."""
from dataclasses import dataclass

from . import Missing, difference


@dataclass(frozen=True)
class Purse:
    count: int
    gold: int


@dataclass(frozen=True)
class Stock:
    carried: Purse
    chest: int
    stored: Purse

    @property
    def gold(self):
        return self.carried.gold + self.stored.gold

    @property
    def count(self):
        return self.carried.count + self.stored.count


@dataclass(frozen=True)
class Menu:
    displayed: int
    till: int


@dataclass(frozen=True)
class Counter:
    host: Purse
    guest: Purse
    record: Purse
    stock: Stock
    copy: Stock
    host_menu: Menu
    guest_menu: Menu

    def customer(self, who):
        return self.guest if who == "guest" else self.host


def agreement(row):
    problems = difference("host record of guest", row.record, row.guest)
    problems += difference("guest carried stock", row.copy.carried, row.stock.carried)
    problems += difference("guest vendor chest", row.copy.chest, row.stock.chest)
    problems += difference("guest chest stock", row.copy.stored, row.stock.stored)
    for who, menu in (("host", row.host_menu), ("guest", row.guest_menu)):
        problems += difference(f"{who} displayed gold", menu.displayed, row.customer(who).gold)
        problems += difference(f"{who} till", menu.till, row.stock.gold)
        if menu.till < 0:
            problems.append(f"{who} negative till {menu.till}")
    return problems


def ready(row, starting_rolls, previous):
    """The next press must start from the preceding sale, even when the customer changes."""
    problems = agreement(row)
    if previous is None:
        problems += difference("Belethor carried rolls", row.stock.carried.count, starting_rolls)
    else:
        problems += difference("host purse", row.host, previous.host)
        problems += difference("guest purse", row.guest, previous.guest)
        problems += difference("stock before next press", row.stock, previous.stock)
    return problems


def purchase(who, before, after, price):
    buyer, previous = after.customer(who), before.customer(who)
    other = "host" if who == "guest" else "guest"
    problems = agreement(after)
    problems += difference(f"{other} purse", after.customer(other), before.customer(other))
    problems += difference(f"{who} rolls", buyer.count, previous.count + 1)
    problems += difference(f"{who} paid", previous.gold - buyer.gold, price)
    problems += difference("Belethor rolls", after.stock.count, before.stock.count - 1)
    problems += difference("vendor chest", after.stock.chest, before.stock.chest)
    problems += difference("merchant gold", after.stock.gold, before.stock.gold + price)
    if before.stock.chest:
        problems += difference("chest gold", after.stock.stored.gold, before.stock.stored.gold + price)
    return problems


def higher_speech(levels, who):
    other = "host" if who == "guest" else "guest"
    return [] if levels[who] > levels[other] else [f"{who} Speech {levels[who]}, {other} {levels[other]}"]


def price_problems(prices, who):
    """A shared price would hide a purchase which used the wrong character's Speech."""
    other = "host" if who == "guest" else "guest"
    if not prices[who] or not prices[other]:
        raise Missing(f"no price from both customers ({prices})")
    if max(prices[who]) >= min(prices[other]):
        return [f"expected a lower {who} price with higher Speech, got {who} {prices[who]}, {other} {prices[other]}"]
    return []


def named(reply):
    if not isinstance(reply.get("name"), str) or not reply["name"]:
        raise Missing("item name unreadable")
    return []


def carries(stacks, item, name):
    held = [stack["name"] for stack in stacks if stack["item"] == item]
    return [] if name in held else [f"no {name} among stacks {held}"]


def listed(entries, name, count):
    if not isinstance(entries, list) or not all(isinstance(entry, str) for entry in entries):
        raise Missing(f"unreadable barter entries {entries!r}")
    return difference(f"{name} entries in {entries}", entries.count(name), count)
