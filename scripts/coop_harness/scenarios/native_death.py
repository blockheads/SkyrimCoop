"""Load one dead guest checkpoint after a wipe and again during ordinary play."""
from contextlib import ExitStack
from time import monotonic

from . import arrival, native_save, party_save
from ..checks import Missing, death
from ..checks.combat import elapsed, expected
from ..common import FIREBOLT, INN_DOOR_INSIDE
from ..evidence import check, until

BLESSING = 0xFB99A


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
    equipment = bless_guest(ctx)
    ctx.console_on("guest", "player.kill")
    observe(ctx, "The guest falls and the host starts the countdown", death.counting)
    native_save.expect_counts(ctx, {"guest": {"alive": False}}, archive=True)

    with ExitStack() as files:
        checkpoint = ctx.journal_new_save("")
        owned = party_save.own(ctx, files, host, checkpoint, "Save", {})
        observe(ctx, "The host saved during the guest's death", death.counting, 2)
        ctx.console_on("host", "player.kill")
        observe(ctx, "Both players see the wipe", death.wiped)
        hold_wipe(ctx, world)

        party_save.check_folder(ctx, host, owned)
        ctx.load_latest_from_menu("")
        world = native_save.wait_world(ctx, world)
        observe(ctx, "Loading from a wipe restores both players alive", death.standing)
        confirm_party(ctx, saved)

        party_save.advance(ctx, saved, 3)
        party_save.check_folder(ctx, host, owned)
        ctx.load_latest_from_menu("")
        native_save.wait_world(ctx, world)
        follow_while_dead(ctx, equipment)
        confirm_party(ctx, saved)
        if auto := next(host.glob("Autosave*.ess"), None):
            owned = party_save.own(ctx, files, host, auto, "Autosave", owned)
        party_save.check_folder(ctx, host, owned)
        party_save.check_folder(ctx, guest, {})


def bless_guest(ctx):
    # The inn guest learned this spell on arrival. Compare actual hands, not selected spells.
    ctx.console_on("guest", f"player.equipspell {FIREBOLT:X} right")
    ctx.console_on("guest", f"player.cast {BLESSING:X} player left")
    ready = observe(ctx, "The guest has a readied right hand and the timed blessing",
                    lambda rows: death.prepared(rows, FIREBOLT, BLESSING), setup=True)["guest"]
    return ready["hands"], sorted(ready["abilities"])


def follow_while_dead(ctx, equipment):
    hands, abilities = equipment
    before = observe(ctx, "An ordinary reload restores the fallen guest and its countdown", death.counting)
    check(ctx, "both players in the inn before the door", before, death.together)
    inn = before["host"]["cell"]
    ctx.player_command("host", {"cmd": "activate", "object": INN_DOOR_INSIDE})
    observe(ctx, "The dead guest follows the host outside", lambda rows: death.outside(rows, inn), 45)
    observe(ctx, "The guest stands with the host and leaves the death camera",
            lambda rows: death.outside(rows, inn, revived=True), 30)
    observe(ctx, "Hands and active abilities return without the timed blessing",
            lambda rows: death.restored(rows, hands, abilities, BLESSING))


def confirm_party(ctx, saved):
    party_save.ready(ctx)
    party_save.confirm(ctx, saved)
    arrival.healthy(ctx)


def read_deaths(ctx):
    return {who: ctx.game(who).rpc({"cmd": "death_status"}) for who in native_save.PLAYERS}


def observe(ctx, label, problems, timeout=15, *, setup=False):
    def compare(rows):
        for who, row in rows.items():
            if not isinstance(row, dict) or row.get("ok") is not True:
                raise Missing(f"[{who}] no death_status")
        return problems(rows)

    return until(ctx, label, lambda: read_deaths(ctx), compare, timeout, setup=setup)


def counting(host, guest):
    return not death.counting(dict(host=host, guest=guest))


def standing(host, guest):
    return not death.standing(dict(host=host, guest=guest))


def hold_wipe(ctx, world):
    start = monotonic()

    def read():
        rows = read_deaths(ctx)
        # A revival is final even if another wipe is visible at the deadline.
        if differences := death.wiped(rows):
            check(ctx, "The wipe ended before the host chose a save", rows, lambda _: differences)
        return dict(rows=rows, elapsed=monotonic() - start)

    until(ctx, "No automatic reload while the party waits", read, lambda row: elapsed(row["elapsed"], 12), 20)
    check(ctx, "The world stays put until the host chooses a save", native_save.wait_world(ctx),
          lambda now: expected(now, world, "world"))
