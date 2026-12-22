"""The party's list on the HUD: each game's row for the other player."""
from contextlib import ExitStack, contextmanager

from ..common import INSTANCE
from .session import _party_row
from ..checks import Missing, session
from ..checks.inventory import equals
from ..checks.session import differences, field
from ..errors import Inconclusive, cleanup
from ..evidence import check, until

# The game where each player lives, and the one whose list shows it.
VIEWER = dict(host="client", guest="")


class PartyList:
    """A settled party's list fades after eight seconds. Only a change of health brings it back, not a level."""

    def __init__(self, ctx):
        self.ctx = ctx
        self.copies = {}
        self.levels = {player: ctx.game_state(game).get("level") for player, game in INSTANCE.items()}
        if any(type(level) is not int for level in self.levels.values()):
            raise Inconclusive(f"unreadable starting levels {self.levels}")

    @contextmanager
    def hurt(self, *players):
        """Each player loses a fifth of its health for the block. The drop and the healing both show the list."""
        ctx = self.ctx
        with ExitStack() as repairs:
            for player in players:
                game, viewer = INSTANCE[player], VIEWER[player]
                try:
                    before = session.roster_health(ctx.game_state(viewer).get("players"))
                    health = field({"health": ctx.player_health(game)}, "health", int, float)
                except Missing as error:
                    raise Inconclusive(f"[{player}] cannot stage party activity: {error}") from error
                amount = int(health / 5)
                if amount < 1 or before <= 0:
                    raise Inconclusive(f"[{player}] insufficient health to stage party activity")
                ctx.console_on(game, f"player.damageav health {amount}")
                repairs.callback(self._heal, game, amount)
                until(ctx, f"[{viewer or 'host'}] the {player}'s health drops in the roster",
                      lambda: dict(before=before, players=ctx.game_state(viewer).get("players")),
                      session.damage_problems, 5, setup=True)
            yield

    def _heal(self, game, amount):
        with cleanup(self.ctx):
            self.ctx.console_on(game, f"player.restoreav health {amount}")

    def reload_mod(self):
        """Swap the rebuilt mod into both running games. They reconnect, which shows the list again."""
        self.ctx.reload_games()

    def levels_up(self, player):
        ctx, game = self.ctx, INSTANCE[player]
        self.copies[player] = ctx.player_copy(VIEWER[player])
        if not self.copies[player]:
            raise Inconclusive(f"[{player}] the other game shows no copy of it to level up")
        self.levels[player] += 1
        ctx.console_on(game, "player.advlevel")
        until(ctx, f"[{player}] the player is level {self.levels[player]}", lambda: ctx.game_state(game).get("level"),
              lambda now: equals(now, self.levels[player], "level"), 5)

    def dies(self, player):
        self.ctx.console_on(INSTANCE[player], "player.kill")

    def expect_everyone_listed(self, when):
        """One row for the other player: its name, its health's face and the host's badge."""
        self.ctx.party_panel_lists_the_other(when)

    def expect_level_listed(self, player):
        self.ctx.party_panel_shows_level(VIEWER[player], self.levels[player], "now")

    def expect_copy_levels_up(self, player):
        """The character already standing there levels up. The viewer's game does not replace it."""
        ctx, viewer, copy = self.ctx, VIEWER[player], self.copies[player]

        def existing_copy():
            current = ctx.player_copy(viewer)
            if current != copy:
                check(ctx, "the level change replaced the player's copy", {"copy": current or 0},
                      lambda row: differences(row, {"copy": copy}))
            return dict(level=(ctx.actor_state(viewer, copy).get("identity") or {}).get("level"))

        until(ctx, f"[{viewer or 'host'}] the {player}'s character is level {self.levels[player]}", existing_copy,
              lambda row: differences(row, {"level": self.levels[player]}), 5)

    def expect_listed_dead(self, player):
        self._expect_row(player, True, 10)

    def expect_listed_alive(self, player):
        """It respawns beside the party after ten quiet seconds."""
        self._expect_row(player, False, 45)

    def _expect_row(self, player, dead, seconds):
        viewer = VIEWER[player]
        until(self.ctx, f"[{viewer or 'host'}] the list shows the {player} {'dead' if dead else 'alive'}",
              lambda: _party_row(self.ctx, viewer), lambda row: session.life_problems(row, player == "host", dead), seconds)
