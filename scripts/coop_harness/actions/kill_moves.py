"""Every kill move a normal swing can pick (docs/re/systems/kill-moves.md), swung by either player."""
import os

from ..checks import Missing, compare_each
from ..checks.kill_moves import FROZEN, clocks_apart, longest_frame, slowest
from ..common import INSTANCE, KILL_MOVES_VICTIMS
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, sample
from ..objects import AnimTrace
from .combat import KILL_MOVE_TABLE, KILL_MOVE_WEAPONS

TRIES = 12  # Swings per kill move. A row's swing picks one of its kill moves at random.
LOST = 6  # Swings in a row that told nothing end the table.
# At 3 health a draugr or a giant kneels (life state 8) and slides off, a hagraven or a spriggan heals
# (docs/re/systems/kill-moves.md, "What a wound does to the victim").
HEALTHY = ("draugr", "giant", "hagraven", "spriggan")


class KillMoves:
    """The game's own table of kill moves by victim, weapon and side, for one player. Each victim is one blow from
    death."""

    def __init__(self, ctx, attacker):
        self.ctx, self.attacker = ctx, attacker
        victims = {name.strip() for name in os.getenv(KILL_MOVES_VICTIMS, "").split(",") if name.strip()}
        # The swing verb equips one hand. Exclude dual swords.
        rows = [row for row in KILL_MOVE_TABLE if row["weapon"] in KILL_MOVE_WEAPONS]
        if unknown := victims - {row["victim"] for row in rows}:
            raise Inconclusive(f"unknown kill move victims: {sorted(unknown)}")
        self.rows = [row for row in rows if not victims or row["victim"] in victims]
        sample(ctx, "kill move selection", dict(attacker=attacker, victims=sorted(victims), rows=len(self.rows)))
        self.table = dict(rows=[], swings=[], halted=None)
        self.lost = []  # why each of the last swings in a row told nothing

    def play_all(self):
        """Swing at each row's victim until all its kill moves have played. The longest rows also cover others. Those
        with perks come last: half of their swings pick a decapitation."""
        played = set()
        for row in sorted(self.rows, key=lambda row: (bool(row["perks"]), -len(row["events"]))):
            events = set(row["events"])
            swings = 0
            paired = bool(events & played)
            while not events <= played and swings < TRIES * len(events) and self._players_ready():
                swing = self._swing(row)
                if swing["gap"]:
                    continue
                swings += 1
                self.table["swings"].append(swing)
                if swing["action"]:
                    paired = True
                    played.add(swing["action"])
                elif swing["problems"]:
                    break  # A swing with no kill move is a miss of the game's pick: the next one may pair.
            self.table["rows"].append(dict(row=describe(row), events=row["events"], swings=swings, paired=paired))
        self._players_ready(heal=False)

    def _players_ready(self, heal=True):
        """Both players are healed before a swing. A dead one is a failure and ends the table: nothing revives it."""
        if self.table["halted"]:
            return False
        # The screen comes a moment after the death, the body's own state with it.
        states = {who: dict(down=self.ctx.death_state(game).get("down"),
                            dead=(self.ctx.player_snapshot(game).get("state") or {}).get("dead"))
                  for who, game in INSTANCE.items()}
        dead = [who for who, state in states.items() if True in state.values()]
        if dead:
            self.table["halted"] = " and ".join(f"the {who} died" for who in dead)
        elif any(type(value) is not bool for state in states.values() for value in state.values()):
            self.table["halted"] = f"unreadable death state {states}"
        elif len(self.lost) == LOST:
            self.table["halted"] = f"{LOST} swings in a row told nothing, the last: {self.lost[-1]}"
        if self.table["halted"]:
            sample(self.ctx, f"[{self.attacker}] the table ends", dict(states=states, halted=self.table["halted"]))
            self.table["died"] = bool(dead)
            return False
        if heal:
            for game in INSTANCE.values():
                self.ctx.console_on(game, "player.restoreav health 10000")
        return True

    def _swing(self, row):
        """One kill move, with both games' clocks recorded from before the swing until the attacker walks on. Its `gap`
        says why it told nothing (not staged, not measured, wrong while a game stood still): it is swung again."""
        ctx = self.ctx
        swing = dict(row=describe(row), action=None, problems=[], gap=None)
        clocks = AnimTrace(ctx, "kill-move-clocks", {game: {0x14: "player"} for game in INSTANCE.values()})
        try:
            with clocks:
                swing.update(ctx.kill_move_on(attacker=INSTANCE[self.attacker], base=row["base"], behind=row["behind"],
                                              weapon=KILL_MOVE_WEAPONS[row["weapon"]], perks=row["perks"],
                                              healthy=row["victim"] in HEALTHY))
            if swing["action"]:
                swing["slowest"] = {who: slowest(clocks.entries, game) for who, game in INSTANCE.items()}
                swing["problems"].extend(clocks_apart(**swing["slowest"]))
        except GameCrash:
            raise
        except (Missing, Inconclusive) as error:
            swing["gap"] = str(error)
        except TestFailure as error:
            swing["problems"] = [str(error)]
        if swing["problems"] and (frozen := longest_frame(clocks.entries)) > FROZEN:
            swing["gap"] = f"a game stood still for {frozen:.1f} s"
        if swing["gap"] or not swing["action"]:
            with cleanup(ctx):
                ctx.unstage()
        sample(ctx, f"[{self.attacker}] kill move on {swing['row']}", swing, swing["problems"], gap=swing["gap"])
        self.lost = [*self.lost, swing["gap"]] if swing["gap"] else []
        return swing

    def expect(self, *rules):
        """One verdict over the whole table, naming everything that was wrong."""
        check(self.ctx, f"every kill move of the {self.attacker}", self.table, lambda table: compare_each(rules, lambda rule: rule(table)))


def describe(row):
    return (f"{row['victim']}, {row['weapon']}" + (" from behind" if row["behind"] else "")
            + (" with perks" if row["perks"] else ""))
