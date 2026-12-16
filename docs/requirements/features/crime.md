# Crime

Crime with several players: whose crime it is and who saw it, the bounty, guards and jail, and who owns what.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Who owns what:** an item, a bed, a house or a shop has one owner for every player; a shop its keeper has opened
  is open to every player.
- **The bounty** in each hold, and a fine paid by any player clearing it for all
  ([the party's](../party/the-partys.md) R6). The fine is a [party payment](../party/party-payment.md) (**new**).
- **An arrest is a forced dialogue with the party** ([dialogue](dialogue.md) R8).
- **A crime is charged once** ([once](../general/once.md)): one bounty for the party, said once on every game; a
  fine or a sentence is carried out one time.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A crime is judged by who saw the player who did it.** Its witnesses are the NPCs that have detected that
  player ([stealth](stealth.md)), wherever the others stand. Unseen, nothing is charged and nobody reacts. Who saw
  it is settled at the deed and stands through what follows (a warning, a chase, an arrest), also when the doer
  hides or leaves: an NPC that sees another player afterwards is no witness to it.
- **R2. Jail takes the whole party, and costs every player.** The costs are **new**: every player's stolen items go
  to the evidence chest and every player loses skill progress, as Skyrim's sentence does to its player, and a fine
  paid takes every player's stolen items too, as Skyrim's fine takes its player's. An item a quest holds is never
  taken, as in Skyrim (E5; [the party's](../party/the-partys.md) R4). Nobody escapes alone: the party is kept
  together ([travel](travel.md) R1, R2), so an escape is the whole party's.

Checked by: the same on every game `GameTests "[world][ownership]"`, `"[world][crime]"`, `HostAuthorityTests
"[crime]"`, on the duo `guest-trespass-state`, `guest-theft-bounty-message`; R1 `GameTests "[crime][witness]"`,
`"[theft-warning]"`, `"[crime][pickpocket]"`, `UnitTests "[CrimeRules]"`, on the duo
`guest-hidden-theft-host-seen`, `guest-theft-aggro`, `guest-pickpockets-lucan`; an arrest: see dialogue's forced
dialogue; the fine `GameTests "[party-aggro][crime]"`, on the duo `guest-guard-arrest-fine`,
`guest-container-theft-and-fine`, where today the player who picks the line pays all of it; R2
`GameTests "[travel][crime]"`, on the duo `guest-guard-arrest-jail`, `guest-ivarstead-jail-mouse`. Nothing checks an
assault charged, a crime whose doer left before its witnesses reacted (R1), or what a sentence costs each player or
an escape (R2: today only the travel is shared, and the checks see only the party arriving and leaving).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. From `docs/re/systems/crime.md` and `stealth.md` unless another file is named.

- **E1. Skyrim keeps crime for the game's own player only.** `Actor::StealAlarm` 37422 returns for any other
  criminal, 41349 keeps a crime only under the player's handle, and 37679 writes the bounty and its HUD line only
  for the player. The reactions name the player, not the crime's target: the steal warning (37556, its steps 39673)
  and the guards' combat (39695). An alarm that reaches anyone else ends in an assault with the faction made an
  enemy, never the arrest (40076). *Read 2026-11-04 and 2026-11-13 (IDA, 1.7.104). Measured (date not recorded):
  16 ms after a guest's theft judged as the host's player's, the owner's assault named the host's player.*
- **E2. A crime is judged again after its alarm returned, by each witness on its own update.** `ProcessPendingCrime`
  39631 and the alarm package (39651) look at the crime's criminal anew and choose the assault or the walk to the
  arrest; a witness that does not see it drops the crime only once it holds a state of the criminal (37757). *Read
  2026-11-04 and 2026-11-22 (IDA, 1.7.104). Measured 2026-11-22 (`guest-hidden-theft-host-seen`): the thief hidden
  and another player in view, the owner had its alarm at 0.85 s and fought the player in view at 2.0 s.* Those
  updates run on Skyrim's AI job threads, several actors at once. *Stated in `actor-ai-and-copies.md` and
  `docs/design/thread-local-flags.md` (from our code's comments), not said how.*
- **E3. Trespass is worked out each frame for the game's own player, from the cell's flags.**
  `Actor::UpdateTrespassing` 37578 sets it for the player (18909: an owned cell, not public, not opened by its
  owner, the player not allowed by the owner) and clears every other actor's. A shop is opened (19015) by its
  owner's package unlocking its door (39105), or by a script's or the console's lock call. *Read 2026-11-29 (IDA,
  1.7.104). Measured the same day: one shop at noon, flags 0xD1 on one game and 0x91 on the other, whose player
  alone was a trespasser.*
- **E4. A fine and a sentence act on the game's own player.** `PlayerCharacter::PayFine` 40659 and `GoToPrison`
  40655 set a pending flag on the player, and `ProcessQueuedTravel` 40438 moves it to the faction's jail marker or
  its release spot in the same call (40656, 40661). The bounty is a map on the player, by crime faction (40641).
  *Read 2026-11-08 (IDA, 1.7.104, `player-travel.md`); the map read for its 1.7.104 offsets (`crime.md`, date not
  recorded).*
- **E5. Steal warnings and confiscations take matching stolen stacks from `g_thePlayer` via
  `InventoryChanges::Confiscate` 16120 and skip quest objects.** During a steal warning (`AIProcess::ProcStealWarning`
  39673), the owner calls `16120` with its own form as the owner filter (`0x14023B35A`) to move every stack owned by
  it from `g_thePlayer` back to itself (or its container) and frees the crime without reporting it. `16120` skips an
  extra list with no owner or with a quest-object alias (`ExtraDataList::HasQuestObjectAlias`, `0x14023B327`).
  *`39673` and `16120`'s owner filter read (IDA, 1.7.104, 2026-11-13, `crime.md`, "The steal warning"); the skipped
  lists read (IDA, 1.7.104, 2026-12-11, `crime.md`, "Owners, relationships, the faction's enemy flag").*
- **E6. Lockpicking checks for witnesses at each broken pick, and at the unlock unless the menu's `reported` flag is
  set.** `LockpickingMenu::OpenMenu` 51959 stores the locked reference at `406271`. `DamagePick` 51975 calls
  `LockpickingMenu::CheckLockpickCrime` 51981 once for each pick that breaks (a catch closes the menu) and `Unlock`
  51968 once, only while `reported` is clear; nothing calls it while the pick only turns. 51981 does not test the
  flag itself: it reads that target and, if it is owned and the player is detected
  (`41408 > 0`), rolls perk entry 86 and on a catch calls `SetEscaping` (when jailed) or `TrespassAlarm`, sets the
  menu's `reported` flag (`+0x121` on 1.7.104, `+0x10D` on 1.6.1170), and returns that flag. *`51959` and `406271`
  read (IDA, 1.7.104, `lockpicking.md`, "The path", date not recorded); `51981` read (IDA, 1.7.104, 2026-11-29,
  `agent-restore-1170.tsv` and `runtime-versions.md`); its two callers read (IDA, 1.7.104, 2026-12-11, `crime.md`,
  "Owners, relationships, the faction's enemy flag").*

Not listed: the two warnings Skyrim gives before a seen theft is charged (37556: the party's,
[the party's](../party/the-partys.md) R6), the pickpocket roll (40654), a created item's owner being found among
loaded actors (41382), a unique owner lost when a clone of it is deleted (24683), a faction write raising no event
(37686, 37688, 37677) and the prompt's text (24716, `dialogue.md`). Those are Skyrim's own behaviour, the base, or
constrain how a game is told, not what a player sees.
