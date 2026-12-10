# Dialogue

Talking to NPCs with several players: who is in a conversation, what each player may say, what every game hears of
it, and the scenes and cutscenes the story plays.

## The same on every game

What the general rules cover here ([the same on every game](../general/same-on-every-game.md),
[arriving later](../general/arriving-later.md), [once](../general/once.md)):

- **A conversation under way,** and the step it is at.
- **What an NPC says:** the same line in its voice, with its subtitle and lip movement, for as long as the speaker
  says it; a conversation's line, a greeting, a shout in a fight, a scene's line. Heard once
  ([once](../general/once.md)).
- **A scene:** its actors at the same point on every game.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. Any player can talk to an NPC, and the others can join.** Nobody else is moved, turned or held for it. A
  player who talks to an NPC already in conversation is in it at the step it is at.
- **R2. Each player is offered what its own character can say.** A topic is judged for that player's character
  (its items, gold, Speech, race, perks) against the party's one story. A line said once is so for every player.
- **R3. A conversation has one course.** At each step one line is said: the first pick stands, and a skip is for
  all. It ends on every game when the last player leaves it or its speaker dies, fights or is gone.
- **R4. The speaker turns to the player it answers:** who started, then who picked, then someone still in it.
- **R5. A forced dialogue is the party's.** When an NPC forces a conversation (a guard's arrest, a courier), every
  player is stopped and sees its choices, and one player's choice settles it for all. What that choice costs or
  opens is its picker's, as with any line.

Checked by: the same on every game `GameTests "[dialogue][dialogue-race][voice]"`, `UnitTests
"[dialogue][voice]"`, `GameTests "[ai][scene-clear]"`, on the duo `copy-ends-voice-line`; arriving later `GameTests
"[dialogue][join]"`; R1 `GameTests "[dialogue]"`, `HostAuthorityTests "[Dialogue]"`, on the duo
`dialogue-nobody-moves`, `dialogue-join-by-talking`, `guest-crosshair-skips-leaning-npc`; R2
`UnitTests "[conditions]"`, `GameTests "[dialogue][quests]"`, on the duo `dialogue-line-judged-for-guest`,
`dialogue-said-once-line`; R3 `GameTests "[dialogue-race]"`, `"[dialogue-walk]"`, on the duo
`dialogue-pick-reaches-host`, `dialogue-competing-picks-recover`, `dialogue-double-click-says-once`,
`dialogue-guest-exits-alone`, `placed-speaker-deleted-mid-conversation`; R4 `GameTests "[dialogue][ai][headtrack]"`,
on the duo `npc-looks-at-guest-talker`, `npc-turns-body-to-guest-talker`; R5 `GameTests "[force-greet]"`,
`"[crime][dialogue]"`, on the duo `dialogue-npc-starts`, `guest-guard-arrest-jail`, `host-guard-arrest-jail`,
`guest-guard-arrest-resist`, and nothing for a courier. The tests of R2 and R3 check more than is
required here: a list that also names the other players' options, and one highlight for all (Open questions).
Nothing checks a forced greet with a player far from the NPC (R1), lip movement, a shout in a fight, two NPCs
talking or a scene's lines.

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
a scene casts its actors or how a script takes the controls: scenes and cutscenes have no engine fact.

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
