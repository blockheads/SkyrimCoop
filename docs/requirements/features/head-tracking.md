# Head tracking

Where an actor looks: its head and eyes turned to a player, another actor or a marker. A part of
[animation](animation.md) with a few rules of its own.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Every game shows an actor looking at the same thing**
  ([the same on every game](../general/same-on-every-game.md) R4): the host's game decides what an NPC looks at, a
  player's own game what its character looks at.
- **A joiner finds each actor looking at what it looks at now** ([arriving later](../general/arriving-later.md) R1).
- **A head turns smoothly** ([close enough](../general/close-enough.md) R2), on every game whose player sees it
  ([animation](animation.md) R1).
- **A speaker looks at the player it answers** ([dialogue](dialogue.md) R7).

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. An NPC looks at any player as Skyrim's NPCs look at its player.** **New.** A guest's character counts exactly
  as the host's does: a player who walks up to an NPC is looked at, whichever player it is, also when the host's
  player is far away. As in Skyrim, an NPC does not look at a player it has not detected.
- **R2. With several players near, it looks at the nearest** ([which player](../party/which-player.md); **new**), and
  turns to another who comes nearer at its next glance.
- **R3. Every game sees the head turned to the same target.** The same target, not the same point in space: each
  game turns the head to where it shows that target, so a player an NPC looks at is looked in the face on its own
  game. Where Skyrim has an actor look back and forth between two targets (in a scene's line, E7), every game shows
  each turn when the host's game makes it, not on a timing of its own (**new**).
- **R4. A speaker turns its head, and its body where Skyrim would.** Whom it turns to is [dialogue](dialogue.md)
  R7's, and whom next when that player leaves the conversation, [which player](../party/which-player.md) R4's. Its
  head goes to that player, and its body too where Skyrim would turn it to its own player (spoken to from behind).
  When the conversation ends it looks away.
- **R5. Players see each other's heads turn.** A player's character looks at whatever its own game has it look at,
  another player included, and every game shows that. A player in first person, whom the others see in third
  person ([animation](animation.md) R2), looks where Skyrim would have it look in third person (**new**): at what
  its character would look at had its player switched to third person where it stands, aiming as it aims.

Everything else an NPC looks at (another NPC, a marker, its enemy in a fight, what a script points it at) is as in
Skyrim: the base.

Checked by: the same target `GameTests "[dialogue][ai][headtrack]"`, `"[ai][headtrack]"` (a target that reached the
other game after the look began), the whole-party comparison named in
[the same on every game](../general/same-on-every-game.md), which reads where each actor looks, and
`"[copies][desync-checks][headtrack]"` (it catches a head turned elsewhere and passes over a dead or knocked-down
actor, a look at itself and a look under a higher one); on the duo the end comparison after every scenario, where
both games read a look, and `npc-looks-at-guest-talker`. R1 `GameTests "[dialogue][ai][headtrack]"`, on the duo
`npc-looks-at-guest-talker`; the look that needs detection `GameTests "[stealth][headtrack]"`, for the host's player
alone. R3 `GameTests "[dialogue][ai][headtrack]"` (the guest's game has the NPC look at its own player, the host's
game at that player's character), on the duo `npc-looks-at-guest-talker`. R4 `GameTests "[dialogue][ai][headtrack]"`
(the head through a start, two picks and the end; the player it faces leaving; the body, from behind), `UnitTests
"[dialogue][headtrack]"`, `HostAuthorityTests "[Dialogue]"` (whom it faces when a player leaves), on the duo
`npc-looks-at-guest-talker`, `npc-turns-body-to-guest-talker`. R5 `GameTests "[stealth][copies][headtrack]"`,
`UnitTests "[detection-rules]"`, on the duo `guest-rides-host-horse` (its end comparison). Nothing checks: where a
head points, on any game (every check names the target, none measures the turn); an NPC's idle glance at a player,
or which player it takes (R1, R2); that an NPC does not look at a guest's player it has not detected (Skyrim's own
rule asks only about its game's player, E4); a look a joiner finds under way; a head near one player and far from
the host's; a player in first person (the checks pass over it; today nothing has it look anywhere); a script's
look, or the two looks of a scene's line (E7; today each game turns between them on its own timer); a speaker's
body after its conversation ends. Open in `docs/bugs.md`: "Headtracking on copies" (a player's
character shown looking at the other player while its own game has it look at nothing) and "A speaker's copy faces
apart after a guest's conversation".

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. From `docs/re/systems/actor-ai-and-copies.md` ("Headtracking") unless another
file is named.

- **E1. What an actor looks at is six handles, one per reason, and each game turns the head itself.** The slots
  (default, action, script, combat, dialogue, procedure) are set with no event by the AI, packages, dialogue and
  scripts (`HighProcessData::SetHeadtrackTarget` 39783, `ClearHeadtrackTarget` 39756). `Actor::ProcessTracking` 38009
  takes the highest set one each frame (39484), asks that target for its look position and writes the point to the
  actor's graph (39887, `TargetLocation`). Nothing else remembers a slot. *39783 and 39484 read (IDA, 2026-11-18);
  the slots and the write stated (2026-10-31), the slots' names from CommonLibSSE-NG.*
- **E2. Skyrim turns no head for an actor that is dead, dying, knocked down, asleep or below high process, or far
  off.** Both callers of 38009 (`Actor::UpdateAnimation` 37361, 37363) skip it then; far off is its controller's
  `lodDistance` beyond `fAIMaxHeadTrackDistanceFromPC` (2000; 12000 for an extra large race). A seated actor tracks.
  *Read (IDA, 1.7.104, 2026-11-05 and 2026-11-06); that the distance is from the game's own player is the setting's
  name.* `Actor::KillImpl` clears all six slots (39477). *Stated, not said how.*
- **E3. A game turns its own player's head only in third person.** `PlayerCharacter::Update` 40447 calls 38009 only
  in camera states from 9, and not through E2's callers. *Read (the same section).*
- **E4. A look at this game's player is dropped without detection; no other target is asked about.** When the target
  is its game's player, 38009 asks the looker's fresh detection state of it (37758): at level 0 or less, the looker
  not talking to the player, not greeting and its package not type 2, the default slot is cleared (39467). No state
  at all clears nothing. *Read and measured 2026-11-10 (IDA; also `stealth.md`): another player's character, which
  held an unseen state of its game's player, lost its look at that player every frame (`guest-rides-host-horse`).*
- **E5. An actor with nothing else to look at picks a target itself, its game's player first.** Every 1.0 to 1.5 s
  38009 may put one in the default slot (`Character::PickAmbientHeadtrackTarget` 38012: this game's player, then
  the high process list) while the action, combat, dialogue and procedure slots are clear (39479). `EndDialogue`
  37552 moves the dialogue slot's target to the default slot and holds the pick back 1.0 s. *Stated, not said how.*
- **E6. The body turns to the head's target; there is no second target.** With `kShouldRotateToTrack` set
  (`Character::ShouldRotateToTrack` 38011, from `Character::UpdateAI` 37347), 38009 hands the head's point to
  `Character::TurnBodyToPoint` 37811. *Read (IDA, 1.7.104, 2026-11-13, `dialogue.md`, "Who the speaker looks at").*
- **E7. In a scene's line an actor looks by turns at its script target and its default one, timed by its own game.**
  38009 alternates the two only in a scene, with the script slot the highest, the voice timer run out and the actor
  not talking to this game's player. *Read (IDA, 1.7.104, 2026-11-05 and 2026-11-06).*

Not listed: a speaker's dialogue look always naming this game's player, and its body turning only to it
([dialogue](dialogue.md)'s E5); an NPC's senses of its own player ([stealth](stealth.md)'s E1, E3); a culled
skeleton keeping its last pose ([animation](animation.md)'s E8). The base, or matter only to one way of building
this: the graph's own readers of a slot (43657: in vanilla only the block-anticipate clips), the eyes (26998), the
head following the actor's path when it has no target (37851), the flag Skyrim keeps on a reference that is looked
at (19584, `form-state.md`). Not found: what writes the action slot as an actor dies (measured: each game's own
player, on a wolf).
