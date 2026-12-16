"""The guest's conjured familiar, and a save and load while it is out."""
from contextlib import contextmanager

from .visits import kept_character
from ..checks import join, magic
from ..checks.session import field
from ..errors import cleanup
from ..evidence import check, observing, until

CONJURE_FAMILIAR = 0x640B6
SPECTRAL = 0x3B6CB  # the familiar's shader


@contextmanager
def conjured_familiar(ctx):
    """The guest learns the spell for the visit. Its effect, the spell and the added lockpick go at the end."""
    had_spell = ctx.has_spell("client", 0x14, CONJURE_FAMILIAR)
    summon = Familiar(ctx)
    try:
        ctx.name_players()
        ctx.give_spell("client", CONJURE_FAMILIAR)
        yield summon
    finally:
        if summon.added_lockpick:
            with cleanup(ctx):
                ctx.console_on("client", "player.removeitem a 1")
        with cleanup(ctx):
            ctx.console_on("client", f"player.dispel {CONJURE_FAMILIAR:X}")
        with cleanup(ctx):
            if copy := ctx.player_copy(""):
                ctx.console_on("", f"{copy:X}.dispel {CONJURE_FAMILIAR:X}")
        if not had_spell:
            with cleanup(ctx):
                ctx.console_on("client", f"player.removespell {CONJURE_FAMILIAR:X}")
        with cleanup(ctx):
            ctx.unstage()


class Familiar:
    def __init__(self, ctx):
        self.ctx = ctx
        self.added_lockpick = False

    def guest_casts(self):
        self.ctx.cast_spell("client", None, CONJURE_FAMILIAR)
        self.ctx.find("Familiar", "familiar")

    def expect_same_on_both_games(self):
        ctx = self.ctx
        ctx.expect("familiar", "agree")
        for who in ("host", "guest"):
            actor = ctx.resolve("familiar", who)
            check(ctx, f"[{who}] the familiar shows its spectral shader", ctx.actor_snapshot(who, actor).get("visuals"),
                  lambda seen: magic.visuals(seen, [SPECTRAL]))

    def expect_guest_commands_it(self):
        self.ctx.expect_commanded("familiar", "guest_player")

    def expect_only_host_runs_it(self):
        self.ctx.expect("familiar", "guest_npcs", seconds=5)

    def host_saves_and_loads(self):
        """The save holds a guest record from after the cast, and the effect still runs when it is written."""
        ctx = self.ctx
        until(ctx, "[guest] Conjure Familiar is active before saving", lambda: ctx.effect_spells("client"),
              lambda spells: join.summoning(spells, CONJURE_FAMILIAR), 10, setup=True)
        self._mark_guest_record()
        check(ctx, "[guest] still summoning at save", ctx.effect_spells("client"),
              lambda spells: join.summoning(spells, CONJURE_FAMILIAR), setup=True)
        ctx.host_loads_party(False)

    def _mark_guest_record(self):
        ctx = self.ctx
        with observing("guest record before adding a lockpick"):
            record = ctx.player_record("client")
            key = field(record, "key", str)
            items = field(record, "items", dict)
            lockpicks = field(items, "0:A", int) + 1 if "0:A" in items else 1
        ctx.console_on("client", "player.additem a 1")
        self.added_lockpick = True
        until(ctx, "[host] keeps a post-cast guest record", lambda: kept_character(ctx, key),
              lambda row: join.lockpick_problems(row, lockpicks), 15, setup=True)

    def expect_ended(self):
        """Neither the summon effect nor a casting hand outlives the load."""
        ctx = self.ctx

        def caster():
            snap = ctx.player_snapshot("client")
            return dict(casting=(snap.get("state") or {}).get("casting"),
                        spells=[field(effect, "spell", int) for effect in field(snap, "effects", list)])

        row = until(ctx, "[guest] readable player snapshot after reload", caster, join.caster_readable, 10)
        check(ctx, "[guest] no stuck caster or summon after reload", row,
              lambda r: join.summon_problems(r, CONJURE_FAMILIAR))
