# Spectating

What a dead player does until it is back.

## The same on every game

What the general rules cover here ([the same on every game](../general/same-on-every-game.md),
[arriving later](../general/arriving-later.md), [once](../general/once.md)):

- **Nothing of its own:** whom a dead player watches is that player's alone.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A dead player watches a living one,** from outside, and can switch among the living players.
- **R2. It acts on nothing.** Nothing it presses moves its character or changes the world.
- **R3. It goes where the party goes,** and stays dead on the way.

Checked by: `GameTests "[death]"`, `"[travel][death]"`, on the duo `death-spectate-host`, `death-spectate-guest`,
`spectator-watches-kill-move`.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. A dead player can open the Journal and load, and cannot save.** `MenuOpenHandler::ProcessButton` 52249
  closes the Tween menu, Wait, the Map and the inventory, magic and skills keys to a dying or dead player, not the
  Journal; `CanSaveGame` 35734 is false for one. *Read (IDA, 1.7.104, 2026-11-16 and 2026-12-04, `save-game.md`).
  Measured 2026-12-04: a dead host's quicksave wrote no save, 5 of 5.*
