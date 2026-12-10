# Stealth

Sneaking and being detected, with several players.

## The same on every game

What the general rules cover here ([the same on every game](../general/same-on-every-game.md),
[arriving later](../general/arriving-later.md), [once](../general/once.md)):

- **Which NPCs have detected which player.**

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. Each player is hidden or seen on its own.** An NPC detects each player by that player's own sneaking, noise,
  light and invisibility. One player seen leaves another hidden: an NPC knows only of the players it has detected.
- **R2. A player's stealth eye shows what the NPCs make of that player alone,** in a fight and out of one.

Checked by: R1 `GameTests "[stealth]"`, `UnitTests "[DetectionRules]"`, on the duo `guest-bump-heard-on-host`,
`guest-hidden-theft-host-seen`, `guest-guard-arrest-resist` (the guard fights the player it sees); R2
`HostAuthorityTests "[Eye]"`, on the duo `guest-eye-is-hosts`, `other-player-looking-leaves-eye-hidden`. Nothing
checks a player's light, invisibility or muffle, an NPC searching for one player with another in view, or a sneak
attack.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. From `docs/re/systems/crime.md` and `stealth.md` unless another file is named.

- **E1. A witness knows only what it was lately asked.** `Actor::RequestDetectionLevel` 37764 answers unseen from a
  state older than 2 s and queues a new pass (42702, 42712). Each NPC asks about its game's own player on every
  update, at any distance (39632), and about no other actor. *Read 2026-11-04 and 2026-11-08 (IDA, 1.7.104).
  Measured 2026-11-04: one witness's state of the host's player 0.5 s old and of the guest's character 4.7 s; a
  guest's seen theft was charged in 0 of 5 runs with nobody asking and in 2 of 2 asked just before.*
- **E2. The stealth eye is read from its own game's NPCs and fights.** `UpdateStealthMeter` 40593 shows, out of
  combat, the highest level any high-process actor holds of the game's player (41408, skipping actors flagged off
  the meter, teammates and its own summons); in combat 100 minus the lowest stealth points over that game's combat
  groups (46877; with none, hidden). *Read 2026-11-08 and 2026-11-21 (IDA, 1.7.104). Measured 2026-11-21: in a
  fight, a game with no combat group showed its player hidden while the game running the fight had it detected.*
- **E3. An NPC senses its game's own player by rules no other actor gets.** Detection is sound plus sight minus
  sneak (37774, 26365). Sight casts three rays at the player or at a combat target and one, to the head, at anyone
  else (37768); in a fight a non-target that is not the player is sensed at 0.75 of the range. The loud noise of
  walking into a character is given only to the player, by its own game (37711, for 5 s). *Read 2026-11-21 (IDA,
  1.7.104). Measured the same day: an NPC heard the host's player (noise 100, level 210 to 228) and not the guest's
  character beside it (noise 0, level 16 to 19).*

## Open questions

- **A sneak attack in the party's fight.** An NPC fighting one player has not detected another: does that player's
  blow get the full multiplier?
