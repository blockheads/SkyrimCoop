"""Actions for the co-op harness."""
from .physics import discard
from ..checks import Missing, chest, inventory, menus
from ..checks.inventory import equals, menu_state, ready
from ..errors import Inconclusive
from ..evidence import require_reading, sample, until
from ..common import (
    FORM_DELETED,
    FORM_DISABLED,
    HEIRLOOM,
    IRON_SWORD,
    ITEM_LISTS,
    LISTS_SHOWN,
    QUANTITY_PROMPT,
    TAKE_ALL_KEY,
)


def guest_record(ctx, item):
    """The host keeps the guest bag in its party record. The copy wears only the outfit."""
    return ctx.player_command("host", {"cmd": "guest_item_count", "item": item}).get("count")


def bags(ctx, item):
    """Each bag on its owner's game, and the host's record of the guest's."""
    return dict(host=ctx.item_count("host", 0x14, item), guest=ctx.item_count("guest", 0x14, item),
                record=guest_record(ctx, item))


def restore_items(ctx, game, holder, before):
    """The bag or chest holds what it did before, by the console."""
    ref = "player" if holder == 0x14 else f"{holder:X}"
    current = ctx.container_items(game, holder)
    for item in set(current) | set(before):
        if difference := before.get(item, 0) - current.get(item, 0):
            ctx.console_on(game, f"{ref}.{'additem' if difference > 0 else 'removeitem'} {item:X} {abs(difference)}")


def open_menus(ctx, game):
    # An unreadable status must not look like a closed menu.
    return (ctx.game(game).read_status(live=True) or {}).get("menus")


def wait_menu(ctx, game, menu, opened, seconds, *, description=None):
    """Wait for a live menu stack and return the reading that satisfied the check."""
    if description is None:
        description = f"[{game or 'host'}] {menu} {'opens' if opened else 'closes'}"
    return until(ctx, description, lambda: open_menus(ctx, game), lambda names: menu_state(names, menu, opened), seconds)


def chest_list(ctx, game, seconds=5, menu="ContainerMenu"):
    """An item menu drops keys while its lists slide in (docs/re/systems/input.md)."""
    until(ctx, f"[{game or 'host'}] {'the chest' if menu == 'ContainerMenu' else menu}'s menu shows its lists",
          lambda: ctx.menu_var(game, menu, ITEM_LISTS + ".currentState"),
          lambda state: chest.lists(state, LISTS_SHOWN), seconds)


def list_texts(ctx, game, menu, listing=ITEM_LISTS + ".ItemsList"):
    """An open menu's entry texts, in one request: one request an entry outlasts a check's deadline."""
    reply = ctx.game(game).rpc({"cmd": "menu_texts", "menu": menu, "path": listing + ".entryList"}) or {}
    if reply.get("ok") is not True or not isinstance(reply.get("value"), list):
        raise Missing(f"[{game or 'host'}] {menu} entries unreadable ({reply.get('error', reply.get('value'))!r})")
    return reply["value"]


def container_lists(ctx, game, wanted):
    """Wait until the open container's item list has the keys and names `wanted`."""
    def read():
        state = ctx.menu_var(game, "ContainerMenu", ITEM_LISTS + ".currentState")
        return dict(state=state, names=list_texts(ctx, game, "ContainerMenu") if state == 2 else [])

    until(ctx, f"[{game or 'host'}] the container lists {wanted}", read,
          lambda row: chest.lists(row["state"], (2,)) or menus.names_entry(row["names"], wanted), 5)


def quantity_asked(ctx, game, menu, seconds=2):
    """Whether the item card asks how many, read a frame after the press. No number is no answer, never a no."""
    def readable(alpha):
        menus.asks_how_many(alpha)
        return []

    ctx.held_a_frame(game)
    return menus.asks_how_many(until(ctx, f"[{game or 'host'}] quantity prompt",
                               lambda: ctx.menu_var(game, menu, QUANTITY_PROMPT), readable, seconds))


def wait_count(ctx, description, game, holder, item, expected, seconds, *, setup=False):
    return until(ctx, description, lambda: ctx.item_count(game, holder, item) if holder is not None else None,
                 lambda n: equals(n, expected, f"{item:X} count"), seconds, setup=setup)


def count_now(ctx, game, holder, item):
    value = ctx.item_count(game, holder, item)
    if type(value) is not int:
        raise Inconclusive(f"[{game or 'host'}] unreadable count of {item:X} on {holder:X}")
    return value


def remove_surplus(ctx, game, item, kept=0, holder=0x14):
    """Remove only items added since the count was taken."""
    if (extra := count_now(ctx, game, holder, item) - kept) > 0:
        owner = "player" if holder == 0x14 else f"{holder:X}"
        ctx.console_on(game, f"{owner}.removeitem {item:X} {extra}")


def purses(ctx, timeout=10, *, setup=False):
    row = until(ctx, "both purses are readable and the guest record agrees", ctx.carried_gold, inventory.balances, timeout,
                setup=setup)
    return {"": row["host"], "client": row["guest"]}


def bind_alias(ctx, quest, alias, ref):
    ctx.player_command("", {"cmd": "quest_force_alias", "quest": quest, "alias": alias, "ref": ref})

    def read():
        aliases = ctx.quest_snapshot("", quest).get("aliases")
        if not isinstance(aliases, dict):
            raise Inconclusive(f"quest {quest:X} aliases unreadable")
        binding = aliases.get(alias, (0,))
        if not isinstance(binding, (list, tuple)) or not binding:
            raise Inconclusive(f"quest {quest:X} alias {alias} unreadable")
        return dict(alias=alias, ref=binding[0])

    until(ctx, f"[host] the alias holds {ref:X}", read, lambda row: inventory.alias_holds(row, ref), 5, setup=True)


def placed_refs(ctx, game, item, before=(), *, enabled=True):
    refs = ctx.world_state(game)
    if not isinstance(refs, dict):
        raise Inconclusive(f"[{game or 'host'}] world references unavailable")
    return [r for r, f in refs.items() if r not in before and f["base"] == item
            and (not enabled or not f["flags"] & (FORM_DELETED | FORM_DISABLED))]


class InventoryActions:
    def actor_state(ctx, instance, form_id):
        _game = ctx.game(instance)
        return ((_game.read_status() or {}).get("world") or {}).get(str(form_id)) or {}


    def menu_var(ctx, instance, menu, path):
        _game = ctx.game(instance)
        return (_game.rpc({"cmd": "menu_var", "menu": menu, "path": path}) or {}).get("value")


    def item_differences(ctx, a, b, a_name, b_name):
        """Where two {item: count} differ, as 'item: 2 (host) vs 0 (client)'."""
        return "; ".join(chest.item_differences(a, b, a_name, b_name))


    def take_all(ctx, instance, chest):
        """The player opens the chest (activates it) and takes everything (R), which closes it."""
        ctx.place_before(instance, chest, 100)
        ctx.activate_on(instance, chest)
        ctx.take_from_open_container(instance)


    def take_from_open_container(ctx, instance):
        """The container's menu shows its lists; the player takes everything (R), which closes it."""
        who = f"[{instance or 'host'}]"
        chest_list(ctx, instance)
        ctx.tap_key(instance, TAKE_ALL_KEY)
        until(ctx, f"{who} the menu closed", lambda: ctx.takes_input(instance), ready, 5)


    def item_stacks(ctx, instance, holder=0x14):
        """A loose item's own count and extra data, or each stack with extra data a container or actor holds."""
        reply = ctx.game(instance).rpc({"cmd": "item_stacks", "object": holder}) or {}
        stacks = reply.get("stacks")
        if not reply.get("ok") or not isinstance(stacks, list):
            raise Inconclusive(f"[{instance or 'host'}] stacks on {holder:X}: {reply.get('error', 'no reading')}")
        for stack in stacks:
            if (not isinstance(stack, dict) or type(stack.get("item")) is not int
                    or type(stack.get("count")) is not int or not isinstance(stack.get("name"), str)):
                raise Inconclusive(f"[{instance or 'host'}] unreadable stack {stack!r}")
        return stacks


    def alias_item(ctx, item, quest=0x39645, alias=16, stage=10, taker=None):
        """The quest starts over at `stage`, its reference alias holding an `item` placed before the host's player (MS13's
        ArvelsJournal alias by default): the reference, and the guest's twin of it; `taker` (host or guest) picks it up."""
        ctx.run_console(f"resetquest {quest:X}")
        ctx.run_console(f"setstage {quest:X} {stage}")
        until(ctx, "[host] the quest runs", lambda: ctx.quest_stage("", quest),
              lambda n: equals(n, stage, "stage"), 10, setup=True)
        lying = {g: set(placed_refs(ctx, g, item, enabled=False)) for g in ("", "client")}
        ctx.run_console(f"player.placeatme {item:X} 1")
        ref = until(ctx, "[host] the item lies in its world",
                    lambda: placed_refs(ctx, "", item, lying[""], enabled=False), inventory.has_ref, 10, setup=True)[0]
        bind_alias(ctx, quest, alias, ref)
        twin = until(ctx, "[guest] the item lies in its world",
                     lambda: placed_refs(ctx, "client", item, lying["client"]), inventory.has_ref, 10, setup=True)[0]
        # The host looks at a quest's created items once a second. No player takes one before that.
        until(ctx, "[guest] its item is the quest's", lambda: ctx.world_state("client", [twin]).get(twin, {}),
              lambda row: inventory.named_by_alias(row, quest, alias), 5)
        if taker is not None:
            game = "" if taker in ("", "host") else "client"
            ctx.player_command(game, {"cmd": "activate", "object": twin if game else ref})
        return {"ref": ref, "twin": twin}


    def is_heirloom(ctx, stack):
        """The stack is HEIRLOOM's sword, every piece of its extra data kept."""
        with require_reading():
            return stack.get("item") == IRON_SWORD and not inventory.heirloom(stack, HEIRLOOM)


    def heirlooms(ctx, instance, holder=0x14):
        return sum(stack["count"] for stack in ctx.item_stacks(instance, holder) if ctx.is_heirloom(stack))


    def loose_swords(ctx, instance):
        """The iron swords lying in that game's loaded cells that it made at run time (0xFF ids), by id; a deleted or
        disabled one (picked up) is not lying there."""
        return {ref: fields for ref, fields in ctx.world_state(instance).items()
                if fields["base"] == IRON_SWORD and ref >> 24 == 0xFF and not fields["flags"] & (FORM_DELETED | FORM_DISABLED)}


    def new_loose_sword(ctx, instance, before):
        """The one iron sword lying in that game that was not there before, else None (two fail: a duplicate)."""
        made = set(ctx.loose_swords(instance)) - before
        if problems := inventory.duplicate_swords(made):
            sample(ctx, f"[{instance or 'host'}] one new sword", sorted(made), problems)
            raise ctx.failure(f"[{instance or 'host'}] " + " | ".join(problems))
        return next(iter(made), None)


    def put_back_heirlooms(ctx, swords_before, held, heirlooms_held):
        """Clean-up: the players carry what they did before (the heirlooms removed as their own stacks), and no sword made
        here is left lying."""
        for name in ("", "client"):
            if (extra := ctx.heirlooms(name) - heirlooms_held[name]) > 0:
                ctx.player_command(name, {"cmd": "store", "item": IRON_SWORD, "count": extra, "container": 0})
            remove_surplus(ctx, name, IRON_SWORD, held[name])
            for ref in set(ctx.loose_swords(name)) - swords_before[name]:
                discard(ctx, name, ref)


    def heirloom_start(ctx):
        """What a dropped-items scenario puts back: the loose swords lying, the swords and heirlooms each player carries."""
        return ({name: set(ctx.loose_swords(name)) for name in ("", "client")},
                {name: count_now(ctx, name, 0x14, IRON_SWORD) for name in ("", "client")},
                {name: ctx.heirlooms(name) for name in ("", "client")})


    def form_save(ctx, instance, form, **fields):
        """The form's save data in that game (FormState::Save), as the harness's form_save gives it."""
        return ctx.player_command(instance, {"cmd": "form_save", "form": form, **fields})
