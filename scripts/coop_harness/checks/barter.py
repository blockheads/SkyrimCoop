"""Compare the shop, both open menus and both customers after one Skyrim purchase."""
from dataclasses import dataclass


@dataclass(frozen=True)
class Purse:
    rolls: int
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
    def rolls(self):
        return self.carried.rolls + self.stored.rolls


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


def difference(label, actual, expected):
    return [] if actual == expected else [f"{label} {actual}, expected {expected}"]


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
        problems += difference("Belethor carried rolls", row.stock.carried.rolls, starting_rolls)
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
    problems += difference(f"{who} rolls", buyer.rolls, previous.rolls + 1)
    problems += difference(f"{who} paid", previous.gold - buyer.gold, price)
    problems += difference("Belethor rolls", after.stock.rolls, before.stock.rolls - 1)
    problems += difference("vendor chest", after.stock.chest, before.stock.chest)
    problems += difference("merchant gold", after.stock.gold, before.stock.gold + price)
    if before.stock.chest:
        problems += difference("chest gold", after.stock.stored.gold, before.stock.stored.gold + price)
    return problems


def price_problems(receipts):
    """The fixture gives the host higher Speech. A shared price would hide a wrong buyer."""
    host = [row["price"] for row in receipts if row["buyer"] == "host"]
    guest = [row["price"] for row in receipts if row["buyer"] == "guest"]
    if not host or not guest or max(host) >= min(guest):
        return [f"expected a lower host price with higher Speech, got host {host}, guest {guest}"]
    return []
