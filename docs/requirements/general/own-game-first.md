# A player's own game first

One of the general rules: it holds for every feature and is written once, here.

## Requirements

- **R1. What a player does answers at once on that player's game, as in single player.** A swing, a push, a grab, a
  cast: it moves as far, as fast and as long as with nobody else playing. Nothing jumps, shakes, is put back or
  moves untouched.
- **R2. In doubt, the player is trusted.** An attacking player's hit lands as that player saw it; a defending
  player's block or dodge counts.

Checked by: on the duo only (a baseline: the fast tests have no Havok), physics' `*-like-vanilla` trials,
`guest-bucket-trick`, `guest-holds-into-npc`, and `GameTests "[woken-still]"`; for hits `UnitTests "[HitRules]"`,
`GameTests "[combat]"`. Nothing checks that a block lowers a hit from another game.
