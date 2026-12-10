# Who "the player" is

Part of the party model: who owns what when several players are the one Dragonborn.

## Requirements

Skyrim's quests and scripts speak of one player. With several:

- **R1. Any player's deed is the player's.** What Skyrim waits for its player to do counts whichever player does it:
  a kill, a lever pulled, a step into a trigger, an item taken, a place reached.
- **R2. To a script, "the player" is the player who set it off.** What it then takes from, gives to, casts at or
  moves is that player and no other. A script nobody set off (a quest's timer) asks the party.
- **R3. Where the story casts "the player" in a scene,** each game's own character plays the part.
- **R4. One answer for the party.** A story's box with choices is the host's to answer; a guard's arrest is settled
  by one player's choice.

Checked by: R1 `GameTests "[story]"`, `"[objects]"`, `HostAuthorityTests "[Story]"`, on the duo
`plate-counts-client`, `guest-script-stage-reaches-host`, `guest-location-change-starts-story`; R2 `GameTests
"[questions]"`, `"[traps][effects]"`, on the duo `sword-box-asks-client`, `statue-fires-at-client`,
`relief-takes-client-relics`; R3 on the duo `greybeards-scene-casts-party` (fails at its first step, an open bug);
R4 `GameTests "[messages]"`, `"[crime][dialogue]"`, on the duo `story-box-host-answers`, `guest-guard-arrest-fine`.
Nothing checks a guest's kill or a book read moving a quest on (R1).

## Open questions

- **Who answers an arrest.** Today any player's pick stands. Should it be the offender's, the host's or the
  quickest? And when the chooser has too little gold for the fine?
- **Protected NPCs.** Skyrim lets only "the player" kill one. Is that any player, or only the host?
