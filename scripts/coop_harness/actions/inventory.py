"""Actions for the co-op harness."""
from ..common import (
    FORM_DELETED,
    FORM_DISABLED,
    HEIRLOOM,
    IRON_SWORD,
    ITEM_LISTS,
    LISTS_SHOWN,
    TAKE_ALL_KEY,
    WEAPON_DRAWN,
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


    def expect_death_weapon_kept(ctx, instance, other):
        """`instance`'s player dies with its sword drawn: nothing falls on either game (DropHeldItemsOnDeath 37320 is
        skipped for a player), and once respawned it holds the sword again (death-drops.md)."""
        who = f"[{instance or 'host'}]"
        carried = ctx.item_count(instance, 0x14, IRON_SWORD) or 0
        hands = lambda: (ctx.player_snapshot(instance).get("state") or {}).get("hands", [])
        if IRON_SWORD not in hands() or ctx.weapon_state(instance) != WEAPON_DRAWN:
            raise ctx.failure(f"{who} the player does not hold the sword drawn")
        ctx.console_on(instance, "player.kill")
        ctx.wait_for(f"{who} the player is dead", lambda: ctx.player_snapshot(instance).get("state", {}).get("dead"), 10)
        for game in (instance, other):
            if swords := ctx.loose_swords(game):
                raise ctx.failure(f"[{game or 'host'}] the dead player's sword fell: {sorted(f'{ref:X}' for ref in swords)}")
        if (ctx.item_count(instance, 0x14, IRON_SWORD) or 0) != carried:
            raise ctx.failure(f"{who} the dead player no longer carries the sword")
        ctx.wait_for(f"{who} the player respawns", lambda: not ctx.player_snapshot(instance).get("state", {}).get("dead"), 40)
        ctx.wait_for(f"{who} the respawned player holds the sword", lambda: IRON_SWORD in hands(), 10)
        for game in (instance, other):
            if swords := ctx.loose_swords(game):
                raise ctx.failure(f"[{game or 'host'}] a sword lies there after the respawn: {sorted(f'{ref:X}' for ref in swords)}")
        if (ctx.item_count(instance, 0x14, IRON_SWORD) or 0) != carried:
            raise ctx.failure(f"{who} the respawned player carries {ctx.item_count(instance, 0x14, IRON_SWORD)} swords, not {carried}")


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

