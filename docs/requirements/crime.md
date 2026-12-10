# Crime

Crime and stealth with several players: whose crime it is and who saw it, the bounty, guards and jail, who owns what,
and which NPCs have detected which player.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds. Which player an
angered NPC goes for is combat's (its R5), an item staying stolen items' (R3), whose gold a fine takes items' (R6),
the arrest as a conversation dialogue's, the party moving together travel's, how a sneaking actor looks animation's.

- **R1. A crime is judged by who saw the player who did it.** Its witnesses are the NPCs that have detected that
  player, wherever the others stand. Unseen, nothing is charged and nobody reacts.
- **R2. A crime is the party's, and so is the bounty.** One bounty per hold for all players, the same on every game.
  A hold that turns on one player has turned on all; cleared, it is cleared for all.
- **R3. Between players there is no crime.** What one player does to another charges nothing and brings no guard.
- **R4. A guard arrests the party, and one answer settles it.** Every player is stopped and sees the guard's
  choices; one player's choice is the party's. The fine and the stolen goods taken are the chooser's own; jail takes
  the whole party.
- **R5. Each player is hidden or seen on its own.** An NPC detects each player by that player's own sneaking, noise
  and light. One player seen leaves another hidden, and a player's stealth eye shows what the NPCs make of that
  player alone.
- **R6. Who owns what, and who belongs where, is the same on every game.** An item, a bed or a house has one owner
  for every player; what one player buys or rents is every player's to use. An actor's factions answer the same on
  every game.

Checked by: R1 `GameTests "[crime][witness]"`, `"[theft-warning]"`, `"[crime][loose]"`, `"[crime][pickpocket]"`,
`UnitTests "[CrimeRules]"`, on the duo `guest-hidden-theft-host-seen`, `guest-theft-aggro`, `guest-theft-warned`,
`guest-pickpockets-lucan`, `guest-lockpick-party-alarm`, `guest-murder-party-alarm`; R2 `GameTests "[crime]"` (the
bounty and flag flows), `HostAuthorityTests "[crime]"`, on the duo `guest-theft-at-bar-bounty`,
`guest-theft-bounty-message`, `guest-crime-flags`, `journey-town-visit`; R3 on the duo `no-prompt-over-players`
alone, for the prompt (a baseline); R4 `GameTests "[crime][dialogue]"`, `"[crime]"` (the confiscation),
`"[travel][crime]"`, `"[party-aggro][crime]"` (the fine), on the duo `guest-guard-arrest-jail`,
`host-guard-arrest-jail`, `guest-guard-arrest-fine`, `guest-guard-arrest-resist`, `guest-container-theft-and-fine`,
`guest-ivarstead-jail-mouse`, `guest-ivarstead-fine-mouse-sweep`; R5 `GameTests "[stealth]"`, `UnitTests
"[DetectionRules]"`, `HostAuthorityTests "[Eye]"`, on the duo `guest-eye-is-hosts`,
`other-player-looking-leaves-eye-hidden`, `guest-bump-heard-on-host`, `guest-guard-arrest-resist` (the guard fights
the player it sees); R6 `GameTests "[world][ownership]"`, `"[world][crime]"`, `"[factions]"`, on the duo
`party-buys-house-host` and `-guest`, `party-rents-room-host` and `-guest`, `guest-trespass-state`,
`copy-holds-owners-factions`. Nothing checks an assault charged, or an NPC's warning to a trespasser (R1; the murder
and lockpick flows stop in their staging today, `docs/bugs.md`); a bounty in a second hold (R2); that a blow or a
kill between players leaves the bounty alone (R3); what a sentence does beyond the party arriving and leaving (R4);
a player's light, invisibility or muffle, an NPC searching for one player with another in view, a sneak attack, or
that a guest is detected as the host's player would be in its place (R5); an NPC's owned bed, or a player's own
faction rank read on another game (R6).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. From `docs/re/systems/crime.md` and `stealth.md` unless another file is named.

- **E1. Skyrim keeps crime for the game's own player only.** `Actor::StealAlarm` 37422 returns for any other
  criminal, 41349 keeps a crime only under the player's handle, and 37679 writes the bounty and its HUD line only
  for the player. The reactions name the player, not the crime's target: the steal warning (37556, its steps 39673)
  and the guards' combat (39695). An alarm that reaches anyone else ends in an assault with the faction made an
  enemy, never the arrest (40076). *Read 2026-11-04 and 2026-11-13 (IDA, 1.7.104). Measured (date not recorded):
  16 ms after a guest's theft judged as the host's player's, the owner's assault named the host's player.*
- **E2. A witness knows only what it was lately asked.** `Actor::RequestDetectionLevel` 37764 answers unseen from a
  state older than 2 s and queues a new pass (42702, 42712). Each NPC asks about its game's own player on every
  update, at any distance (39632), and about no other actor. *Read 2026-11-04 and 2026-11-08 (IDA, 1.7.104).
  Measured 2026-11-04: one witness's state of the host's player 0.5 s old and of the guest's character 4.7 s; a
  guest's seen theft was charged in 0 of 5 runs with nobody asking and in 2 of 2 asked just before.*
- **E3. A crime is judged again after its alarm returned, by each witness on its own update.** `ProcessPendingCrime`
  39631 and the alarm package (39651) look at the crime's criminal anew and choose the assault or the walk to the
  arrest; a witness that does not see it drops the crime only once it holds a state of the criminal (37757). *Read
  2026-11-04 and 2026-11-22 (IDA, 1.7.104). Measured 2026-11-22 (`guest-hidden-theft-host-seen`): the thief hidden
  and another player in view, the owner had its alarm at 0.85 s and fought the player in view at 2.0 s.* Those
  updates run on Skyrim's AI job threads, several actors at once. *Stated in `actor-ai-and-copies.md` and
  `docs/design/thread-local-flags.md` (from our code's comments), not said how.*
- **E4. The stealth eye is read from its own game's NPCs and fights.** `UpdateStealthMeter` 40593 shows, out of
  combat, the highest level any high-process actor holds of the game's player (41408, skipping actors flagged off
  the meter, teammates and its own summons); in combat 100 minus the lowest stealth points over that game's combat
  groups (46877; with none, hidden). *Read 2026-11-08 and 2026-11-21 (IDA, 1.7.104). Measured 2026-11-21: in a
  fight, a game with no combat group showed its player hidden while the game running the fight had it detected.*
- **E5. An NPC senses its game's own player by rules no other actor gets.** Detection is sound plus sight minus
  sneak (37774, 26365). Sight casts three rays at the player or at a combat target and one, to the head, at anyone
  else (37768); in a fight a non-target that is not the player is sensed at 0.75 of the range. The loud noise of
  walking into a character is given only to the player, by its own game (37711, for 5 s). *Read 2026-11-21 (IDA,
  1.7.104). Measured the same day: an NPC heard the host's player (noise 100, level 210 to 228) and not the guest's
  character beside it (noise 0, level 16 to 19).*
- **E6. Trespass is worked out each frame for the game's own player, from the cell's flags.**
  `Actor::UpdateTrespassing` 37578 sets it for the player (18909: an owned cell, not public, not opened by its
  owner, the player not allowed by the owner) and clears every other actor's. A shop is opened (19015) by its
  owner's package unlocking its door (39105), or by a script's or the console's lock call. *Read 2026-11-29 (IDA,
  1.7.104). Measured the same day: one shop at noon, flags 0xD1 on one game and 0x91 on the other, whose player
  alone was a trespasser.*
- **E7. A fine and a sentence act on the game's own player.** `PlayerCharacter::PayFine` 40659 and `GoToPrison`
  40655 set a pending flag on the player, and `ProcessQueuedTravel` 40438 moves it to the faction's jail marker or
  its release spot in the same call (40656, 40661). The bounty is a map on the player, by crime faction (40641).
  *Read 2026-11-08 (IDA, 1.7.104, `player-travel.md`); the map read for its 1.7.104 offsets (`crime.md`, date not
  recorded).*

Not listed: the two warnings Skyrim gives before a seen theft is charged (37556), the pickpocket roll (40654), a
created item's owner being found among loaded actors (41382), a unique owner lost when a clone of it is deleted
(24683), a faction write raising no event (37686, 37688, 37677) and the prompt's text (24716, `dialogue.md`). Those
are Skyrim's own behaviour, the base, or constrain how a game is told, not what a player sees.

## Open questions

- **Who answers an arrest (R4).** Today any player's pick stands for the party. Should it be the offender's, the
  host's or the quickest? And when the chooser has too little gold for the fine and another player has enough?
- **What a sentence costs (R4).** The party goes to jail together; nothing says whether every player loses skill
  progress and has its items put in the evidence chest, who sleeps it off, or whether one player may escape alone.
- **The warnings before a theft is charged (R1).** Skyrim warns twice; today the count is the party's, so one
  player's thefts use up the others' warnings. The party's, or each player's?
- **A player's own standing (R6).** The story's titles are every player's (world's R6) and a faction a player's own
  action joins is its alone. No source says whose an NPC's friendship is (the favour that lets a friend take items
  or use a bed), or a guild's perk such as a guard who looks away.
- **A sneak attack in the party's fight (R5).** An NPC fighting one player has not detected another: does that
  player's blow get the full multiplier? It follows from R5, but nothing states or checks it.
