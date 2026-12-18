"""A player from its death until it stands beside the other one again."""
from contextlib import contextmanager
from time import monotonic

from . import combat as play
from .inventory import count_now, guest_record
from .magic import reading, status
from ..checks import combat, death
from ..common import CAMERA_STATES, CHARACTER_LAYER, IRON_SWORD, ON_GROUND
from ..errors import Inconclusive, cleanup
from ..evidence import check, until
from ..objects import RagdollTrace

OTHER = {"host": "guest", "guest": "host"}
RIGHT_ARROW = 0xCD  # steps through the living players, as a click does
THIRD_PERSON = CAMERA_STATES.index("third person")


@contextmanager
def falling_player(ctx, who):
    """A healthy player about to die. Its health is restored at the end."""
    ctx.console_on(who, "player.restoreav health 10000")
    try:
        yield FallenPlayer(ctx, who)
    finally:
        with cleanup(ctx):
            ctx.console_on(who, "player.restoreav health 10000")


class FallenPlayer:
    def __init__(self, ctx, who):
        self.ctx, self.who, self.other = ctx, who, OTHER[who]

    def draws_sword(self):
        self.ctx.give_sword(self.who)
        self.ctx.draw(self.who)
        self.belongings = dict(play.possessions(self.ctx.player_snapshot(self.who)), swords=self._settled_swords())

    def is_killed(self):
        self.ctx.console_on(self.who, "player.kill")
        self.expect_dead()

    def expect_dead(self, *, seconds=10):
        self.fell, self.world = monotonic(), None
        row = until(self.ctx, f"[{self.who}] lies dead on both games", self._state, death.fallen, seconds)
        self.fell, self.world = row["at"], row["world"]
        if type(self.world) is not int or not self.world:
            raise Inconclusive(f"[{self.who}] no shared world at its death")

    def expect_sword_kept(self):
        """Nothing falls, and nobody else can pick it up."""
        check(self.ctx, f"[{self.who}] keeps its sword", self._swords(),
              lambda row: death.retained(row, self.belongings["swords"]))

    def expect_same_body(self):
        """The other game's body lies as the fallen player's, bone by bone."""
        copy = play.player_copy(self.ctx, self.other)
        bodies = {self.who: {0x14: "the player"}, self.other: {copy: "its copy"}}
        with RagdollTrace(self.ctx, f"fallen-{self.who}", bodies) as trace:
            self.ctx.ragdoll_lies_as_owner(self.who, 0x14, self.other, copy, trace)

    # Watching the other player

    def expect_watching(self):
        until(self.ctx, f"[{self.who}] watches the {self.other} from outside", self.view, self.view_problems, 10)

    def view(self):
        seat = status(self.ctx, self.other).get("player_id")
        return dict(player=seat, copy=play.player_copy(self.ctx, self.who),
                    spectating=self.ctx.death_state(self.who).get("spectating"),
                    camera=reading(self.ctx, self.who, "camera"))

    def view_problems(self, view, scene=()):
        return death.watching(view, CHARACTER_LAYER, THIRD_PERSON, scene)

    def presses_view_and_cycle_keys(self):
        self.ctx.player_command(self.who, {"cmd": "first_person"})
        self.ctx.tap_key(self.who, RIGHT_ARROW)
        for down in (True, False):
            self.ctx.player_command(self.who, {"cmd": "mouse", "button": 0, "down": down})

    # Waiting and returning

    def expect_countdown_shown(self):
        until(self.ctx, f"[{self.who}] is told how long until it returns",
              lambda: self.ctx.death_state(self.who).get("status"), death.countdown, 5)

    def expect_no_reload(self):
        """Skyrim alone would load a save five seconds after its player dies."""
        until(self.ctx, f"[{self.who}] is still dead after six seconds", self._undisturbed, death.held, 8)

    def expect_back(self):
        """The same world brings it back, and no sooner than ten seconds after its death."""
        until(self.ctx, f"[{self.who}] comes back", self._undisturbed,
              lambda row: combat.expected(row["down"], False, "down"), 30)

    def expect_in_control(self):
        ctx = self.ctx
        until(ctx, f"[{self.who}] stands alive with its controls back", lambda: play.recovered_player(ctx, self.who),
              lambda row: death.controls(row, ON_GROUND), 8)
        check(ctx, f"[{self.who}] is back beside the {self.other}",
              dict(player=ctx.my_position(self.who), other=ctx.my_position(self.other),
                   spectating=ctx.death_state(self.who).get("spectating")), death.beside)
        play.camera(ctx, self.who, "its own view is clear")
        until(ctx, f"[{self.other}] shows it alive", self._copy_dead,
              lambda dead: combat.expected(dead, False, "copy dead"), 5)

    def expect_bodies_stand(self):
        """Three seconds later neither body is still lying, floating or sunk."""
        start = monotonic()
        until(self.ctx, "three seconds standing", lambda: monotonic() - start, lambda t: combat.elapsed(t, 3), 4)
        play.check_bodies(self.ctx, f"the {self.who} after its return",
                          {self.who: 0x14, self.other: play.player_copy(self.ctx, self.other)})

    def walks(self):
        play.walk(self.ctx, self.who, f"[{self.who}] walks again", 12)

    def swings_sword(self):
        self.ctx.draw(self.who)
        self.ctx.attack(self.who)
        self.ctx.sheathe(self.who)

    def expect_belongings_back(self):
        """Its hands, abilities, magicka and swords are what they were before the death."""
        ctx, before = self.ctx, self.belongings
        until(ctx, f"[{self.who}] holds what it held", lambda: play.possessions(ctx.player_snapshot(self.who)),
              lambda row: combat.expected(row["hands"], before["hands"], "hands")
              + combat.expected(row["effects"], before["effects"], "effects"), 5)
        until(ctx, f"[{self.other}] shows its magicka",
              lambda: (play.copy_snapshot(ctx, self.other).get("values") or {}).get("magicka"),
              lambda value: death.magicka(value, before["magicka"]), 5)
        self.expect_sword_kept()

    # Readings

    def _copy_dead(self):
        return (play.copy_snapshot(self.ctx, self.other).get("state") or {}).get("dead")

    def _state(self):
        at = monotonic()
        row = status(self.ctx, self.who)
        own = (row.get("world") or {}).get("20") or {}
        return dict(at=at, elapsed=at - self.fell, online=(row.get("line") or {}).get("online"),
                    world=(row.get("session") or {}).get("world"),
                    down=((row.get("game") or {}).get("death") or {}).get("down"),
                    dead=(own.get("state") or {}).get("dead"), copy_dead=self._copy_dead())

    def _undisturbed(self):
        # A reload or an early return is final even if the next reading looks right again.
        row = self._state()
        if broken := death.interrupted(row, self.world):
            check(self.ctx, f"[{self.who}] waits in the same world", row, lambda _: broken)
        return row

    def _swords(self):
        carried = {self.who: count_now(self.ctx, self.who, 0x14, IRON_SWORD)}
        if self.who == "guest":
            carried["host's record"] = guest_record(self.ctx, IRON_SWORD)
        return dict(loose={who: sorted(self.ctx.loose_swords(who)) for who in OTHER}, carried=carried)

    def _settled_swords(self):
        return until(self.ctx, f"[{self.who}] carries its sword", self._swords, death.sword_recorded, 5, setup=True)
