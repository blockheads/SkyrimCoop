# Dialogue

Talking to NPCs with several players: who is in a conversation, what each player may say, what every game hears of
it, and the scenes and cutscenes the story plays.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **A conversation under way,** and the step it is at.
- **What an NPC says:** the same line in its voice, with its subtitle and lip movement, for as long as the speaker
  says it; a conversation's line, a greeting, a shout in a fight, a scene's line. Said once in the world (its
  script, what it costs and what it sets, one time) and heard once on each game ([once](../general/once.md)).
- **A scene:** its actors at the same point on every game.
- **The host's game picks** which line an NPC says where it has several, and what it says unasked
  ([the same on every game](../general/same-on-every-game.md) R5).

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. Any player can talk to an NPC, and the others can join.** Nobody else is moved, turned or held for it. A
  player who talks to an NPC already in conversation is in it at the step it is at.
- **R2. The party has one conversation at a time.** While one is under way, a player who asks another NPC is
  refused.
- **R3. Each player is offered what its own character can say.** A topic is judged for that player's character (its
  items, Speech, race, perks: [who the player is](../party/who-the-player-is.md) R4) against the party's one
  story. Its gold is the exception: whether the player can pay is judged against the party's gold together, since
  the party pays what a picked line costs ([a party payment](../party/party-payment.md) R4; **new**). A line said
  once is so for every player.
- **R4. Every player sees the whole list.** A player's menu also lists what only another player can say, named for
  that player, who alone can pick it; one highlight, moved by the keys or the wheel, is shared by all; a mouse's hover
  is its own. When the highlighted line goes from the list, the highlight is on the first line.
- **R5. A conversation has one course.** At each step one line is said: the first pick stands, and any player's skip
  skips the line for all. A pick made on a list that has since changed picks nothing: no line is said, nothing is
  spent, and the line now in its place is not picked. Where Skyrim goes on to the next line by itself (a courier's
  deliveries, E11), no player is offered a list. A menu a line opens (barter, a follower's items) sets the
  conversation aside for its player, who is back at its step on closing it. It ends on every game when the last
  player leaves it or its speaker dies, fights or is gone.
- **R6. A player standing by follows the conversation, at any distance.** It reads what the NPC says as Skyrim's
  subtitles, and each line another player picks in the chat, under the picker's name ([tools](tools.md) R2). It
  hears the voice only as far as Skyrim carries it.
- **R7. The speaker turns to the player it answers.** Its claim in [which player](../party/which-player.md) is who
  started, then who picked; after them any player still in the conversation serves.
- **R8. A forced dialogue is the party's.** When an NPC forces a conversation (a guard's arrest, a courier), it goes
  to the player [which player](../party/which-player.md) picks (no claim: any living player serves; **new**); every
  player is stopped and sees its choices, and one player's choice settles it for all. It comes before whatever a
  player has open: each game closes its player's trade and every other open menu before it shows the conversation, and
  what was already bought or sold stands. The conversation does not wait for a slow game, whose player may miss a
  choice (**new**). What that choice opens is its picker's, as with any line, and the gold it costs is a [party
  payment](../party/party-payment.md) (a guard's fine; **new**).

Out of scope for now: a brawl a line starts.

Checked by: the same on every game `GameTests "[dialogue][dialogue-race][voice]"`, `UnitTests
"[dialogue][voice]"`, `GameTests "[ai][scene-clear]"`, on the duo `copy-ends-voice-line`; arriving later `GameTests
"[dialogue][join]"`; R1 `GameTests "[dialogue]"`, `HostAuthorityTests "[Dialogue]"`, on the duo
`dialogue-nobody-moves`, `dialogue-join-by-talking`, `guest-crosshair-skips-leaning-npc`; R2 on the duo
`dialogue-refused-start`; R3 `UnitTests "[conditions]"`, `GameTests "[dialogue][quests]"`, on the duo
`dialogue-line-judged-for-guest`, `dialogue-said-once-line`; R4 `GameTests "[dialogue]"` (every menu shows the
party's list and a player says only its own options; one highlight moved on every menu), on the duo
`dialogue-options-are-the-partys`, `dialogue-question-answered-by-who-can`; R5 `GameTests "[dialogue-race]"`,
`"[dialogue-walk]"`, on the duo `dialogue-pick-reaches-host`, `dialogue-competing-picks-recover`,
`dialogue-double-click-says-once`, `dialogue-guest-exits-alone`, `placed-speaker-deleted-mid-conversation`; R6 on
the duo `dialogue-host-in-background`; R7 `GameTests "[dialogue][ai][headtrack]"`, on the duo
`npc-looks-at-guest-talker`, `npc-turns-body-to-guest-talker`; R8 `GameTests "[force-greet]"`,
`"[crime][dialogue]"`, on the duo `dialogue-npc-starts`, `guest-guard-arrest-jail`, `host-guard-arrest-jail`,
`guest-guard-arrest-resist`, and nothing for a courier. Nothing checks a forced dialogue with a player far from the
NPC, or which player it goes to (R8: today the host's player, dead or alive); lip movement, a shout in a fight, two
NPCs talking or a scene's lines.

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
  Picking a goodbye line sets `forceGoodbye` (`+0xB2`) at the pick (`SaySelected` 35283); `Advance` 35285 normally
  waits for the line's end to set `shutMenu`, but `DialogueMenu::PopulateTopicList` 51515 sets `shutMenu` whenever it
  runs with `forceGoodbye` set (or with no option left), ending the conversation mid-line. *Read (IDA, 1.7.104,
  2026-11-27, `dialogue.md`, "The host talking to an NPC saying a guest's goodbye"); measured 2026-11-27 on the duo
  (`dialogue-host-talks-during-guest-turn-in`, ended 94 ms after the press).*
- **E7. Each game picks and times an NPC's line itself.** A random topic's line is rolled at each list build
  (25544); *read (IDA, 1.6.1170, 2026-10-19); measured 2026-12-06 (Belethor's barter topic: two lines from two
  builds of one list, the roll inferred).* What an actor says unasked (a scene's line 37468, a comment, a combat
  grunt) is chosen where its AI runs: *stated in `actor-ai-and-copies.md`, not said how.* A line lasts its sound's
  length plus 0.5 s, or its text's length where there is no sound: *stated (1.7.104, 2026-11-03), not said how;
  measured there: one answer 36.8 s with no audio driver, 16.1 s on a null audio device.*
- **E8. `Actor::SpeakSound` 37542 crashes on an actor with no process.** 37542 (`+0xD4`) reads the actor's
  `currentProcess` (`+0xF8`) and passes it unchecked to `AIProcess::GetLipData` 39373, which dereferences `0x10` when
  the actor has no process yet. *Read (IDA, 2026-10-23, `docs/re/crashes/2026-10-23-voice-on-unloaded-copy.md`).
  Measured 2026-10-23 on the duo (access violation reading `0x10` in 39373 on a loading actor).*
- **E9. A dragon's mouth is moved by its AI update.** For a race without a FaceGen head, `Character::UpdateAI`
  37347 takes the line's lip data (`AIProcess::GetLipData` 39373) and writes the phoneme graph variables
  (`AIProcess::UpdateLipSyncGraph` 39377), in high process. *Read (IDA, 1.6.1170, the audit of 37347's callees,
  2026-10-12, `actor-ai-and-copies.md`).*
- **E10. Asking whether anything is left to say moves the list's cursor.** `MenuTopicManager::FirstOption` 35267
  sets the picked option (`selectedResponseNode`, `+0x18`) to the list's first and `NextOption` 35268 moves it on;
  the menu's fill (51515) walks both to the end and leaves it null. The next list build (35287) takes its choices
  from that cursor where it is set. *Read (IDA, 1.7.104, 2026-11-17, `dialogue.md`, "A start during the NPC's last
  line"). Measured there (8 of 8): a build after a lone 35267 listed the first option's choices in place of the
  greeting's.*
- **E11. A line flagged Invisible Continue goes on by itself, with no list.** After a said line whose info has flag
  `0x40` (`TESTopicInfo` `+0x3C`), `Advance` 35285 builds the list (35287), selects its first option and says it
  (`SaySelected` 35283) without showing a list (52857); a start whose greeting is in a blocking branch (25552)
  shows none either. *Read (IDA, 1.7.104, and Skyrim.esm, 2026-11-27, `dialogue.md`, "Invisible Continue lines
  and hidden choices"). Measured the same day on the duo: the list built at the courier's start holds one choice,
  "(Invisible Continues Linked to Self)", which both menus offered when it was shown.*
- **E12. A list shown while a barter menu is open takes the screen from it.** Showing the dialogue's list (52857)
  with `BarterMenu` open raises the dialogue menu above the trader's and takes its input. *Stated in a comment in
  `Code/hooks/Bridges/DialogueBridge.cpp`, not said how; the like measured of a follower's inventory
  ([followers](followers.md)'s E6).*

Not listed, said in another file: a quest's lines existing only once it starts (25086:
[world](world.md)'s E4). Not listed: where a line's menu opens (55582, 50955, 54728: world's E7 covers a script's
"player"), the menu's 750 ms wait before it takes a pick and its highlight living only
in the SWF, a goodbye waiting for its script (19522) and a start that opens nothing (37200). Those are the base, or
matter only to one way of building this. No note reads how a scene casts its actors or how a script takes the
controls: scenes and cutscenes have no engine fact.
