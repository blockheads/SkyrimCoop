"""Host witnesses, party crimes and the guard's vanilla arrest choices."""
import math
import time
from contextlib import contextmanager

from ..actions import dialogue
from ..actions.actors import discard_spawn, host_actors
from ..actions.crime import setup, targets
from ..actions.expectations import GAMES
from ..actions.inventory import count_now, open_menus, wait_count
from ..actions.magic import reading
from ..actions.physics import place_before
from ..actions.travel import arrived_party
from ..checks import Missing, actors, arrest, chest, crime as rules, dialogue as talk, menus, travel
from ..checks.inventory import counts, equals, menu_state, number, point
from ..common import (ESCAPE_KEY, GOLD, HOME_CELL, ITEM_LISTS, LISTS_SHOWN, PLAYER_BASE,
                      SMALL_CHEST, SWEETROLL, TAKE_ALL_KEY)
from ..errors import Inconclusive, cleanup
from ..evidence import check, sample, until
from ..utilities import log

FALKREATH, SECOND_HOLD = 0x28170, 0x2816B
WHITERUN, GUARD, ORGNAR = 0x267EA, 0x267EE, 0x13479
TOPICS = {"fine": 0x267DB, "jail": 0x267DD, "resist": 0x267DC}
JAIL_ITEMS = (0xA, 0x13105, 0x13106)  # a lockpick and prisoner clothes
LOCK_MENU = "Lockpicking Menu"


def guest_container_fine(ctx):
    """The guest loots an owned container, then pays with personal confiscation."""
    guest_theft(ctx, from_menu=True)


def guest_murder_alarm(ctx):
    """The host's native murder alarm accepts its guest copy as the criminal."""
    guest_theft(ctx, alarm="murder")


def guest_lockpick_alarm(ctx):
    """The guest's real lock menu uses host witnesses and cannot charge a caught attempt twice."""
    guest_theft(ctx, alarm="lockpick")


def guest_theft(ctx, from_menu=False, alarm=None):
    """Prove the witness can see a crime, isolate the guest, then disable detection as a control."""
    with theft_fixture(ctx, from_menu, alarm) as (spawned, guest_before, picks):
        witness, copy = isolate_guest(ctx, spawned)
        if from_menu:
            loot_chest(ctx, witness, copy, guest_before[SWEETROLL])
        elif alarm == "lockpick":
            pick_lock(ctx, witness, copy, picks)
        elif alarm == "murder":
            # The victim cannot witness its own murder.
            victim = spawn_npc(ctx, 0x13475, spawned, at=witness)
            crime(ctx, action="murder", actor=copy, target=victim)

        wait_charge(ctx, "host witnesses judge the guest crime")
        rows = until(ctx, "the guest receives the resulting party bounty", ctx.party_bounty, rules.agreed, 10)
        if alarm is None:
            known = {who: ctx.crime_command("", "known_crime", actor=body, target=SMALL_CHEST).get("known")
                     for who, body in (("host", 0x14), ("guest copy", copy))}
            check(ctx, "native records identify both party criminals", known,
                  lambda row: counts(row, {"host": True, "guest copy": True}))
        if from_menu:
            pay_for_loot(ctx, rows["host"], guest_before[SWEETROLL])

        restore(ctx, {})
        ctx.console_on("", "tdetect")
        try:
            steal_gold(ctx, "client")
            watch_bounty(ctx, "unseen guest theft earns no bounty", rules.uncharged, 2)
        finally:
            with cleanup(ctx):
                ctx.console_on("", "tdetect")


def guest_trespass_state(ctx):
    """Cell ownership changes both the guest copy's flag and the party's native permission."""
    copy = guest_body(ctx)
    read = lambda: ctx.crime_command("", "trespass_state", actor=copy)
    with setup("original cell owner"):
        owner = talk.field(read(), "owner")
    try:
        crime(ctx, action="set_cell_owner", owner=ORGNAR)
        until(ctx, "host ownership marks the guest copy as trespassing", read, lambda r: rules.trespass(r, True), 5)
        crime(ctx, action="set_cell_owner", owner=PLAYER_BASE)
        until(ctx, "party ownership clears the guest copy's trespass state", read, lambda r: rules.trespass(r, False), 5)
    finally:
        with cleanup(ctx):
            crime(ctx, action="set_cell_owner", owner=owner)


def guest_crime_flags(ctx):
    """A fresh witness reacts to a guest criminal. Paying the fine ends that hostility."""
    with assault_fixture(ctx) as (spawned, copy):
        pardon(ctx)
        victim, fine = assault(ctx, spawned, copy)
        witness = recognize_guest(ctx, spawned, victim, copy)
        end_alarm(ctx, witness, copy, fine)


def guest_guard_jail(ctx):
    """The guest's crime and jail choice send both players to the same cell."""
    guard_arrest(ctx)


def host_guard_jail(ctx):
    """The host steals and chooses jail, bringing the guest along."""
    guard_arrest(ctx, offender="")


def guest_guard_fine(ctx):
    """The guest pays the fine once through vanilla dialogue without going to jail."""
    guard_arrest(ctx, outcome="fine")


def guest_guard_resists(ctx):
    """The resisting guest becomes the guard's combat target while the host stays unseen."""
    protected = []
    try:
        for _, game in GAMES:
            ctx.console_on(game, "tgm")
            protected.append(game)
        guard_arrest(ctx, outcome="resist")
    finally:
        for game in protected:
            with cleanup(ctx):
                ctx.console_on(game, "tgm")


def guard_arrest(ctx, outcome="jail", offender="client"):
    """The guard initiates arrest. The offender chooses with W/S and E."""
    with guard_fixture(ctx, offender) as (guard, copy, body, rolls, origin):
        steal_from_guard(ctx, guard, body, offender, rolls)
        amount = wait_charge(ctx, "the witnessed theft charges the party", WHITERUN, witness=(guard, body))
        purse = ctx.player_golds()
        guard_dialogue(ctx, guard, copy, "for the guard arrest", require_all=True)
        ctx.pick_with_keys(offender, TOPICS[outcome])
        if outcome == "resist":
            until(ctx, "the guard fights the resisting guest", lambda: targets(ctx, guard),
                  lambda row: rules.target(row, body), 15)
            sentence(ctx, outcome, WHITERUN)
            return

        destination = follow_host(ctx, origin)
        sentence(ctx, outcome, WHITERUN, destination, expected=0x4A376 if outcome == "jail" else None)
        if outcome == "jail":
            check(ctx, "the party shares the host's jail cell", positions(ctx), arrest.jailed)
        else:
            shared(ctx, WHITERUN, (0, 0))
            ctx.wait_golds("only the offender paid the fine, once", {**purse, offender: purse[offender] - amount})


def crime(ctx, game="", action="read", **values):
    return ctx.player_command(game, {"cmd": "crime", "action": action, **values})


def bounty(ctx, game=""):
    """Keep the numeric faction keys and tuple amounts used by ownership scenarios."""
    with setup("reading bounty"):
        return rules.bounties(ctx.crime_command(game, "read"))


def enemies(ctx, game=""):
    with setup("reading crime flags"):
        return rules.enemies(ctx.crime_command(game, "read"))


def shared(ctx, faction, amounts):
    until(ctx, f"party bounty {faction:X} is {amounts}", ctx.party_bounty,
          lambda rows: rules.hold_amounts(rows, faction, amounts), 10)


def wait_charge(ctx, description, faction=None, *, hostile=False, witness=None):
    def read():
        reply = ctx.crime_command("", "read")
        if witness and not sum(rules.bounties(reply).get(faction, (0, 0))):
            guard, body = witness
            reply = dict(reply, seen=sight(ctx, guard, body))
        return reply

    def problems(reply):
        if faction is None:
            return rules.at_least(rules.total(rules.bounties(reply)), 1, "host bounty")
        return rules.charged(reply, faction, hostile=hostile)

    reply = until(ctx, description, read, problems, 10)
    if faction is not None:
        amounts = rules.bounties(reply)[faction]
        if hostile:
            shared(ctx, faction, amounts)
        return sum(amounts)


def watch_bounty(ctx, description, problems, seconds):
    """A charge cannot be undone by a clean reading at the end of the observation window."""
    start = time.monotonic()
    while True:
        try:
            rows = rules.ledger(ctx.crime_command("", "read"))
        except (Missing, Inconclusive) as error:
            sample(ctx, description, None, gap=str(error), seconds=time.monotonic() - start)
            raise Inconclusive(f"{description}: {error}") from error
        elapsed = time.monotonic() - start
        found = problems(rows)
        if found or elapsed >= seconds:
            sample(ctx, description, rows, found, seconds=elapsed)
            if found:
                raise ctx.failure(f"{description} after {elapsed:.2f}s: " + " | ".join(found))
            return
        time.sleep(min(0.05, seconds - elapsed))


def original_crime(ctx):
    with setup("original crime state"):
        reply = crime(ctx)
        return rules.bounties(reply), rules.enemies(reply)


def restore(ctx, rows, hostile=()):
    with setup("restoring the party's crime state"):
        current = crime(ctx)
        factions = set(rules.bounties(current)) | set(rows)
        for faction in factions:
            violent, nonviolent = rows.get(faction, (0, 0))
            crime(ctx, action="set", faction=faction, violent=violent, nonviolent=nonviolent)
        # Setting gold can change the enemy flags.
        for faction in rules.enemies(crime(ctx) if factions else current) ^ set(hostile):
            crime(ctx, action="set_enemy", faction=faction, enemy=faction in hostile)


def spawn_npc(ctx, base, spawned, at=None):
    with setup(f"placing NPC {base:X}"):
        before = set(host_actors(ctx))
        origin = f"{at:X}" if at is not None else "player"
        ctx.console_on("", f"{origin}.placeatme {base:X} 1")

        def created():
            actors = ctx.local_player("").get("local_actors")
            if not isinstance(actors, dict):
                return None
            added = [int(key) for key in actors.keys() - before
                     if (actors[key].get("identity") or {}).get("base") in (None, base)]
            if len(added) > 1:
                raise Inconclusive(f"ambiguous spawn of {base:X}: {added}")
            return added and added[0]

        actor = ctx.wait_for("a local crime-fixture NPC", created, 10)
        spawned.append(actor)
        if at is not None:
            ctx.console_on("", f"{actor:X}.moveto {at:X}")
        return actor


def remove_npcs(ctx, spawned):
    for actor in spawned:
        with cleanup(ctx):
            crime(ctx, action="reset_alarm", actor=actor)
        discard_spawn(ctx, actor)


def guest_body(ctx):
    copy = ctx.player_copy("")
    if not copy:
        raise Inconclusive("no copy of the guest on the host")
    return copy


def npc_copy(ctx, actor):
    with setup(f"guest copy of {actor:X}"):
        sid = check(ctx, f"registration of {actor:X}", ctx.host_npc_state(actor).get("session_id"),
                    actors.assigned, setup=True)
        return ctx.copy_of("client", sid)


def positions(ctx):
    return {who: ctx.local_player(game).get("position") for who, game in GAMES}


def face_guest(ctx, witness, player="client"):
    """Turn the host's witness toward the actual placement, including any fallback bearing."""
    with setup("facing the witness"):
        guest = point(ctx.local_player(player).get("position"), "player")
        npc = point(ctx.host_npc_state(witness).get("position"), "witness")
        yaw = math.degrees(math.atan2(guest[0] - npc[0], guest[1] - npc[1])) % 360
        ctx.console_on("", f"{witness:X}.setangle z {yaw}")
        return yaw


def sight(ctx, witness, target):
    # Supplementary diagnostics should never turn a measured mismatch into a gap.
    try:
        row = reading(ctx, "", "sight", actor=witness, target=target)
    except Inconclusive as error:
        return {"gap": str(error)}
    return {key: value for key, value in row.items() if key != "rays"}


def detection(ctx, description, witness, target, *, seen=True):
    def read():
        row = ctx.crime_command("", "detection", actor=witness, target=target)
        if target == 0x14 and rules.detected(row, seen):
            return dict(row, sight=sight(ctx, witness, target))
        return row

    until(ctx, description, read, lambda row: rules.detected(row, seen), 10, setup=True)


def chest_owner(ctx):
    with setup("test-room chest"):
        world = ctx.player_command("", {"cmd": "world_state", "ids": [SMALL_CHEST]})
        for ref in talk.field(world, "references", list):
            if ref.get("id") == SMALL_CHEST:
                # WorldState omits owner on an unowned reference.
                return talk.field({"owner": ref.get("owner", 0)}, "owner")
        raise Inconclusive("the test-room chest is not loaded")


def invisibility(ctx):
    with setup("host invisibility"):
        skill = ctx.player_command("", {"cmd": "skill", "actor": 0x14, "index": 54})
        return number(skill.get("level"), "invisibility")


def carried(ctx, game, items):
    return {item: count_now(ctx, game, 0x14, item) for item in items}


def restore_items(ctx, game, before, *, container=False):
    with cleanup(ctx):
        now = ctx.container_items(game, SMALL_CHEST) if container else carried(ctx, game, before)
        holder = f"{SMALL_CHEST:X}" if container else "player"
        for item in set(now) | set(before):
            diff = before.get(item, 0) - now.get(item, 0)
            if diff:
                action = "additem" if diff > 0 else "removeitem"
                with cleanup(ctx):
                    ctx.console_on(game, f"{holder}.{action} {item:X} {abs(diff)}")


@contextmanager
def theft_fixture(ctx, from_menu, alarm):
    home, guest = ctx.player_cell(""), ctx.player_cell("client")
    if not home or home != guest:
        raise Inconclusive(f"party must start together, host cell {home}, guest cell {guest}")
    owner = chest_owner(ctx)
    place_before(ctx, "", SMALL_CHEST, 160)
    before = original_crime(ctx)
    contents = ctx.container_items("", SMALL_CHEST) if from_menu else {}
    lock = ctx.cell_objects("").get(SMALL_CHEST) if alarm == "lockpick" else None
    if alarm == "lockpick" and (not lock or type(lock.get("locked")) is not bool or type(lock.get("lock_level")) is not int):
        raise Inconclusive("original chest lock unavailable")
    picks = count_now(ctx, "client", 0x14, 0xA) if lock else 0
    guest_before = carried(ctx, "client", set(contents) | {GOLD, SWEETROLL}) if from_menu else {}
    invisible, spawned = invisibility(ctx), []
    try:
        yield spawned, guest_before, picks
    finally:
        if from_menu:
            with cleanup(ctx):
                ctx.menu("client", "ContainerMenu", show=False)
        if lock:
            with cleanup(ctx):
                if LOCK_MENU in ctx.menus("client", required=True):
                    ctx.tap_key("client", ESCAPE_KEY)
            with cleanup(ctx):
                ctx.lock_on("", SMALL_CHEST, lock["locked"], lock["lock_level"])
            if not picks:
                with cleanup(ctx):
                    ctx.console_on("client", "player.removeitem a 1")
        with cleanup(ctx):
            ctx.console_on("", f"player.setav invisibility {invisible}")
        with cleanup(ctx):
            crime(ctx, action="set_owner", target=SMALL_CHEST, owner=owner)
        with cleanup(ctx):
            restore(ctx, *before)
        if from_menu:
            restore_items(ctx, "", contents, container=True)
            restore_items(ctx, "client", guest_before)
        remove_npcs(ctx, spawned)


def steal_gold(ctx, player):
    crime(ctx, player, "theft", target=SMALL_CHEST, item=GOLD, count=100)


def isolate_guest(ctx, spawned):
    first = spawn_npc(ctx, ORGNAR, spawned)
    crime(ctx, action="set_owner", target=SMALL_CHEST, owner=ORGNAR)
    place_before(ctx, "", first, 100, bearing=0)
    bearing = face_guest(ctx, first, "")
    # At 20 degrees the players bump. At 45 they stand ~86 units apart, both in sight.
    place_before(ctx, "client", npc_copy(ctx, first), 120, bearing=round(bearing + 45) % 360)
    until(ctx, "the players stand apart, out of bump range", lambda: positions(ctx), rules.apart, 5, setup=True)
    detection(ctx, "Orgnar sees the host for the positive control", first, 0x14)
    restore(ctx, {})
    steal_gold(ctx, "")
    wait_charge(ctx, "the positive host theft earns native bounty")

    # The first witness remembers the host through invisibility. Replace him in the same spot.
    restore(ctx, {})
    crime(ctx, action="reset_alarm")
    ctx.console_on("", "player.setav invisibility 1")
    witness = spawn_npc(ctx, ORGNAR, spawned, at=first)
    face_guest(ctx, witness)
    crime(ctx, action="reset_alarm", actor=first)
    ctx.console_on("", f"{first:X}.disable")
    until(ctx, "the host makes no noise after a bump", lambda: reading(ctx, "", "sight", actor=witness, target=0x14),
          lambda row: equals(row.get("target_noise"), 0, "host noise"), 8, setup=True)
    detection(ctx, "the host is unseen in the guest theft control", witness, 0x14, seen=False)
    copy = guest_body(ctx)
    detection(ctx, "Orgnar sees the guest's host-side copy", witness, copy)
    return witness, copy


def take_all(ctx, game, description):
    ctx.activate_on(game, SMALL_CHEST)
    take_open_chest(ctx, game, description)


def take_open_chest(ctx, game, description):
    def read():
        state = ctx.menu_var(game, "ContainerMenu", ITEM_LISTS + ".currentState")
        return dict(state=state, menus=open_menus(ctx, game) if state is None else None)

    until(ctx, description, read, lambda row: rules.chest_ready(row, LISTS_SHOWN), 5)
    ctx.tap_key(game, TAKE_ALL_KEY)


def guest_rolls(ctx):
    return [s for s in ctx.item_stacks("client", 0x14) if s["item"] == SWEETROLL]


def loot_chest(ctx, witness, copy, original_rolls):
    # hand-written: the recorded ownership check and the fine share the guest's Take All.
    until(ctx, "both games show Orgnar as the chest owner",
          lambda: {who: ctx.crime_command(game, "owns", target=SMALL_CHEST).get("owner") for who, game in GAMES},
          lambda row: counts(row, dict(host=ORGNAR, guest=ORGNAR)), 5, setup=True)
    ctx.console_on("client", f"player.additem {SWEETROLL:X} 1")
    until(ctx, "the guest has one more legitimate sweetroll before the theft", lambda: guest_rolls(ctx),
          lambda stacks: rules.sweetrolls(stacks, original_rolls + 1, ORGNAR, 0), 5, setup=True)
    ctx.console_on("", f"{SMALL_CHEST:X}.additem {SWEETROLL:X} 3")
    ctx.console_on("", f"{SMALL_CHEST:X}.additem f 100")
    wait_count(ctx, "the owned chest holds three sweetrolls", "", SMALL_CHEST, SWEETROLL, 3, 5, setup=True)
    until(ctx, "the guest sees the owned chest's contents",
          lambda: {who: ctx.container_items(game, SMALL_CHEST) for who, game in GAMES}, chest.agreement, 10)
    place_before(ctx, "client", SMALL_CHEST, 100)
    face_guest(ctx, witness)
    detection(ctx, "the host witness sees the guest at the container", witness, copy)
    with setup("aiming at the owned chest"):
        ctx.activate_ref("client", SMALL_CHEST, "chest")
    take_open_chest(ctx, "client", "the guest's actual container menu is ready")
    until(ctx, "the guest takes all and closes the menu", lambda: dialogue.input_state(ctx, "client"),
          talk.input_problems, 5)
    until(ctx, "the guest carries Orgnar's three sweetrolls alongside the unowned rolls", lambda: guest_rolls(ctx),
          lambda stacks: rules.sweetrolls(stacks, original_rolls + 1, ORGNAR, 3), 5)


def pay_for_loot(ctx, rows, original_rolls):
    check(ctx, "one faction charges for the theft", rows, rules.one_fine)
    faction, fine = next((int(key, 16), sum(amounts)) for key, amounts in rows.items() if any(amounts))
    coins = max(ctx.party_gold(), fine)
    ctx.set_party_gold(coins)
    crime(ctx, "client", "pay", faction=faction, stolen=True)
    shared(ctx, faction, (0, 0))
    wait_count(ctx, "the fine confiscates stolen rolls and keeps the unowned one", "client", 0x14,
               SWEETROLL, original_rolls + 1, 10)
    check(ctx, "only unowned sweetrolls remain after the fine", guest_rolls(ctx),
          lambda stacks: rules.sweetrolls(stacks, original_rolls + 1, ORGNAR, 0))
    ctx.wait_golds("only the guest pays the real container theft's fine, once", {"client": coins - fine, "": coins})


def pick_lock(ctx, witness, copy, picks):
    ctx.lock_on("", SMALL_CHEST, True, 25)
    until(ctx, "the owned lock reaches the guest", lambda: {"guest": ctx.cell_objects("client").get(SMALL_CHEST)},
          lambda row: menus.locks(row, True), 10)
    if not picks:
        ctx.console_on("client", "player.additem a 1")
    place_before(ctx, "client", SMALL_CHEST, 100)
    face_guest(ctx, witness)
    detection(ctx, "the host sees the guest at the lock", witness, copy)
    ctx.activate_on("client", SMALL_CHEST)
    until(ctx, "the actual guest lock menu opens", lambda: open_menus(ctx, "client"),
          lambda row: menu_state(row, LOCK_MENU, True), 5)
    crime(ctx, "client", "lock_check")
    # 51981 sends an alarm until the host's caught reply arrives. Poll the replicated charge instead.
    until(ctx, "both games see the charge for the attempt", ctx.party_bounty,
          lambda rows: rules.party_minimum(rows, 1), 10)
    check(ctx, "the lock menu receives the host's caught answer", crime(ctx, "client", "lock_check"),
          lambda row: equals(row.get("caught"), True, "caught"))
    with setup("first lock charge"):
        charged = rules.ledger(ctx.crime_command("", "read"))
    crime(ctx, "client", "lock_check")
    watch_bounty(ctx, "a caught lock attempt is charged only once", lambda rows: rules.changes(charged, rows), 0.5)
    ctx.tap_key("client", ESCAPE_KEY)
    until(ctx, "the lock menu closes", lambda: open_menus(ctx, "client"),
          lambda row: menu_state(row, LOCK_MENU, False), 5)


@contextmanager
def assault_fixture(ctx):
    before = original_crime(ctx)
    coins = count_now(ctx, "client", 0x14, GOLD)
    invisible, spawned, copy = invisibility(ctx), [], guest_body(ctx)
    try:
        restore(ctx, {})
        yield spawned, copy
    finally:
        with cleanup(ctx):
            crime(ctx, action="reset_alarm", actor=copy)
        with cleanup(ctx):
            crime(ctx, action="reset_alarm")
        remove_npcs(ctx, spawned)
        with cleanup(ctx):
            restore(ctx, *before)
        with cleanup(ctx):
            ctx.console_on("", f"player.setav invisibility {invisible}")
        restore_items(ctx, "client", {GOLD: coins})


def pardon(ctx):
    read = lambda: ctx.crime_command("client", "read")
    crime(ctx, action="set_enemy", faction=SECOND_HOLD, enemy=True)
    until(ctx, "a zero-bounty criminal flag reaches the guest", read, lambda row: rules.pardon(row, SECOND_HOLD, True), 10)
    crime(ctx, "client", "set_enemy", faction=SECOND_HOLD, enemy=False)
    until(ctx, "the guest cannot clear the party's criminal flag", read, lambda row: rules.pardon(row, SECOND_HOLD, True), 10)
    crime(ctx, action="set_enemy", faction=SECOND_HOLD, enemy=False)
    until(ctx, "the host's pardon clears that flag", read, lambda row: rules.pardon(row, SECOND_HOLD, False), 10)


def actor_bounty(ctx, game, actor):
    return ctx.crime_command(game, "actor_state", actor=actor, faction=WHITERUN).get("bounty")


def assault(ctx, spawned, copy):
    place_before(ctx, "", SMALL_CHEST, 160)
    ctx.console_on("", "player.setav invisibility 1")
    victim = spawn_npc(ctx, ORGNAR, spawned)
    place_before(ctx, "client", npc_copy(ctx, victim), 120, bearing=20)
    ctx.console_on("", f"{victim:X}.setangle z 0")
    detection(ctx, "the assault victim sees the guest's actual body", victim, copy)
    result = crime(ctx, action="assault", actor=copy, target=victim)
    log(f"native guest assault: {result.get('bounty')}")
    fine = wait_charge(ctx, "the native guest assault flags the party as criminals", WHITERUN, hostile=True)
    views = {"host copy": actor_bounty(ctx, "", copy), "guest": actor_bounty(ctx, "client", 0x14)}
    check(ctx, "native actor queries expose the party bounty", views,
          lambda row: counts(row, {"host copy": fine, "guest": fine}))
    return victim, fine


def recognize_guest(ctx, spawned, victim, copy):
    # A new NPC did not receive the assault alarm. Only the party's crime state can provoke it.
    npc = spawn_npc(ctx, ORGNAR, spawned, at=victim)
    ctx.console_on("", f"{npc:X}.setav aggression 1")
    ctx.console_on("", f"{npc:X}.setav confidence 4")
    ctx.console_on("", f"{npc:X}.setangle z 0")
    detection(ctx, "the host remains unseen", npc, 0x14, seen=False)
    detection(ctx, "the NPC sees the guest", npc, copy)
    reaction = lambda: ctx.crime_command("", "reaction", actor=npc, target=copy)
    check(ctx, "the NPC belongs to the crime faction", reaction(),
          lambda row: equals(row.get("crime_faction"), WHITERUN, "crime faction"), setup=True)
    until(ctx, "the NPC recognizes the guest's criminal hostility", reaction,
          lambda row: equals(row.get("hostile"), True, "hostile"), 10)
    until(ctx, "the NPC naturally fights the guest criminal", lambda: targets(ctx, npc),
          lambda row: rules.target(row, copy), 15)
    check(ctx, "a normal NPC has no party bounty", actor_bounty(ctx, "", npc),
          lambda value: equals(value, 0, "NPC bounty"))
    return npc


def end_alarm(ctx, npc, copy, fine):
    have = count_now(ctx, "client", 0x14, GOLD)
    if have < fine:
        ctx.console_on("client", f"player.additem f {fine - have}")
    until(ctx, "the host knows the chooser's purse",
          lambda: dict(copy=ctx.item_count("", copy, GOLD), guest=ctx.item_count("client", 0x14, GOLD)),
          lambda row: equals(row["copy"], talk.field(row, "guest"), "copy gold"), 10)
    crime(ctx, "client", "pay", faction=WHITERUN)
    shared(ctx, WHITERUN, (0, 0))
    def aftermath():
        row = targets(ctx, npc, copy=copy)
        if row.get("combat_target"):
            try:
                row["reaction"] = ctx.crime_command("", "reaction", actor=npc, target=copy)
                row["state"] = ctx.crime_command("", "actor_state", actor=npc, faction=WHITERUN)
            except Inconclusive as error:
                row["gap"] = str(error)
        return row

    until(ctx, "payment ends the guest's native alarm/combat", aftermath,
          lambda row: rules.target(row, 0), 10)
    until(ctx, "the NPC's crime hostility towards the guest clears",
          lambda: ctx.crime_command("", "reaction", actor=npc, target=copy),
          lambda row: equals(row.get("hostile"), False, "hostile"), 10)
    check(ctx, "the guest's native bounty view clears the paid fine", actor_bounty(ctx, "", copy),
          lambda value: equals(value, 0, "guest copy bounty"))


@contextmanager
def guard_fixture(ctx, offender):
    before, invisible, spawned = original_crime(ctx), invisibility(ctx), []
    origin = ctx.player_cell("")
    if not origin:
        raise Inconclusive("no starting cell for the arrest")
    contents = ctx.container_items("", SMALL_CHEST)
    items = (set(contents) | set(JAIL_ITEMS) | {SWEETROLL}) - {GOLD}
    inventory = {game: carried(ctx, game, items) for _, game in GAMES}
    golds, owner = ctx.player_golds(), chest_owner(ctx)
    with setup("original warning count"):
        warnings = talk.field(ctx.crime_command("", "read"), "warnings")
    try:
        restore(ctx, {})
        # Spent warnings make the owner's sight an alarm (37556). The guard itself owns the chest.
        ctx.crime_command("", "set_warnings", warnings=2)
        place_before(ctx, "", SMALL_CHEST, 160)
        ctx.console_on("", f"player.setav invisibility {1 if offender else 0}")
        guard = spawn_npc(ctx, GUARD, spawned)
        copy = npc_copy(ctx, guard)
        place_before(ctx, offender, copy if offender else guard, 120, bearing=20)
        ctx.console_on("", f"{guard:X}.setangle z 0")
        body = guest_body(ctx) if offender else 0x14
        detection(ctx, "the guard sees the offender", guard, body)
        if offender:
            detection(ctx, "the guard cannot see the host", guard, 0x14, seen=False)
        yield guard, copy, body, inventory[offender][SWEETROLL], origin
    finally:
        with cleanup(ctx):
            serve_time(ctx)
        with cleanup(ctx):
            crime(ctx, action="reset_alarm")
        with cleanup(ctx):
            if body := ctx.player_copy(""):
                crime(ctx, action="reset_alarm", actor=body)
        # The guard and chest are in the fixture cell, unloaded after release.
        with cleanup(ctx):
            if ctx.player_cell("") != origin:
                ctx.both_go(HOME_CELL)
        remove_npcs(ctx, spawned)
        with cleanup(ctx):
            crime(ctx, action="set_owner", target=SMALL_CHEST, owner=owner)
        with cleanup(ctx):
            ctx.crime_command("", "set_warnings", warnings=warnings)
        with cleanup(ctx):
            restore(ctx, *before)
        with cleanup(ctx):
            ctx.console_on("", f"player.setav invisibility {invisible}")
        restore_items(ctx, "", contents, container=True)
        for game, original in inventory.items():
            restore_items(ctx, game, original)
        with cleanup(ctx):
            ctx.set_golds(golds, wait=False)


def steal_from_guard(ctx, guard, body, offender, rolls):
    crime(ctx, action="set_owner", target=SMALL_CHEST, owner=GUARD)
    until(ctx, "the offender sees the owned chest", lambda: reading(ctx, offender, "form", form=SMALL_CHEST).get("owner"),
          lambda owner: equals(owner, GUARD, "owner"), 10)
    # An earlier flow may have emptied it. Taking nothing cannot trigger an arrest.
    ctx.console_on("", f"{SMALL_CHEST:X}.additem {SWEETROLL:X} 3")
    until(ctx, "the offender sees the guard's sweetrolls in the chest",
          lambda: ctx.container_items(offender, SMALL_CHEST).get(SWEETROLL, 0),
          lambda n: rules.at_least(n, 3, "chest rolls"), 10)
    place_before(ctx, offender, SMALL_CHEST, 100)
    face_guest(ctx, guard, offender)
    detection(ctx, "the guard sees the actual theft", guard, body)
    take_all(ctx, offender, "the offender's container menu is ready")
    until(ctx, "the theft closes the container", lambda: open_menus(ctx, offender),
          lambda names: menu_state(names, "ContainerMenu", False), 5)
    until(ctx, "the offender carries the guard's sweetrolls", lambda: ctx.item_count(offender, 0x14, SWEETROLL),
          lambda n: rules.at_least(n, rolls + 3, "offender rolls"), 5)


def guard_dialogue(ctx, guard, copy, description, *, require_all=False):
    dialogue.wait_open(ctx, "", guard, 20)
    dialogue.wait_open(ctx, "client", copy, 10)
    choices = ctx.client_shows_hosts_list(description)
    if require_all:
        check(ctx, "vanilla fine, jail and resist choices", choices, lambda rows: arrest.choices(rows, TOPICS.values()))
    dialogue.wait_voice(ctx, "", guard, playing=False, seconds=30)


def follow_host(ctx, origin, *, combined=False):
    destination = until(ctx, "the sentence or fine moves the host", lambda: ctx.player_cell(""),
                        lambda cell: travel.changed(cell, origin), 30)
    until(ctx, "the tether brings the whole party", lambda: arrived_party(ctx),
          lambda rows: arrest.together(rows, destination, controls=combined), 30)
    if not combined:
        until(ctx, "both arrivals finish", lambda: arrived_party(ctx), talk.input_both, 15)
    return destination


def sentence(ctx, outcome, faction, destination=None, *, expected=None):
    state = ctx.crime_command("", "jail_state")
    check(ctx, f"native {outcome} outcome", dict(destination=destination, state=state),
          lambda row: arrest.route(row, outcome, faction, cell=expected))
    return state


def serve_time(ctx):
    with setup("checking for a jail sentence"):
        if not talk.field(ctx.crime_command("", "jail_state"), "sentence"):
            return
    prison = ctx.player_cell("")
    ctx.console_on("", "serveTime")
    until(ctx, "cleanup completes the native sentence and both releases",
          lambda: dict(sentence=ctx.crime_command("", "jail_state").get("sentence"), views=arrived_party(ctx)),
          lambda row: arrest.released(row, prison), 45)
