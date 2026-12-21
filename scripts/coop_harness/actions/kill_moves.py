"""Every kill move a normal swing can pick (docs/re/systems/kill-moves.md), swung by either player."""
import os
from contextlib import contextmanager

from ..checks import compare_each
from ..checks.kill_moves import slowest
from ..common import INSTANCE
from ..errors import GameCrash, Inconclusive, TestFailure, cleanup
from ..evidence import check, sample
from ..objects import AnimTrace
from .combat import KILL_MOVE_TABLE, KILL_MOVE_WEAPONS

TRIES = 6  # Swings per kill move. A row's swing picks one of its kill moves at random.
# At 3 health a draugr or a giant kneels (life state 8) and slides off, a hagraven or a spriggan heals
# (docs/re/systems/kill-moves.md, "What a wound does to the victim").
HEALTHY = ("draugr", "giant", "hagraven", "spriggan")


@contextmanager
def every_kill_move(ctx, attacker):
    """The game's own table of kill moves by victim, weapon and side. Each victim is one blow from death."""
    try:
        yield KillMoves(ctx, attacker)
    finally:
        with cleanup(ctx):
            ctx.unstage()


class KillMoves:
    def __init__(self, ctx, attacker):
        self.ctx, self.attacker = ctx, attacker
        victims = {name.strip() for name in os.getenv("KILL_MOVES_VICTIMS", "").split(",") if name.strip()}
        # The swing verb equips one hand. As in kill_move_table, exclude dual swords.
        rows = [row for row in KILL_MOVE_TABLE if row["weapon"] in KILL_MOVE_WEAPONS]
        if unknown := victims - {row["victim"] for row in rows}:
            raise Inconclusive(f"unknown kill move victims: {sorted(unknown)}")
        self.rows = [row for row in rows if not victims or row["victim"] in victims]
        sample(ctx, "kill move selection", dict(attacker=attacker, victims=sorted(victims), rows=len(self.rows)))
        self.table = dict(rows=[], swings=[], halted=None)
        self.unstaged = 0  # swings in a row that could not be staged

    def play_all(self):
        """Swing at each row's victim until all its kill moves have played. The longest rows also cover others."""
        attacker, played = self.attacker, set()
        for row in sorted(self.rows, key=lambda row: -len(row["events"])):
            events = set(row["events"])
            swings, swing = 0, {}
            paired = bool(events & played)
            while not events <= played and swings < TRIES * len(events) and self._players_ready():
                swings += 1
                swing = self._swing(attacker, row)
                if swing["action"]:
                    paired = True
                    played.add(swing["action"])
                elif swing["problems"] or swing.get("gap"):
                    break  # A swing with no kill move is a miss of the game's pick: the next one may pair.
            self.table["rows"].append(dict(attacker=attacker, row=describe(row), events=row["events"],
                                           swings=swings, paired=paired,
                                           gap=bool(swing.get("gap") or self.table["halted"] and not events <= played)))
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
        elif self.unstaged == 2:
            self.table["halted"] = "two swings in a row could not be staged"
        if self.table["halted"]:
            sample(self.ctx, f"[{self.attacker}] the table ends", dict(states=states, halted=self.table["halted"]))
            self.table["died"] = bool(dead)
            return False
        if heal:
            for game in INSTANCE.values():
                self.ctx.console_on(game, "player.restoreav health 10000")
        return True

    def _swing(self, attacker, row):
        """One kill move, with both games' clocks recorded from before the swing until the attacker walks on."""
        ctx, staged = self.ctx, True
        swing = dict(attacker=attacker, row=describe(row), action=None, problems=[], slowest={})
        clocks = AnimTrace(ctx, "kill-move-clocks", {game: {0x14: "player"} for game in INSTANCE.values()}, video=False)
        try:
            with clocks:
                report = ctx.kill_move_on(attacker=INSTANCE[attacker], base=row["base"], behind=row["behind"],
                                          weapon=KILL_MOVE_WEAPONS[row["weapon"]], perks=row["perks"],
                                          healthy=row["victim"] in HEALTHY)
            swing.update(action=report["action"], problems=report["problems"], apart=report.get("apart"),
                         predicted=report.get("check"))
            swing["slowest"] = {who: slowest(clocks.entries, game) for who, game in INSTANCE.items()}
        except GameCrash:
            raise
        except Inconclusive as error:
            swing["gap"] = str(error)
            staged = getattr(error, "action", None) is not None
        except TestFailure as error:
            swing["problems"] = [str(error)]
        if not swing["action"]:
            with cleanup(ctx):
                ctx.unstage()
        sample(ctx, f"[{attacker}] kill move on {swing['row']}", swing, swing["problems"], gap=swing.get("gap"))
        self.table["swings"].append(swing)
        self.unstaged = 0 if staged else self.unstaged + 1
        return swing

    def expect(self, *rules):
        """One verdict over both players' tables, naming everything that was wrong."""
        check(self.ctx, "every kill move", self.table, lambda table: compare_each(rules, lambda rule: rule(table)))


def describe(row):
    return (f"{row['victim']}, {row['weapon']}" + (" from behind" if row["behind"] else "")
            + (" with perks" if row["perks"] else ""))
