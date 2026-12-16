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

TRIES = 2  # Swings per kill move. A row's swing picks one of its kill moves at random.


@contextmanager
def every_kill_move(ctx):
    """The game's own table of kill moves by victim, weapon and side. Each victim is one hit from death."""
    try:
        yield KillMoves(ctx)
    finally:
        with cleanup(ctx):
            ctx.unstage()


class KillMoves:
    def __init__(self, ctx):
        self.ctx = ctx
        self.attackers = [name.strip() for name in os.getenv("KILL_MOVES_ATTACKERS", "guest,host").split(",")]
        victims = {name.strip() for name in os.getenv("KILL_MOVES_VICTIMS", "").split(",") if name.strip()}
        # The swing verb equips one hand. As in kill_move_table, exclude dual swords.
        rows = [row for row in KILL_MOVE_TABLE if row["weapon"] in KILL_MOVE_WEAPONS]
        if unknown := set(self.attackers) - INSTANCE.keys():
            raise Inconclusive(f"unknown kill move attackers: {sorted(unknown)}")
        if unknown := victims - {row["victim"] for row in rows}:
            raise Inconclusive(f"unknown kill move victims: {sorted(unknown)}")
        self.rows = [row for row in rows if not victims or row["victim"] in victims]
        sample(ctx, "kill move selection", dict(attackers=self.attackers, victims=sorted(victims), rows=len(self.rows)))
        self.table = dict(rows=[], swings=[])

    def play_all(self, attacker):
        """Swing at each row's victim until all its kill moves have played. The longest rows also cover others."""
        played = set()
        for row in sorted(self.rows, key=lambda row: -len(row["events"])):
            events = set(row["events"])
            swings, swing = 0, {}
            paired = bool(events & played)
            while not events <= played and swings < TRIES * len(events):
                swings += 1
                swing = self._swing(attacker, row)
                if swing["action"]:
                    paired = True
                    played.add(swing["action"])
                elif swing["problems"] or swing.get("gap") or (swings >= len(events) and not events & played):
                    break
            self.table["rows"].append(dict(attacker=attacker, row=describe(row), events=row["events"],
                                           swings=swings, paired=paired, gap=bool(swing.get("gap"))))

    def _swing(self, attacker, row):
        """One kill move, with both games' clocks recorded from before the swing until the attacker walks on."""
        ctx = self.ctx
        swing = dict(attacker=attacker, row=describe(row), action=None, problems=[], slowest={})
        clocks = AnimTrace(ctx, "kill-move-clocks", {game: {0x14: "player"} for game in INSTANCE.values()}, video=False)
        try:
            with clocks:
                report = ctx.kill_move_on(attacker=INSTANCE[attacker], base=row["base"], behind=row["behind"],
                                          weapon=KILL_MOVE_WEAPONS[row["weapon"]], perks=row["perks"])
            swing.update(action=report["action"], problems=report["problems"], apart=report.get("apart"),
                         predicted=report.get("check"))
            swing["slowest"] = {who: slowest(clocks.entries, game) for who, game in INSTANCE.items()}
        except GameCrash:
            raise
        except Inconclusive as error:
            swing["gap"] = str(error)
        except TestFailure as error:
            swing["problems"] = [str(error)]
        if not swing["action"]:
            with cleanup(ctx):
                ctx.unstage()
        sample(ctx, f"[{attacker}] kill move on {swing['row']}", swing, swing["problems"], gap=swing.get("gap"))
        self.table["swings"].append(swing)
        return swing

    def expect(self, *rules):
        """One verdict over both players' tables, naming everything that was wrong."""
        check(self.ctx, "every kill move", self.table, lambda table: compare_each(rules, lambda rule: rule(table)))


def describe(row):
    return (f"{row['victim']}, {row['weapon']}" + (" from behind" if row["behind"] else "")
            + (" with perks" if row["perks"] else ""))
