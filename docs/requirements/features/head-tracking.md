# Head tracking

Where an actor looks: its head and eyes turned to another actor, a player's character or a marker, and a speaker
turned to the player it answers. A part of [animation](animation.md) with rules of its own.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Whom or what an actor looks at:** the same target on every game, whatever set it (its own idle glance, an action,
  a script, a fight, a conversation, its package), as the game that is right about the actor has it: the host's for
  an NPC, a player's own for its character ([the same on every game](../general/same-on-every-game.md) R4). A target
  made in play (a summon, a script's actor) is the same one on every game.
- **No game adds a look of its own** ([the same on every game](../general/same-on-every-game.md) R3 to R5): the
  glance a guest's game would pick for an NPC, at its own player first (E5), is not shown. Where Skyrim picks, one
  pick stands. A look that has ended on the game that is right about it does not stay on another.
- **To an NPC, every player is the player** ([who the player is](../party/who-the-player-is.md) R5): it looks at the
  player concerned, never the host's player for being the host's. What Skyrim asks before an NPC looks at its player
  (that it has detected it, E4) is asked of each player on its own ([stealth](stealth.md) R1).
- **Whom an idle NPC glances at with several players near** ([which player](../party/which-player.md) R1 to R3): no
  claim, so the nearest player it has detected, not its game's own player first (E5).
- **Whom a speaker turns to** ([dialogue](dialogue.md) R7): who started, then who picked, then someone still in it.
- **This file is about heads, not bodies.** Which way an actor's body faces is the same on every game already
  ([movement](movement.md)'s list). The one body a look turns is a speaker's (R2).
- **In a conversation only the NPC turns** ([dialogue](dialogue.md) R1, [own game first](../general/own-game-first.md)
  R5): no player's character is turned to face the speaker, neither the one talking nor one standing by.
- **A target that is not there yet** on a game is looked at once it is, and whoever arrives finds each actor looking
  at what it looks at now ([arriving later](../general/arriving-later.md) R5, R1).
- **For whoever is looking** ([animation](animation.md) R1): a head turns on a game whose player sees it, whether or
  not the host's player is near.
- **Smoothly, and only later** ([close enough](../general/close-enough.md) R2, R3): a head turns once to its target,
  never back and forth between one game's target and another's.
- **What no player can see need not agree** ([the same on every game](../general/same-on-every-game.md), "Not the
  same, on purpose"): what an actor that turns no head (dead, dying, knocked down, asleep: E2) holds as its target,
  and a look at itself.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A look is at the target where the watching game shows it.** The same target on every game, not the same
  point. A player an NPC looks at is looked in the face on its own game, and every other game sees the head turned
  to that player's character as it shows it.
- **R2. A speaker turns head and body, as Skyrim turns them to its own player.** Its head goes to the player it
  answers ([dialogue](dialogue.md) R7), and its body too wherever Skyrim would turn it to its own player (spoken to
  from behind) and nowhere else. When that player leaves the conversation it turns to the next at once, not at its
  next line. When the conversation ends it looks away on every game.
- **R3. A player's character looks at another player without detecting it.** It looks at what its own game has it
  look at, another player's character included, and every game shows that look for as long as its own game holds it.
  Players never detect each other ([between players](../party/between-players.md) R7); the rule by which Skyrim
  takes a look off a player its looker has not detected (E4) takes none off here.

Checked by: the same target `GameTests "[dialogue][ai][headtrack]"`, `"[ai][headtrack]"` (a target that reached the
other game after the look began), the whole-party comparison named in
[the same on every game](../general/same-on-every-game.md), which reads where each actor looks, and
`"[copies][desync-checks][headtrack]"` (it catches a head turned elsewhere and passes over a dead or knocked-down
actor, a look at itself and a look under a higher one); on the duo the end comparison after every scenario, where both
games read a look, and `npc-looks-at-guest-talker`. Every player is the player
`GameTests "[dialogue][ai][headtrack]"`, on the duo `npc-looks-at-guest-talker`; the look that needs detection
`GameTests "[stealth][headtrack]"`, for the host's player alone. R1 `GameTests "[dialogue][ai][headtrack]"` (the
guest's game has the NPC look at its own player, the host's game at that player's character), on the duo
`npc-looks-at-guest-talker`. R2 `GameTests "[dialogue][ai][headtrack]"` (the head through a start, two picks and the
end; the player it faces leaving; the body, from behind), `UnitTests "[dialogue][headtrack]"`,
`HostAuthorityTests "[Dialogue]"` (whom it faces when a player leaves), on the duo `npc-looks-at-guest-talker`,
`npc-turns-body-to-guest-talker`. R3 `GameTests "[stealth][copies][headtrack]"`, `UnitTests "[detection-rules]"`, on
the duo `guest-rides-host-horse` (its end comparison). Nothing checks: where a head points, on any game (every check
names the target, none measures the turn); an NPC's idle glance at a player, or which player it takes; that an NPC
does not look at a guest's player it has not detected (Skyrim's own rule asks only about its game's player, E4); a
look a joiner finds under way; a head near one player and far from the host's; a player in first person (the checks
pass over it); a script's look, or the two looks of a scene's line (E7); a speaker's body after its conversation ends.
Open in `docs/bugs.md`: "Headtracking on copies" (a player's character shown looking at the other player while its own
game has it look at nothing) and "A speaker's copy faces apart after a guest's conversation".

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

## Open questions

- **A player in first person.** Its own game turns no head for it (E3) and the others show it in third person
  ([animation](animation.md) R2). Should its head there look at what Skyrim would pick in third person, follow where
  its player looks, or face forward? Today nothing is asked of it.
- **An NPC near one player and far from the host's.** The host's game turns no head and picks no glance for an NPC
  more than 2000 units from its own player (E2, E5). Must it still glance at the player standing beside it?
- **A scene's two looks.** Each game times the turns between a scene actor's two targets by itself (E7). The same
  target at the same moment on every game, or only the same two?
