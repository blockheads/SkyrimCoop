"""Actions for the co-op harness."""
from ..common import (
    FORM_DELETED,
    FORM_DISABLED,
    HEIRLOOM,
    IRON_SWORD,
    ITEM_LISTS,
    LISTS_SHOWN,
    TAKE_ALL_KEY,
)


class InventoryActions:
    def actor_state(ctx, instance, form_id):
        _game = ctx.game(instance)
        return ((_game.read_status() or {}).get("world") or {}).get(str(form_id)) or {}


    def menu_var(ctx, instance, menu, path):
        _game = ctx.game(instance)
        return (_game.rpc({"cmd": "menu_var", "menu": menu, "path": path}) or {}).get("value")


    def item_differences(ctx, a, b, a_name, b_name):
        """Where two {item: count} differ, as 'item: 2 (host) vs 0 (client)'."""
        return "; ".join(f"{item:X}: {a.get(item, 0)} ({a_name}) vs {b.get(item, 0)} ({b_name})"
                         for item in sorted(set(a) | set(b)) if a.get(item, 0) != b.get(item, 0))


    def take_all(ctx, instance, chest):
        """The player opens the chest (activates it) and takes everything (R), which closes it."""
        ctx.place_before(instance, chest, 100)
        ctx.activate_on(instance, chest)
        ctx.take_from_open_container(instance)


    def take_from_open_container(ctx, instance):
        """The container's menu shows its lists; the player takes everything (R), which closes it."""
        who = f"[{instance or 'host'}]"
        ctx.wait_for(f"{who} the chest's menu shows its lists",
                 lambda: ctx.menu_var(instance, "ContainerMenu", ITEM_LISTS + ".currentState") in LISTS_SHOWN, 5)
        ctx.tap_key(instance, TAKE_ALL_KEY)
        ctx.wait_for(f"{who} the menu closed", lambda: ctx.takes_input(instance), 5)


    def item_stacks(ctx, instance, holder=0x14):
        """A loose item's own count and extra data, or each stack with extra data a container or actor holds."""
        return ctx.player_command(instance, {"cmd": "item_stacks", "object": holder})["stacks"]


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
        ctx.wait_for("[host] the quest runs", lambda: ctx.quest_stage("", quest) == stage, 10)
        lying = {game: {r for r, f in ctx.world_state(game).items() if f["base"] == item} for game in ("", "client")}
        ctx.run_console(f"player.placeatme {item:X} 1")
        ref = ctx.wait_for("[host] the item lies in its world", lambda: next(
            (r for r, f in ctx.world_state("").items() if r not in lying[""] and f["base"] == item), None), 10)
        ctx.player_command("", {"cmd": "quest_force_alias", "quest": quest, "alias": alias, "ref": ref})
        ctx.wait_for(f"[host] the alias holds {ref:X}",
                     lambda: ctx.quest_snapshot("", quest)["aliases"].get(alias, (0,))[0] == ref, 5)
        twin = ctx.wait_for("[client] the item lies in its world", lambda: next(
            (r for r, f in ctx.world_state("client").items() if r not in lying["client"] and f["base"] == item
             and not f["flags"] & (FORM_DELETED | FORM_DISABLED)), None), 10)
        if taker is not None:
            game = "" if taker in ("", "host") else "client"
            ctx.player_command(game, {"cmd": "activate", "object": twin if game else ref})
        return {"ref": ref, "twin": twin}


    def is_heirloom(ctx, stack):
        """The stack is HEIRLOOM's sword, every piece of its extra data kept."""
        return (stack["item"] == IRON_SWORD and stack["name"] == HEIRLOOM["name"] and stack["enchantment"] == HEIRLOOM["enchantment"]
                and abs(stack["health"] - HEIRLOOM["health"]) < 0.01 and abs(stack["charge"] - HEIRLOOM["charge"]) < 1
                and stack["enchant_charge"] == HEIRLOOM["enchant_charge"])


    def heirlooms(ctx, instance, holder=0x14):
        return sum(stack["count"] for stack in ctx.item_stacks(instance, holder) if ctx.is_heirloom(stack))


    def loose_swords(ctx, instance):
        """The iron swords lying in that game's loaded cells that it made at run time (0xFF ids), by id; a deleted or
        disabled one (picked up) is not lying there."""
        return {ref: fields for ref, fields in ctx.world_state(instance).items()
                if fields["base"] == IRON_SWORD and ref >> 24 == 0xFF and not fields["flags"] & (FORM_DELETED | FORM_DISABLED)}


    def loose_sword_rows(ctx, instance):
        """Each loose iron sword in that game in a line: id, flags, owner, where its reference and its body are, the body's state."""
        def row(fields):
            body = (fields.get("collision") or [{}])[0]
            return {"id": f"{fields['id']:X}", "flags": f"{fields['flags']:X}", "owner": fields.get("owner"),
                    "position": [round(v) for v in fields["position"]], "body": body.get("node"), "in_world": body.get("in_world"),
                    "motion": body.get("motion"), "awake": body.get("awake"), "body_position": [round(v) for v in body.get("position", ())]}
        return [row(fields) for fields in ctx.loose_swords(instance).values()]


    def describe_stacks(ctx, stacks):
        return "; ".join(f"{s['count']}x {s['item']:X} health {s['health']:.2f} ench {s['enchantment']:X} ({s['enchant_charge']}, "
                         f"charge {s['charge']:.0f}) name '{s['name']}'" for s in stacks) or "none"


    def new_loose_sword(ctx, instance, before):
        """The one iron sword lying in that game that was not there before, else None (two fail: a duplicate)."""
        made = set(ctx.loose_swords(instance)) - before
        if len(made) > 1:
            raise ctx.failure(f"[{instance or 'host'}] {len(made)} new iron swords lie in its world, not one: "
                              + ", ".join(f"{ref:X}" for ref in sorted(made)))
        return next(iter(made), None)


    def put_back_heirlooms(ctx, swords_before, held, heirlooms_held):
        """Clean-up: the players carry what they did before (the heirlooms removed as their own stacks), and no sword made
        here is left lying."""
        for name in ("", "client"):
            if (extra := ctx.heirlooms(name) - heirlooms_held[name]) > 0:
                ctx.player_command(name, {"cmd": "store", "item": IRON_SWORD, "count": extra, "container": 0})
            if (extra := (ctx.item_count(name, 0x14, IRON_SWORD) or 0) - held[name]) > 0:
                ctx.console_on(name, f"player.removeitem {IRON_SWORD:X} {extra}")
            for ref in set(ctx.loose_swords(name)) - swords_before[name]:
                ctx.console_on(name, f"{ref:X}.disable")
                ctx.console_on(name, f"{ref:X}.markfordelete")


    def heirloom_start(ctx):
        """What a dropped-items scenario puts back: the loose swords lying, the swords and heirlooms each player carries."""
        return ({name: set(ctx.loose_swords(name)) for name in ("", "client")},
                {name: ctx.item_count(name, 0x14, IRON_SWORD) or 0 for name in ("", "client")},
                {name: ctx.heirlooms(name) for name in ("", "client")})


    def form_save(ctx, instance, form, **fields):
        """The form's save data in that game (FormState::Save), as the harness's form_save gives it."""
        return ctx.player_command(instance, {"cmd": "form_save", "form": form, **fields})

