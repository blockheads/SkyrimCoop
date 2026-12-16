# Spectating

What a dead player does until it is back.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Whom a dead player watches is that player's alone:** its own screen
  ([each player's own](../party/each-players-own.md) R8). Nothing of it is the same on every game.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A dead player watches a living one,** from outside: first any of them
  ([which player](../party/which-player.md) R2), and it can switch among the living players. While the story holds
  every player's screen ([the party's](../party/the-partys.md) R10) a dead player sees what the story shows, and
  watches again when that ends.
- **R2. It acts on nothing.** Nothing it presses moves its character or changes the world. Its menus are as
  Skyrim leaves them to a dead player: only the Journal opens (E1). It can still read the chat and type to the
  party ([tools](tools.md) R1).
- **R3. It goes where the party goes,** and stays dead on the way.
- **R4. It is told where it stands,** on its own screen: that it has fallen, that the party is still fighting, how
  long until it is back, and, when the party is wiped, that the host picks a save ([respawn](respawn.md) R1, R3).

Checked by: `GameTests "[death]"`, `"[travel][death]"`, on the duo `death-spectate-host`, `death-spectate-guest`,
`spectator-watches-kill-move`; the story taking a dead player's screen `GameTests "[death][cutscene]"`. Nothing
checks the watching coming back when the story ends (R1).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. A dead player can open the Journal and load, and cannot save.** `MenuOpenHandler::ProcessButton` 52249
  closes the Tween menu, Wait, the Map and the inventory, magic and skills keys to a dying or dead player, not the
  Journal; `CanSaveGame` 35734 is false for one. *Read (IDA, 1.7.104, 2026-11-16 and 2026-12-04, `save-game.md`).
  Measured 2026-12-04: a dead host's quicksave wrote no save, 5 of 5.*
