"""Actions for the co-op harness."""
from .physics import place_before
from ..checks import Missing, chest, inventory
from ..checks.inventory import equals, ready
from ..errors import Inconclusive
from ..evidence import check, sample, until
from ..common import (
    FORM_DELETED,
    FORM_DISABLED,
    HEIRLOOM,
    IRON_SWORD,
    ITEM_LISTS,
    LISTS_SHOWN,
    TAKE_ALL_KEY,
)


def guest_record(ctx, item):
    """The host keeps the guest bag in its party record. The copy wears only the outfit."""
    return ctx.player_command("host", {"cmd": "guest_item_count", "item": item}).get("count")


def open_menus(ctx, game):
    # An unreadable status must not look like a closed menu.
    return (ctx.game(game).read_status(live=True) or {}).get("menus")


def chest_list(ctx, game, seconds=5):
    until(ctx, f"[{game or 'host'}] the chest's menu shows its lists",
          lambda: ctx.menu_var(game, "ContainerMenu", ITEM_LISTS + ".currentState"),
          lambda state: chest.lists(state, LISTS_SHOWN), seconds)


def wait_count(ctx, description, game, holder, item, expected, seconds, *, setup=False):
    return until(ctx, description, lambda: ctx.item_count(game, holder, item) if holder is not None else None,
                 lambda n: equals(n, expected, f"{item:X} count"), seconds, setup=setup)


def count_now(ctx, game, holder, item):
    value = ctx.item_count(game, holder, item)
    if type(value) is not int:
        raise Inconclusive(f"[{game or 'host'}] unreadable count of {item:X} on {holder:X}")
    return value


def purses(ctx, description="every copy carries its player's gold", expected=None, *, setup=False):
    row = until(ctx, description, ctx.carried_gold, lambda row: inventory.balances(row, expected), 10, setup=setup)
    return {"": row["host player"], "client": row["client player"]}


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


def equip_roundtrip(ctx, actor_instance, ref, observer, observed, label, ready_weapon=False):
    """Follow the same copy through equip, optional draw and sheathe, and removal."""
    owner = 0x14 if ref == "player" else int(ref, 16)
    original = None

    def copy():
        actors = ctx.actors_on(observer)
        form = observed(actors)
        if form is None:
            return None
        row = actors[str(form)]
        if original is not None and form != original:
            check(ctx, f"{label} kept the original actor", form, lambda value: equals(value, original, "copy"))
        return dict(form=form, equipped=row.get("equipped"), drawn=row.get("weapon_drawn"))

    def sword(present):
        verb = "wears" if present else "removed"
        until(ctx, f"[{actor_instance or 'host'}] the owner {verb} the Iron Sword",
              lambda: ctx.actor_state(actor_instance, owner).get("equipment"),
              lambda row: inventory.equipped(row, IRON_SWORD, present), 5)
        return until(ctx, f"[{observer or 'host'}] {label} {verb} the Iron Sword", copy,
                     lambda row: inventory.equipped(row["equipped"], IRON_SWORD, present), 15)["form"]

    ctx.show(observer, observed)
    if ready_weapon:
        ctx.give_sword(actor_instance)
    else:
        ctx.console_on(actor_instance, f"{ref}.additem {IRON_SWORD:08X} 1")
        ctx.console_on(actor_instance, f"{ref}.equipitem {IRON_SWORD:08X}")
    original = sword(True)
    ctx.hold()
    if ready_weapon:
        ctx.draw(actor_instance)
        until(ctx, f"{label} draws the sword", copy, lambda row: equals(row["drawn"], True, "drawn"), 5)
        ctx.hold()
        ctx.sheathe(actor_instance)
        until(ctx, f"{label} sheathes the sword", copy, lambda row: equals(row["drawn"], False, "drawn"), 5)
    ctx.console_on(actor_instance, f"{ref}.unequipitem {IRON_SWORD:08X}")
    sword(False)
    ctx.hold()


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
        place_before(ctx, instance, chest, 100)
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


    def party_carry(ctx, item):
        """Each player's and copy's count of `item`, by stack name: {"host player": {"[Q] Bucket": 1}, "host copy": ...};
        "all" is None for a missing copy or an unread count."""
        carried = {}
        for game in ("", "client"):
            for who, holder in (("player", 0x14), ("copy", ctx.player_copy(game))):
                if holder is None:
                    carried[f"{game or 'host'} {who}"] = {"all": None}
                    continue
                stacks = [st for st in ctx.item_stacks(game, holder) if st["item"] == item]
                named = sum(st["count"] for st in stacks)
                carried[f"{game or 'host'} {who}"] = {**{st["name"] or "plain": st["count"] for st in stacks if st["name"]},
                                                      "all": ctx.item_count(game, holder, item),
                                                      **({"named": named} if named else {})}
        return carried


    def alias_item(ctx, item, quest=0x39645, alias=16, stage=10, taker=None):
        """The quest runs at `stage`, its reference alias holding an `item` placed before the host's player (MS13's
        ArvelsJournal alias by default): the reference, and the guest's twin of it; `taker` (host or guest) picks it up."""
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
        if taker is not None:
            game = "" if taker in ("", "host") else "client"
            ctx.player_command(game, {"cmd": "activate", "object": twin if game else ref})
        return {"ref": ref, "twin": twin}


    def is_heirloom(ctx, stack):
        """The stack is HEIRLOOM's sword, every piece of its extra data kept."""
        try:
            return stack.get("item") == IRON_SWORD and not inventory.heirloom(stack, HEIRLOOM)
        except Missing as error:
            raise Inconclusive(str(error)) from error


    def heirlooms(ctx, instance, holder=0x14):
        return sum(stack["count"] for stack in ctx.item_stacks(instance, holder) if ctx.is_heirloom(stack))


    def loose_swords(ctx, instance):
        """The iron swords lying in that game's loaded cells that it made at run time (0xFF ids), by id; a deleted or
        disabled one (picked up) is not lying there."""
        return {ref: fields for ref, fields in ctx.world_state(instance).items()
                if fields["base"] == IRON_SWORD and ref >> 24 == 0xFF and not fields["flags"] & (FORM_DELETED | FORM_DISABLED)}

    def describe_stacks(ctx, stacks):
        return "; ".join(f"{s['count']}x {s['item']:X} health {s['health']:.2f} ench {s['enchantment']:X} ({s['enchant_charge']}, "
                         f"charge {s['charge']:.0f}) name '{s['name']}'" for s in stacks) or "none"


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
            if (extra := count_now(ctx, name, 0x14, IRON_SWORD) - held[name]) > 0:
                ctx.console_on(name, f"player.removeitem {IRON_SWORD:X} {extra}")
            for ref in set(ctx.loose_swords(name)) - swords_before[name]:
                ctx.console_on(name, f"{ref:X}.disable")
                ctx.console_on(name, f"{ref:X}.markfordelete")


    def heirloom_start(ctx):
        """What a dropped-items scenario puts back: the loose swords lying, the swords and heirlooms each player carries."""
        return ({name: set(ctx.loose_swords(name)) for name in ("", "client")},
                {name: count_now(ctx, name, 0x14, IRON_SWORD) for name in ("", "client")},
                {name: ctx.heirlooms(name) for name in ("", "client")})


    def form_save(ctx, instance, form, **fields):
        """The form's save data in that game (FormState::Save), as the harness's form_save gives it."""
        return ctx.player_command(instance, {"cmd": "form_save", "form": form, **fields})

