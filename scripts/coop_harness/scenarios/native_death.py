"""Load one dead guest checkpoint after a wipe and again during ordinary play."""
import math
from contextlib import ExitStack
from time import monotonic

from . import arrival, native_save, party_save
from ..common import FIREBOLT, INN_DOOR_INSIDE
from ..utilities import log


def observe(ctx, label, check, timeout=15):
    last = {}

    def read():
        for who in native_save.PLAYERS:
            last[who] = ctx.game(who).rpc({"cmd": "death_status"}) or {}
        if all(row.get("ok") for row in last.values()) and check(last["host"], last["guest"]):
            return last
        return None  # The native player can be absent during a cell change.

    rows = ctx.wait_for(label, read, timeout, explain=lambda: last)
    log(f"{label} {rows}")
    return rows


def counting(host, guest):
    return (host["native_dead"] is False and guest["native_dead"] and guest["stage"] == "counting"
            and 0 < guest["seconds"] <= 10)


def standing(host, guest):
    return all(row["native_dead"] is False and row["bleedout"] is False and not row["watching"]
               and row["stage"] == "hidden" and row.get("process_level") == 0
               and row.get("vertical_input") is False and row.get("health", 0) > 0 for row in (host, guest))


def run(ctx):
    """A dead host loads through the Journal. An ordinary reload restores death and follows a door before revival."""
    host, guest = party_save.empty_folders(ctx)
    entered = arrival.run(ctx)
    world = native_save.wait_world(ctx)
    party_save.ready(ctx)
    saved = party_save.confirm(ctx, {who: {key: entered[who][key] for key in ("gold", "level")}
                                     for who in native_save.PLAYERS})
    party_save.check_folder(ctx, host, {})
    party_save.check_folder(ctx, guest, {})
    # The inn guest learned this spell on arrival. Compare actual hands, not selected spells.
    ctx.console_on("guest", f"player.equipspell {FIREBOLT:X} right")
    ctx.console_on("guest", "player.cast FB99A player left")
    ready = observe(ctx, "The guest has a readied right hand and the timed blessing",
                    lambda _, g: g.get("abilities") and g["hands"][1] == FIREBOLT and 0xFB99A in g["active"])
    equipped = ready["guest"]["hands"]
    abilities = sorted(ready["guest"]["abilities"])
    ctx.console_on("guest", "player.kill")
    observe(ctx, "The guest falls and the host starts the countdown", counting)
    native_save.expect_counts(ctx, {"guest": {"alive": False}}, archive=True)

    with ExitStack() as files:
        checkpoint = ctx.journal_new_save("")
        owned = party_save.own(ctx, files, host, checkpoint, "Save", {})
        observe(ctx, "The host saved during the guest's death", counting, 2)
        ctx.console_on("host", "player.kill")

        def wiped(first, second):
            return all(row["native_dead"] and row["stage"] == "wiped" for row in (first, second))

        observe(ctx, "Both players see the wipe", wiped)
        until = monotonic() + 12

        def held(first, second):
            if not wiped(first, second):
                raise ctx.failure(f"The wipe ended before the host chose a save {first} {second}")
            return monotonic() >= until

        observe(ctx, "No automatic reload while the party waits", held, 20)
        if native_save.wait_world(ctx) != world:
            raise ctx.failure("The world changed before the host chose a save")
        party_save.check_folder(ctx, host, owned)
        ctx.load_latest_from_menu("")
        world = native_save.wait_world(ctx, world)
        observe(ctx, "Loading from a wipe restores both players alive", standing)
        party_save.ready(ctx)
        party_save.confirm(ctx, saved)
        arrival.healthy(ctx)

        party_save.advance(ctx, saved, 3)
        party_save.check_folder(ctx, host, owned)
        ctx.load_latest_from_menu("")
        native_save.wait_world(ctx, world)
        before = observe(ctx, "An ordinary reload restores the fallen guest and its countdown", counting)
        inn = before["host"]["cell"]
        if not inn or before["guest"]["cell"] != inn:
            raise ctx.failure(f"Expected both players in the inn before the door {before}")
        ctx.player_command("host", {"cmd": "activate", "object": INN_DOOR_INSIDE})

        def outside(first, second):
            return first["cell"] and first["cell"] != inn and second["cell"] == first["cell"]

        observe(ctx, "The dead guest follows the host outside",
                lambda first, second: outside(first, second) and second["native_dead"], 45)

        def returned(first, second):
            return (outside(first, second) and standing(first, second)
                    and math.dist(first["position"], second["position"]) <= 32)

        observe(ctx, "The guest stands with the host and leaves the death camera", returned, 30)
        observe(ctx, "Hands and active abilities return without the timed blessing",
                lambda _, g: g.get("hands") == equipped and 0xFB99A not in g["active"]
                and sorted(g["abilities"]) == abilities)
        party_save.ready(ctx)
        party_save.confirm(ctx, saved)
        arrival.healthy(ctx)
        if auto := next(host.glob("Autosave*.ess"), None):
            owned = party_save.own(ctx, files, host, auto, "Autosave", owned)
        party_save.check_folder(ctx, host, owned)
        party_save.check_folder(ctx, guest, {})
