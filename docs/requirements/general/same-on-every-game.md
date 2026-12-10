# The same on every game

One of the general rules: it holds for every feature and is written once, here.

## Requirements

- **R1. What there is, and how it is, is the same on every game.** Whatever changed it (a player, an NPC, a script,
  the console), and as soon as it changes. Each feature's file lists what this covers for it, under "The same on
  every game".
- **R2. The world is the host's.** Everything a save would keep is as the host's game has it, and nothing of a world
  a guest came from.
- **R3. Where Skyrim rolls, one roll stands.** Who a leveled NPC is, what a chest holds, which animation is picked:
  the host's roll for the world and its NPCs, a player's own game's for that player's character.

Checked by: each feature's own tests, named in its file beside its list.
