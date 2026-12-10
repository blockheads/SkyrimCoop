# Dialogue

Talking to NPCs with several players: who is in a conversation, what each player may say, what every game hears of
it, and the scenes and cutscenes the story plays.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds. That a line's
script means its picker by "the player", and that the quest it moves on moves for all, is world's; whose gold a line
spends is items'; an arrest's outcome is crime's, a follower's orders followers', where a head looks head tracking's.

- **R1. Any player can talk to an NPC, and the others can join.** Whoever Skyrim lets its player talk to (an NPC
  seated or leaning too), every player can, and nobody else is moved, turned or held for it. A player who talks to
  an NPC already in conversation is in it at the step it is at. An NPC that starts one itself (a forced greet)
  starts it with every player. A player's character offers no Talk and starts none.
- **R2. Each player is offered what its own character can say.** A topic is judged for that player's character
  (its items, gold, Speech, race, perks, spells) against the party's one story, never against a guest's own save.
  A line said once, or resting for some hours, is so for every player.
- **R3. A conversation has one course.** At each step one line is said: the first pick stands, and a second or
  doubled pick says and costs nothing; a press through the NPC's line skips it for all. Every player in it then
  has the next step, and every game is told who said what. A player leaving leaves it to the others; it ends on
  every game when the last one leaves or its speaker dies, fights or is gone.
- **R4. What a line opens, it opens for its picker.** Barter, training or a follower's trade opens on the picker's
  game alone; the picker is back in the conversation after it, and the menu closes if its NPC dies or goes. A
  persuasion, a bribe or an intimidation succeeds by the picker's own character and earns only that player its
  Speech experience.
- **R5. What an NPC says, every game hears once.** The same line in its voice, with its subtitle and lip movement,
  for as long as the speaker says it: a conversation's line, a greeting, a shout in a fight, a scene's line, two
  NPCs talking. A player who joins mid-line does not hear it again. The speaker turns to the player it answers: who
  started, then who picked, then someone still in it.
- **R6. A scene or a cutscene is the party's.** A scene plays once, its actors at the same point on every game.
  What a cutscene takes (controls, the camera, a fade, a shake, music) it takes from every player, wherever they
  are and whenever they join, and gives back when it ends or the game that set it off leaves; of two at once each
  gives back only its own. Where the story casts or moves "the player", each game's own character plays the part.
  What one player's own deed set off (a lever, fishing) takes only that player's.

Checked by: R1 `GameTests "[dialogue]"`, `"[dialogue][join]"`, `"[force-greet]"`, `"[crosshair]"`,
`HostAuthorityTests "[Dialogue]"`, `UnitTests "[dialogue]"`, on the duo `dialogue-nobody-moves`,
`dialogue-join-by-talking`, `dialogue-host-in-background`, `dialogue-npc-starts`, `dialogue-refused-start`,
`no-prompt-over-players`, `guest-crosshair-skips-leaning-npc`; R2 `UnitTests "[conditions]"`, `GameTests
"[dialogue][quests]"`, `HostAuthorityTests "[Dialogue]"`, on the duo `dialogue-line-judged-for-guest`,
`dialogue-options-are-the-hosts`, `dialogue-quest-option-from-host`, `dialogue-said-once-line`,
`dialogue-question-answered-by-who-can`, `dialogue-options-are-the-partys`; R3 `GameTests "[dialogue-race]"`,
`"[dialogue-walk]"`, `HostAuthorityTests "[Dialogue]"`, on the duo `dialogue-pick-reaches-host`,
`dialogue-competing-picks-recover`, `dialogue-double-click-says-once`, `dialogue-guest-exits-alone`,
`dialogue-guest-leaves-mid-line`, `placed-speaker-deleted-mid-conversation`, `dialogue-lucan-claw-under-stress`; R4
`GameTests "[dialogue][barter]"`, `"[rewards]"`, `UnitTests "[barter-reopen]"`, `"[party][route][barter]"`,
`"[rewards]"`, on the duo `dialogue-picker-trains`, `dialogue-picker-gets-speech-experience`,
`dialogue-host-barter-return-accepts-choice`, `dialogue-guest-barter-return-accepts-choice`,
`dialogue-guest-placed-barter-reopens`, `guest-menus-close-when-target-goes`; R5 `GameTests "[dialogue][dialogue-race][voice]"`, `"[dialogue][ai][headtrack]"`,
`UnitTests "[dialogue][voice]"`, `HostAuthorityTests "[Characters]"` (subtitles), on the duo `copy-ends-voice-line`,
`npc-looks-at-guest-talker`, `npc-turns-body-to-guest-talker`; R6 `GameTests "[cutscene]"`, `"[ai][scene-clear]"`,
`UnitTests "[party]"`, `"[party][route][cutscenes]"`, `"[reach][cutscenes]"`, `"[scene-refresh]"`,
`HostAuthorityTests "[Join]"`, on the duo `cutscene-controls-reach-party`, `player-moment-stays-theirs`,
`player-stage-cutscene-reaches-party`, `story-animation-event-reaches-guest`, `elder-scroll-vision-reaches-party`,
`greybeards-scene-casts-party` (fails at its first step, an open bug). The tests of R2 and R3 check more than is
required here: a list that also names the other players' options, and one highlight for all (Open questions).
Nothing checks a forced greet with a player far from the NPC (R1); a bribe, an intimidation or a brawl (R4); lip
movement, a shout in a fight, a hello to a passing player, two NPCs talking or a scene's lines (R5: only a
conversation's greeting and answers); a scene in the real games, a cutscene's video, or three players (R6).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. From `docs/re/systems/dialogue.md` unless another file is named.

- **E1. A game holds one conversation, and it is with its own player.** `MenuTopicManager` (singleton 401099) has
  one speaker, and `StartDialogue` 35282 ends any conversation under way (35294) before it says the greeting. A
  forced greet arrives the same way (`Actor::SetDialogueWithPlayer` 37200 with its force flag), on a path with no
  distance or combat check. *Read (IDA, 1.6.1170, 2026-10-14 and 2026-10-19).*
- **E2. A topic's line is judged for a player handed in, but three checks read this game's player.** `AddTopic`
  35303 hands `g_thePlayer` to the line lookup 25544, which tests each line with the speaker and that player
  (25615). The reset-hours check (40694), intimidation (37500) and a bribe (37498, 37499) read `g_thePlayer`
  inside, and 1,301 of vanilla's 15,449 menu lines test a condition run on PlayerRef. *Read (IDA, 1.6.1170,
  2026-10-28); the counts stated there, not said how.*
- **E3. A line does its work in the game that says it.** `TESTopicInfo::Begin` 25616 sends the line's script
  event, marks the line said and remembers a reset-hours line on that game's player (40692). *Read (IDA, 1.6.1170,
  2026-10-14 and 2026-10-19). Measured 2026-10-14 (the duo, Lydia): a guest's game built its own list for her, said
  its pick alone and ran the line's script there; her topics then differed between the two games.*
- **E4. Skyrim offers Talk on any actor that can talk, and only to its own player.** `TESNPC::GetActivateText`
  24716 and `TESNPC::Activate` 24715 ask `Actor::CanTalkToPlayer` 37469 (a race flag, or a script's override); the
  press does nothing on an actor in combat that is not bleeding out or knocked down. *Read (IDA, 1.7.104,
  2026-11-23 and 2026-12-04). Measured 2026-11-23: each game read "Talk" over the other player's character.*
- **E5. A speaker faces this game's player.** Every caller of `ActorProcess::SetDialogueHeadtrackSlot` 39465
  (37200, 37541, 37367) passes `g_thePlayer`, and in a conversation `Character::ShouldRotateToTrack` 38011 turns
  the body only toward it. *Read (IDA, 1.7.104, 2026-11-13). Measured the same day (Lydia stayed 178 degrees off a
  guest talking from behind her; `npc-turns-body-to-guest-talker`).*
- **E6. A conversation ends by its speaker's update, with no distance rule, and not at all once the speaker is
  gone.** `Actor::UpdateInDialogue` 37541 ends it (35294) on a speaker with no process, a shut menu or a timer;
  travel ends it through the `PositionPlayerEvent` sink. With an invalid speaker 35294 does nothing, and that game
  starts no conversation again. *Read (IDA, 1.6.1170, 2026-10-19, and 1.7.104, 2026-11-24). Measured 2026-11-24:
  a speaker killed mid-answer ended it 50 ms later, a fight in the frame it began; which condition they set is not
  read.* A placed speaker marked deleted faults there (39373 on its null process): *read and measured
  (`copy-lifecycle.md`, date not recorded; `placed-speaker-deleted-mid-conversation`).*
- **E7. Each game picks and times an NPC's line itself.** A random topic's line is rolled at each list build
  (25544); *read (IDA, 1.6.1170, 2026-10-19); measured 2026-12-06 (Belethor's barter topic: two lines from two
  builds of one list, the roll inferred).* What an actor says unasked (a scene's line 37468, a comment, a combat
  grunt) is chosen where its AI runs: *stated in `actor-ai-and-copies.md`, not said how.* A line lasts its sound's
  length plus 0.5 s, or its text's length where there is no sound: *stated (1.7.104, 2026-11-03), not said how;
  measured there: one answer 36.8 s with no audio driver, 16.1 s on a null audio device.*

Not listed: that a quest's lines exist only once it starts (25086), where a line's menu opens (55582, 50955, 54728:
world's E7 covers a script's "player"), the menu's 750 ms wait before it takes a pick and its highlight living only
in the SWF, lines Skyrim says by itself with no list (a courier's), a goodbye waiting for its script (19522) and a
start that opens nothing (37200). Those are the base, or matter only to one way of building this. No note reads how
a scene casts its actors or how a script takes the controls: R6 has no engine fact.

## For other features

- **head-tracking.md:** a speaker's head and body turn to the same player on every game, and back when the
  conversation ends (an open bug: a speaker's body 34 degrees apart after a guest's conversation).
- **crime.md:** a guard's arrest is a forced greet to every player; the offender's choice of jail takes the party.
- **followers.md:** a follower recruited by a line is its picker's; the line's goodbye ends the conversation for
  everyone.
- **travel.md:** a conversation ends on every game when the party travels; a story's move of "the player" moves
  each game's own character and takes nobody else along.
- **tools.md:** every game's chat names who said which line; a refused talk or pick is said in the asker's chat only.

## Open questions

- **The others' options.** Does a player's menu also list what only another player can say, named for them, with
  one highlight all share? Decided so on 2026-10-29 and checked today; the audit of 2026-12-08 asks whether it stays.
- **Two NPCs at once.** Can two players each talk to a different NPC at the same time? Today the party has one
  conversation: a second ask is refused, the host talking to another NPC ends the first, a forced greet waits.
- **Whom an NPC greets.** Which player does a forced greet walk up to, is a player far away drawn into it, and do
  NPCs say hello to, or comment on, a guest passing by? Only "every player is in it" is stated.
- **A player standing by.** Today a player outside a conversation reads its lines at any distance, and one player's
  skip cuts the line for all. Should a bystander hear by distance as in single player, and may anyone skip?
- **A brawl, and a part for one.** No source says who fights a brawl a line starts or who wins its bet; and in a
  scene with one part for "the player", what the other players' characters do on each screen.
