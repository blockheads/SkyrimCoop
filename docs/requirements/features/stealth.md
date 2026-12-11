# Stealth

Sneaking and being detected, with several players.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Which NPCs have detected which player.**
- **Each player is detected, or not, on its own** ([each player's own](../party/each-players-own.md) R10); R1 here
  says by what.
- **Players do not detect each other** ([between players](../party/between-players.md) R7).

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. An NPC detects each player by that player's own sneaking, noise, light and invisibility.** One player seen
  leaves another hidden: an NPC knows only of the players it has detected.
- **R2. A player's stealth eye shows what the NPCs make of that player alone,** in a fight and out of one.
- **R3. A sneak attack is judged for the player who strikes.** A player an NPC has not detected gets Skyrim's full
  sneak attack multiplier on its blow, also while that NPC is fighting another player. **New.**

Checked by: R1 `GameTests "[stealth]"`, `UnitTests "[DetectionRules]"`, on the duo `guest-bump-heard-on-host`,
`guest-hidden-theft-host-seen`, `guest-guard-arrest-resist` (the guard fights the player it sees); R2
`HostAuthorityTests "[Eye]"`, on the duo `guest-eye-is-hosts`, `other-player-looking-leaves-eye-hidden`. Nothing
checks a player's light, invisibility or muffle, an NPC searching for one player with another in view, or a sneak
attack (R3: today nothing judges it for the striker, and on a guest's game every NPC reads its player as unseen).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. From `docs/re/systems/crime.md` and `stealth.md` unless another file is named.

- **E1. A witness knows only what it was lately asked.** `Actor::RequestDetectionLevel` 37764 answers unseen from a
  state older than 2 s and queues a new pass (42702, 42712). Each NPC asks about its game's own player on every
  update, at any distance (39632), and about no other actor. *Read 2026-11-04 and 2026-11-08 (IDA, 1.7.104).
  Measured 2026-11-04: one witness's state of the host's player 0.5 s old and of the guest's character 4.7 s; a
  guest's seen theft was charged in 0 of 5 runs with nobody asking and in 2 of 2 asked just before.*
  A queued pass stays queued until a state is installed: `DoDetectionJob` 42742 computes each queued knowledge's
  state and `ActorKnowledge__SetDetectionState` 42704 installs it and clears the queued stamp (`+0x44`). While it
  is set, 42712 queues no other and 42702 answers the state as it is, whatever its age. *Read (IDA, 1.7.104,
  2026-11-08, `stealth.md`, "How a knowledge gets a state"). Measured the same day on the duo: a knowledge whose
  pass was never installed read queued, with no state.*
- **E2. The stealth eye is read from its own game's NPCs and fights.** `UpdateStealthMeter` 40593 shows, out of
  combat, the highest level any high-process actor holds of the game's player (41408, skipping actors flagged off
  the meter, teammates and its own summons); in combat 100 minus the lowest stealth points over that game's combat
  groups (46877; with none, hidden). *Read 2026-11-08 and 2026-11-21 (IDA, 1.7.104). Measured 2026-11-21: in a
  fight, a game with no combat group showed its player hidden while the game running the fight had it detected.*
  `41408` walks `ProcessLists::highActorHandleArray` via `Actor::GetFreshDetectionStateOf` 37758 (priority 3), applies
  its off-meter, teammate, and own-summon exclusions only when the target is `g_thePlayer` (`0x1407863FE`), and
  returns both a 32-bit signed level (tested as 32-bit by `40593` at `0x1407569BC`) and the count of actors seeing the
  target (`DetectionState::Seen`), which `40593` uses to award sneak XP while above 0; assault alarms (39269),
  lockpicking (51981), activator trespass, and stolen-item owner checks (41382) also read `41408`. *Read (IDA,
  1.7.104, 2026-11-21, `stealth.md`, "The eye is the host's").*
- **E3. An NPC senses its game's own player by rules no other actor gets.** Detection is sound plus sight minus
  sneak (37774, 26365). Sight casts three rays at the player or at a combat target and one, to the head, at anyone
  else (37768); in a fight a non-target that is not the player is sensed at 0.75 of the range. The loud noise of
  walking into a character is given only to the player, by its own game (37711, for 5 s). *Read 2026-11-21 (IDA,
  1.7.104). Measured the same day: an NPC heard the host's player (noise 100, level 210 to 228) and not the guest's
  character beside it (noise 0, level 16 to 19).*
