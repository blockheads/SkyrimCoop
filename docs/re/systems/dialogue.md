# Dialogue

The player's conversation with an NPC: `MenuTopicManager` (the conversation) and `DialogueMenu` (its
Scaleform menu). For shared dialogue (`docs/design/party-model.md`, "Dialogue"). Verified in IDA on
1.6.1170 (2026-10-14); IDs are AE Address Library IDs.

References: CommonLibSSE-NG `RE/M/MenuTopicManager.h` (layout, member names);
`reference/plugins/skyrimui` (vanilla `DialogueMenu.as`); `CHIM-Dialogue-TTS-Bridge` (holds and replays a
pick); `SkyrimSE_SmartTalk` (rewrites the topic list); `InstantlySkipDialogueNG` (skipping lines).

## The conversation (`MenuTopicManager`, singleton 401099)

| Field (CommonLibSSE-NG) | Offset | What |
|---|---|---|
| `selectedResponseNode` | 0x18 | the list node picked last (set by 35269) |
| `dialogueList` | 0x20 | `BSSimpleList<Dialogue*>*`: the options shown, in menu order |
| `criticalSection` | 0x40 | held around a pick (the `TopicClicked` callback) |
| `speaker` | 0x68 | handle of the NPC talking to the player |
| `skipHeadResponse` | 0xB7 | when set, the list's first node is skipped (35269) |
| `topicHistory` | 0xC0 | topics said, appended by 35283 |

A `Dialogue` (0x58) is one option: `topicText` (the line shown), `parentQuest`, `parentTopicInfo` (+0x30,
the info that will be said), `parentTopic` (+0x38).

| ID | RVA | Name (ours) | What |
|---|---|---|---|
| 19524 | 0x2da320 | `TESObjectREFR::SetDialogueWithPlayer` (meh) | `(speaker, start, ?, topic)`. Start: picks a greeting (the speaker's current one, 35286, or a Story Manager event 7/79) and calls 35282; stop: the player's dialogue look ends. **Starts the player's conversation from code**; no distance check on this path |
| 35282 | 0x5e0840 | `MenuTopicManager::StartDialogue` | Called only from the two `SetDialogueWithPlayer`s. Under the critical section: ends any conversation (35294), begins the greeting's info (25616) and says it (35283), builds the list (35274, 35287), reads the speaker's name for the menu |
| 35269 | 0x5dfa50 | `MenuTopicManager::SelectDialogue` | `(manager, index)`: walks `dialogueList` to `index` (past the head when `skipHeadResponse`), stores it in `selectedResponseNode`; for a non-actor speaker sets its topic. The pick's first half |
| 35283 | 0x5e0f10 | `MenuTopicManager::SaySelected` | Says `selectedResponseNode`'s info: begins it (25616), refreshes the speaker (35296), appends its topic to `topicHistory`, plays the response (35285) or waits for the speaker's line to end |
| 25616 | 0x3ebac0 | `TESTopicInfo::Begin` | `(info, stage, speakerHandle*, anySpeaker)`. **Hooked:** nothing for a copy speaker (its owner's game runs the line). Sends the info's script event (`ScriptEventSourceHolder` +0xEC8, `TopicResultCallBack`; begin with stage 0, end with 1) for the conversation's speaker at once: the VM's sink (53997) queues **the info's fragment** on that thread, so the hook's rule 2 cause tags it, marks it said (`+0x3A`, change flag `0x80000000`), and for an info with reset hours (`+0x3E`
`timeUntilReset`) remembers it on the player with the game time (40692; corrected 2026-10-19, it is not Speech
experience) |
| 35274 | 0x5dfc90 | `MenuTopicManager::Clear` (ours) | From 35282 and 35294. Under the critical section: invalid speaker handle, the arrays and the list freed, every flag from +0xB0 down (`menuOpen` +0xB1 only here), `lastSelectedDialogue` freed. Safe without a speaker |
| 35287 | 0x5e1830 | list build | From 35282, 35285, 35290, 35297; clears the list (35275), then the said info's choices or the speaker's topics (35276). See "Building options" |
| 35294 | 0x5e1e50 | `MenuTopicManager::EndDialogue` | From `UpdateInDialogue` (both), `EndInterruptPackage`, the `PositionPlayerEvent` sink, 35282. Logs " %s  walkaway topic is running"; begins an info (25616, the goodbye or walkaway) and rebuilds the list (35274). Its conditions (distance, travel) still to read |
| 35293 | 0x5e1dd0 | | The speaker as an `Actor` (handle +0x68, form type 62) |
| 37200 | 0x660410 | `Actor::SetDialogueWithPlayer` (CommonLibSSE-NG vfunc 0x41) | `(actor, start, forceGreet, topicInfo)`, the actor override of 19524 (the vtables of `Actor`, `Character` and `PlayerCharacter` all point here). Activating an NPC and force greets come here; with `start` it calls 35282. **Hooked** (`DialogueBridge.cpp`): a start with a copy goes to the host instead; returning false is the engine's own "did not start", but true does not mean started (below, "A start that opens nothing") |
| 35272 | 0x5dfbd0 | `MenuTopicManager::ProcessMenuOpenClose` | The `MenuOpenCloseEvent` sink: the Dialogue Menu closing with a speaker sets `shutMenu` (+0xB3), which ends the conversation. So a `kHide` of the menu (`UIMessageQueue::AddMessage` 13631) ends it from code |
| 37548 | 0x67c240 | `Actor::InitiateDialogue` (meh) | Not the player's menu: an AI dialogue package (type 28) between two actors (an NPC walking up to talk) |

## Who the speaker looks at (read in IDA, 1.7.104, 2026-11-13)

`ActorProcess::SetDialogueHeadtrackSlot` (39465, 0x1406fe710) sets the speaker's dialogue headtrack slot (4,
`HighProcessData::SetHeadtrackTarget` 39783). Its callers all pass `g_thePlayer`:

- `Actor::SetDialogueWithPlayer` (37200): a started conversation, and its cleanup path on a start (a stop clears the slot).
- `Actor::UpdateInDialogue` (37541): each line the speaker says, again.
- `Character::SayLineToPlayer` (37367, ours): a line said to the player with no conversation under way (`MenuTopicManager`
  +0xB1 clear), a greeting's timers when it greets.

So the host's game, running a guest's conversation with its own player (below, "A conversation without its menu"), turned
the NPC's head to the host's player, and the copies took that slot from their owner (actor-ai-and-copies.md,
Headtracking). **Hooked** (`HookSetDialogueHeadtrack`): for the conversation's speaker, the `LookAt` filter names the
player talking instead: the guest who asked for it (`NotifyDialogueStart::PlayerId`), then each picker, so the slot holds
that player's character and every game's copy looks at its own copy of that player. When the player it faces leaves the
conversation while others stay, the host's rules (`HostDialogue::Face`) send the host's game `NotifyDialogueFace` and it turns
the NPC at once to the first player still in it (`DialogueBridge::FaceTalker` writes the slot through the hook, not waiting
for the next line).

**The body follows the same target** (read in IDA, 2026-11-13). There is no separate "face the talker" target: when
`kShouldRotateToTrack` (`Actor::boolBits` 0x400000) is set, `Actor::ProcessTracking` (38009) also hands the head's target
position to `Character::TurnBodyToPoint` (37811, ours: it passes the point to `ActorMover` 41620), with a graph bool
(`FixedStrings` +0x530) set. `Character::UpdateAI` sets the flag from `Character::ShouldRotateToTrack` (38011), which in a
conversation with this game's player (`Character::IsTalkingToPC` 37199 → `AIProcess::IsTalkingToPC` 39347,
`HighProcessData::talkingToPC` +0x458) turns the body only toward `g_thePlayer`. So the host's NPC turned its head to a guest
but not its body. **Hooked** (`HookShouldRotateToTrack`): when that rule alone says no and the target is the talker the
`LookAt` filter names, it is asked again with `talkingToPC` cleared for the call (`DialogueMenuPolicy::AskTurnForTalker`); the
cleared flag lets one other rule in: an NPC in a scene does not turn. Copies run no `UpdateAI`; their body follows the
owner's heading. Measured (Lydia, guest behind her): before, her body stayed 178° off the guest on both games while vanilla
turned her to the host talking from behind; after, she turns to the guest (`npc-looks-at-guest-talker`). The other
caller of 37811, `Character::GuardTowardDetected` (37405, ours), turns an actor that detected someone toward it.
The fake turns a speaker's body by the same rule and `AskTurnForTalker` (GameTests "A guest talks to an NPC from behind it"). Measured (2026-11-13, Lydia in
QASmoke, the guest talking): the host's slot 4 held `session 1` (the host's player) before, `session 2` (the guest's)
after, and her copy reads the same (`npc-looks-at-guest-talker`). Staged frozen (the harness's `freeze`: no AI), the
owner's slot was set but her copy's slots stayed empty; the scenario stages her unfrozen. Not read why.

## The menu (`DialogueMenu`, vtable 0x18f6148)

- Slot 1 `Accept` (51507, 0x914690) registers the SWF's calls: `SkipText` (0x914840), `TopicClicked`
  (0x914880), `FadeDone`, `CloseMenu` (0x914980), `PlaySound`. CHIM swaps `TopicClicked` here by wrapping
  the `CallbackProcessor` (no Address Library ID needed).
- Slot 4 `ProcessMessage` (51506, 0x9142b0). SmartTalk rewrites `MenuTopicManager::dialogueList` here on
  `kShow`, `kReshow` and `kUpdate`, before the menu fills the SWF; it replaces the list object
  (`BSSimpleList`) with a reordered one.
- `0x914de0` (no ID): fills the SWF from `dialogueList` (`PopulateDialogueList`), calling 35267, 35268,
  35270, 35295. An entry with its byte +0x4A set is not listed, but still counted: the `topicIndex` the SWF
  gets (and hands back to `TopicClicked`) is the position among all entries, hidden ones included. Then the
  selected index (35295, or -1 when the list is the same as before), and `ShowDialogueList(newList, ...)`.
- `CloseMenu` (0x914980, the SWF's exit): sets `byte_1431AD0EE`, a player flag (+0xBE4 bit 2) and posts a
  message to the menu; `ProcessMessage` on `kHide` with no data leaves dialogue mode and closes at once
  (with data whose +0x20 is set, it plays `StartHideMenu` first).
- `TopicClicked(index)` (0x914880): with the critical section held, `SelectDialogue(index)` (35269) then
  `SaySelected(0, 0)` (35283). `index` is the position in `dialogueList`.

The SWF (`DialogueMenu.as`): the engine calls `PopulateDialogueList` with `(text, isNew, topicIndex)`
triples and the selected index last; the SWF calls `TopicClicked(topicIndex)`, `SkipText`, `CloseMenu`.
**The highlight lives only in the SWF** (`_root.DialogueMenu_mc.TopicList.selectedIndex`,
`SetSelectedTopic`); the engine never hears of it, so only Scaleform can set it. A shared cursor and showing other
players' picks did, both built and dropped 2026-10-19 (`docs/ideas.md`).
CHIM reads the list as `_root.DialogueMenu_mc.TopicList.entryList` and replays a held pick by calling the
original callback with a built `FxDelegateArgs` (`GFxValue{index}`, the menu, its movie).

## For shared dialogue

| Need | Answer so far |
|---|---|
| Start the host player's conversation with an NPC | `SetDialogueWithPlayer(npc, true, ...)` (19524). Limits (distance, the NPC's state) to measure in game |
| Read the list | `dialogueList` after the menu's show/update (SmartTalk's hook point) |
| Replace a peer's list | done: `MenuTopicManager::SetOptions` with options built from the host's list, then 52857 (below, "Building options") |
| Read and set the cursor | Scaleform: `TopicList.selectedEntry.topicIndex` / `SetSelectedTopic` (`DialogueBridge::GetHighlight`, `SetHighlight`: the party's one highlight) |
| Intercept a pick | swap `TopicClicked` in `Accept` (CHIM) |
| Pick on the host | the original `TopicClicked(index)`, or 35269 + 35283 under the critical section |
| A peer's option the host lacks | done: built with 35254 (below, "Building options") |
| Peers run no dialogue scripts | 25616 is the one place an info's fragment starts: skip it on peers |
| A peer follows the host into a branch | not needed: a peer's engine never picks; its menu shows the host's next list (`shared-dialogue.md`) |
| Dialogue with a copy | works (below): activating a copy opens the menu with the copy's own list |
| The copy's voice in a peer's menu | the menu says a line through the speaker's `UpdateInDialogue` (vtable +0x260, from 35285) → `Actor::SpeakSound` (37542, our `HookSpeakSoundFunction`): a copy can refuse every line but its owner's (`NotifyDialogue` calls past the hook) |
| What ends a conversation | 35294, from `UpdateInDialogue`, travel (`PositionPlayerEvent`) and an interrupt package ending; its distance rule still to read |

## In game (2026-10-14, the duo in QASmoke, harness `dialogue`)

Lydia placed by the host (`spawn_host_npc`), each player 110 units from her (its own game's actor):

1. **The host activates her** (`activate`, as E): the menu opens, `speaker` her, one option: "Follow me. I
   need your help." (topic `B0EE6`, info `B0EE9`, quest `5A6DC` DialogueFollower).
2. **The client activates her copy:** the client's menu opens the same way, the copy its speaker, the
   same option computed by the client's own engine (screenshot: Lydia's name, the option, Tab Exit). A
   peer's game builds its own list against a copy.
3. **The client picks locally:** its engine says the line on the copy itself ("I will remain on guard
   here.", the copy's voice line and subtitle on the client only) and runs the info's fragment there:
   talking to the copy again, the client's list is the follower's (Wait here, I need you to do something,
   trade, part ways; quest `750BA`) while the host's Lydia still offers "Follow me". The divergence shared
   dialogue must prevent.
4. **The host picks** with the client's menu open: the host's Lydia says "Lead the way." and the client's
   copy says it within 0.3 s (`NotifyDialogue`, `NotifySubtitle`, existing); the host's menu closes after
   the line (the follower info ends the conversation), the client's stays open.

## Mirror mode, the party's stack, and closing the menu (built 2026-10-14)

- **A copy runs no line of its own.** In a peer's menu on a copy, its own engine picked a greeting, voiced it on
  the copy and showed its subtitle (`copy-ends-voice-line` failed on it). Three guards make a copy say only
  its owner's lines: `TESTopicInfo::Begin` (25616) does nothing for a copy speaker, `HookSpeakSoundFunction`
  (37542) and `HookShowSubtitle` (52626) refuse a copy's own. The owner's relayed lines call the originals
  directly (`Actor::SpeakSound`, `SubtitleManager::ShowSubtitle`).
- **Moving the player during a conversation can end it** (35294 runs from the `PositionPlayerEvent` sink).
  The dropped gathering moved each player (`SetPosition`, a move the party tether does not see) before
  starting with 37200; nobody is moved for a conversation now.
- **Stacked players pass through each other** (the party's arrival) at the collision filter: `bhkCollisionFilter` 78553
  (`CompareFilterInfo(filter, infoA, infoB)`; layer = info & 0x7F, system group = info >> 16, `kNoCollision`
  0x4000) decides every pair, and Precision hooks its seven callers. Hooked once at the function
  (`PlayerCollision.cpp`): two bodies whose groups both belong to stacked players never collide. An actor's
  group is its character controller's (`MiddleHighProcessData::charController` +0x250, vfunc 0x08
  `GetCollisionFilterInfo`), refreshed every frame while the stack lasts. A first try at po3 Tweaks' way
  (clear the bumped body's filter around `Actor::ApplyMovement` 37356) let players stand together in the
  scenario but they still pushed each other in play: it covers only the moving controller's own sweep.
  Off the stack, players collide natively (the closest two walking into each other come is ~40 units); a
  character pushed by another slides around it (78303 adds to its velocity).
- **The engine turns the player to the speaker from where it last saw the player.** Starting the conversation
  in the same frame as the move made both games settle 37 degrees off Lydia, at the bearing from where each
  player stood before the move (harness `camera`: yaw -87, her head at screen x 0.94). Started two frames after
  the move, both settle on her (yaw -51, x 0.50, 5 degrees: the camera looks a little down at her face).
- **Each game's own turn ends somewhere else.** 40496 (a `PlayerCharacter` vfunc, called from
  `MenuTopicManager::StartDialogue`) aims from the player's eyes at the speaker's look-at point
  (+`fDialogueRotationPitchOffset`) and stores a start and target heading and pitch, a duration
  (`fDialogueRotationSecs`) and a done flag (381594, a global bool) next to them; 40497, in the player's
  update, eases the player (third person: the camera) toward the target until the time is up and sets the flag.
  On one spot, with the host's player 45 units from Lydia, the host settled at pitch +17 and the client at -40
  on its copy. In first person the camera's pitch is the player's angle x, and a value set mid-conversation
  holds. A peer copying its copy of the host's player's angle every frame (with 381594 set) got identical
  views, but the gathering it served was dropped the same day (`shared-dialogue.md`): each game now keeps
  its own turn, from where its player stands.
- **The host's conversation does not end with distance.** With the client starting it and the host's player
  400, 1000, 2000 and 4000 units from the NPC, the host's menu opened and stayed open (6 s each), and the
  client's listed its options. `fAIInDialogueModeWithPlayerDistance` has no direct reader.
- **A dialogue menu hidden from outside leaves the HUD without subtitles.** The menu turns the HUD's general
  subtitles off as it opens (`DialogueMenu::ProcessMessage` 51506 → 51516: HUD message
  `kSetSubtitlesEnabled` 9) and back on in its `CloseMenu` callback (51511), which the SWF's `StartHideMenu`
  calls. A `kHide` message without data skips the SWF, so every later general subtitle stays in
  `SubtitleManager` (its current speaker set) but never shows. With a `BSUIMessageData` whose `data` (+0x20) is
  set, `ProcessMessage` invokes `StartHideMenu` itself (read in IDA 2026-10-19), as a player's exit does:
  `DialogueBridge::CloseMenu` queues that (`UIMessageQueue::CreateData`, `CreateUIMessageData` 35855 by type
  name, as CommonLibSSE-NG's `SendUIBoolMessage`; `AddMessage` 13631), so it names nothing in the SWF and a
  replaced SWF closes as the engine closes it. Once per menu: a second one restarts the fade-out. The
  scenarios' cleanup presses Tab.
- **Subtitles past `fMaxSubtitleDistance`:** each `SubtitleInfo` has `forceDisplay` (+0x1C), the 4th argument
  of `ShowSubtitle` (52626); with it set the update (the HUD's, from the player's update) skips the distance.
  The engine sets it for some of its lines (`Actor::UpdateSoundCallback`); `NotifySubtitle` carries it, so a
  peer shows the host's NPC's line as the host's game does, at any distance.
- **QASmoke's hall has no navmesh** where scenarios put their NPC (cell 32AE7: no triangle under -819, 2065).
  An NPC off the navmesh gets the player's spot at its own height; on the navmesh the way to the spot must be
  on it.

## A conversation without its menu, joins, and picks from the menu (built 2026-10-18)

The host's game runs a peer's conversation in the background (`shared-dialogue.md`). The pieces, checked in IDA
on 1.6.1170:

| ID | RVA | Name (ours) | What |
|---|---|---|---|
| 52853 | 0x976d60 | show menu | `(speakerName)`: queues the Dialogue Menu's show with the name; from `StartDialogue` 35282, which reads it with `TESObjectREFR::GetDisplayFullName` (19781). **Hooked:** skipped for a hidden start. `DialogueBridge::ShowMenu` calls it, then 52857 and 40496, to open the menu on a conversation already under way |
| 52857 | 0x9770c0 | show list | `(newList)`: asks the menu to show the list. Its three engine callers (35282, 35285, 35290) each build the list first (35287), which frees the last one with any option put in it (read in IDA 2026-10-19): `DialogueBridge` starts its record of added options over here. **Hooked:** without the menu, sets `shutMenu` on `forceGoodbye` or when no option is left (35267), which the menu's fill does otherwise |
| 52858 | 0x977180 | voice ready | Queues a message to the Dialogue Menu that becomes the SWF's `NotifyVoiceReady`. From `Actor::UpdateInDialogue` (37541, 0x67a140) once the speaker's line has its voice, and from the menu's own close sink (51512) |
| 51509 | 0x914880 | `DialogueMenu` TopicClicked | The SWF's `TopicClicked(topicIndex)` (`FxDelegateArgs`, `Interface/FxDelegateArgs.h`). **Hooked:** a peer's pick goes to the host instead |
| 51511 | 0x914980 | `DialogueMenu` CloseMenu | The SWF's exit; gives the HUD its subtitles back |
| 51512 | 0x914a50 | `DialogueMenu`'s own `MenuOpenCloseEvent` sink | Another menu opening over it: hides or shows the dialogue menu (a message with `InterfaceStrings`+0x228, "DMFOStr", byte +0x20 1 or 0); the menu reshown with a speaker sends voice ready (52858) |
| 51515 | 0x914de0 | list fill | Fills the SWF (`PopulateDialogueList`); sets `shutMenu` itself after a goodbye or with nothing left to say |
| 51516 | 0x915500 | | From `ProcessMessage` (51506) as the menu opens: the HUD's general subtitles off (HUD message 9) |
| 40496 | 0x737310 | turn to speaker | `PlayerCharacter`, called only from 35282. **Hooked:** skipped for a hidden start; 40497 (0x7375e0) eases the turn |
| 35267 | 0x5df9a0 | first option | The list's first option node, or none: whether anything is left to say |
| 35272 | 0x5dfbd0 | `MenuTopicManager::ProcessMenuOpenClose` | **Hooked:** while players remain in a shared conversation, the menu closing does not set `shutMenu`: the menu goes, the conversation stays |
| 24715 | 0x3b9500 | `TESNPC::Activate` | The player activating an NPC. Activating the current (or last) speaker otherwise does nothing: the engine sees it already in conversation, and a copy never leaves that state (it runs no AI). **Hooked:** joins are decided here |
| 37542 | 0x67a9d0 | `Actor::SpeakSound` | Returns a **float** (the line's length; -1 for no voice), not a bool. A copy's refused line returns -1, which `UpdateInDialogue` (37541) takes as said and then sends voice ready (52858) |

A pick is `MenuTopicManager::Pick`: the critical section, then 35269 and 35283, as `TopicClicked` does.

**The menu takes a pick only when the SWF allows it** (`DialogueMenu.as`): `onItemSelect` does nothing until
`bAllowProgress`, set 750 ms after `NotifyVoiceReady`, and only with `eMenuState` 1 (`TOPIC_LIST_SHOWN`). On
the keyboard **E** (Activate, the menu's Accept) selects; Enter does nothing, in a normal conversation too
(2026-10-18, both games, with `bAllowProgress` set and the list shown). The harness `dialogue` command reads
`bAllowProgress`, `eMenuState` and `TopicList.selectedIndex` through `GFxMovie::GetVariable` (vfunc 0x11).

**A press during a line** (`DialogueMenu.as` `SkipText`, read in IDA on 1.7.104, 2026-11-03): 51508 calls 35290 under the
critical section on the game whose menu was pressed. 35290 stops the speaker while it talks, else moves to the next
response or the list. A guest's only moved its own idle conversation, so the host's game said the line to its end;
**hooked** (`HookSkipText`), the press also goes to the host's game (`MenuTopicManager::SkipLine`).

**How long a line lasts** (1.7.104, 2026-11-03). Two timers: `Actor::SpeakSound` (37542) returns the lip file's length
(frames / 30), but the list waits for the voice timer (`Actor` +0x110), set by `Actor::UpdateSoundCallback` (0x14068e150):
the sound handle's duration + `fGameplayVoiceFilePadding` (0.5 s), and with a duration of 0, the response's text length x
`fAIDefaultSpeechMult` + the padding (`Skyrim.esm`: 0.15 s a character; the executable's default is 0.05). Without an audio
device every duration is 0 and lines run about twice their spoken length: Orgnar's "Can I use the alchemy lab?" (three
responses) took 36.8 s from pick to list with no audio driver, 16.1 s on the duo's null device (`docs/design/testing.md`).

**The highlight moving** (2026-10-29, `skyrimui` source in `reference/plugins/skyrimui`): nothing reaches the game. W
and S call `CenteredScrollingList.moveSelectionUp/Down`, which set `iSelectedIndex` and dispatch `listMovedUp/Down`
to the SWF's own listeners (`DialogueMenu.playListUpAnim`); the mouse goes through `doSetSelectedIndex`
(`selectionChange`); the wheel recenters in `UpdateList` without an event. No `GameDelegate.call`, no `PlaySound`.
`DialogueBridge::GetHighlight` reads `selectedEntry.topicIndex` while `eMenuState` is 1. A listener of ours inside the
SWF would need `GFxMovie::CreateFunction` (vfunc 0x0F, as CHIM's bridge does) and object `GFxValue`s released through
their object interface.

**The highlight** (2026-10-18). The list (`DialogueCenteredList.as`) keeps it in `iSelectedIndex`, an index of its
entries; each entry's `topicIndex` is its index in `dialogueList`, so
`_root.DialogueMenu_mc.TopicList.selectedEntry.topicIndex` is the highlighted option. To set it from code as the keys
do: `SetSelectedTopic(topicIndex)` (only scrolls: sets `iScrollPosition` to the entry), then `iSelectedIndex` to
that position (`GFxMovie::SetVariable`, vfunc 0x10), then `RestoreScrollPosition(position, true)` and `UpdateList()`.
Recentered, the list selects what it is scrolled to; `iSelectedIndex` must be set first, or the entries above the
middle are drawn with the old highlight (`UpdateList` draws them before it moves the selection;
`moveSelectionDown` sets it first). On the keyboard W and S move the highlight. The arrow keys' scan codes (0xC8,
0xD0) do nothing when the harness sends them (not looked into).

## Two players at once (1.7.104, 2026-11-09)

Read in IDA (named and commented there): the menu's fill, its default highlight, a pick during a line, the per-frame
advance.

| ID | RVA | Name (ours) | What |
|---|---|---|---|
| 51515 | 0x92b0d0 | `DialogueMenu::PopulateTopicList` | Under the critical section. Each option (hidden ones counted, not listed) as (text, never said, topicIndex). `sameTexts`: the menu's last list was not empty and every text of it is in the new one. The highlight it passes: -1 when `sameTexts` (the SWF keeps its own), else 35295. Then `DoShowDialogueList(sameTexts, choices)`: choices hide the exit button |
| 35295 | 0x5f0ec0 | `MenuTopicManager::IndexOfLastSaidTopic` | The newest `topicHistory` topic still listed, else 0: a new list highlights the topic said last, not always the top |
| 51506 | 0x92a5a0 | `DialogueMenu::ProcessMessage` | kUpdate strings: show/hide text, the list (51515), voice ready, another menu over it; kShow (51516); kHide |
| 35283 | 0x5efb90 | `SaySelected` | Begins the picked info, sets `rootTopicInfo` to it (choices). With the speaker still talking it stops the line (`ActorStopCurrentDialogue`, vfunc 0x278) and does not advance; else it advances (35285) at once |
| 35289 | 0x5f0730 | `MenuTopicManager::Update` | Each frame: `advanceRequested` (+0xB6) and `canSkip` (+0xBA) run the advance (35285), else the speaker's `UpdateInDialogue` (37541) |
| 35290 | 0x5f0820 | `MenuTopicManager::SkipLine` | From `SkipText`: stops a talking speaker, or builds and shows the next list |

- **The SWF's pick gate starts at the line's start:** voice ready (52858) comes once the line has its voice, so a
  menu takes a pick 750 ms into an NPC's line; the pick then waits in 35283 for the line to end. A guest's menu
  refilled with the party's list gets voice ready itself, so it can pick while the host's NPC still greets.
- **A joining menu starts on the party's highlight in practice** (measured, `dialogue-joiner-keeps-party-highlight`):
  the host joining Hulda's conversation after her magic topic was said and listed again came up on the top option,
  not on that topic, though 51515 passes 35295's index for a new list; why the SWF does not land there is not read
  (`SetSelectedTopic` only scrolls, "The highlight"). A guest's engine says no line, so its history is empty and its
  default is the top. A joiner whose party highlight is elsewhere gets it when the others resend theirs after the
  list shows again (the host's `Merge` on a join).
- **A press within 750 ms of a line's end is dropped** (read: 35285 shows the list and sends voice ready, 52858; the
  SWF's `OnVoiceReady` restarts its 750 ms `bAllowProgress` timer; single player too). Seen as a guest's E 560 ms after
  Andurs's greeting ended saying nothing (`dialogue-hover-while-guest-picks`, 1 of 3 before it waited for the line).
- **The list changes as the host's line ends** (read: Advance 35285 builds it again, 35287; each build can draw another
  INFO for a topic with random lines). A guest's menu already takes a pick when its own voice stops, a few frames
  earlier. Belethor's trade topic went from INFO 806A4 to 7F6BC under a press (20261219-173712): the list number rose
  and the host rightly refused the pick (R5). The scenarios press once `currentTopicInfo` is 0 on the host and the
  guest shows the host's list number. In the recorded runs the list rose after 73 of about 180 readings with a line
  open, and after 7 of about 515 without one.
- **A speaker the harness froze never finishes a line** (measured): `FreezeActor` clears `kProcessMe`, the engine
  stops updating the actor, and a pick during its greeting stays unsaid (`current_info` the greeting, no advance
  requested, minutes); unfrozen, the same pick is said and the next list comes. That the voice timer is what stops
  is inferred, not read. `talk` refuses a staged frozen speaker.
- **The host joining mid-line** (`DialogueBridge::ShowMenu`: 52853, 52857 on the engine's current list, no voice
  ready; measured in `dialogue-host-joins-mid-line`): its menu slides in the last step's list while the NPC answers,
  W and S move its highlight alone (SWF state 1), E does nothing (`bAllowProgress` 0) until the next list. The pick
  now carries the picker's text (`NotifyDialoguePicked::Text`) and a menu joining before the next list shows it.
- Harness readout: `dialogue` gives `flags` (+0xB0..+0xBB by name) and `root_info`.

## The mouse (1.7.104, 2026-11-16)

Read in IDA (named and commented there), measured on the duo (`dialogue-resting-cursor-keeps-party-highlight`):

| ID | RVA | Name (ours) | What |
|---|---|---|---|
| 51504 | 0x92a450 | `DialogueMenu::ctor` | menu flags 0x4400: `kUpdateUsesCursor` and `kDontHideCursorWhenTopmost`, no `kUsesCursor` |
| 82310 | 0x116ef00 | `IMenu::RefreshPlatform` | for a `kUpdateUsesCursor` menu: keyboard and mouse set `kUsesCursor` and show the Cursor Menu; a gamepad clears it |
| 82097 | 0x116bbf0 | `UI::UpdateCursorMenu` | the Cursor Menu shows while the topmost menu has `kUsesCursor` |
| 82539 | 0x117a340 | `MenuCursor::ProcessMouseMove` | moves `MenuCursor` (403551) by the mouse's deltas, from the Cursor Menu's handler |

- **Vanilla on PC: a cursor in dialogue, and a hover selects.** Each row's `onRollOver` calls `doSetSelectedIndex` and sets
  `bMouseDrivenNav` (`BSScrollingList.as`); W and S clear it and scroll the list with its animation, during which no
  row takes a rollover (`listAnimating`). The wheel recentres the list (`DialogueCenteredList.onMouseWheel`).
- **A row sliding under a still cursor takes the highlight** (measured): `DialogueBridge::SetHighlight` recentres the
  list without the keys' animation, so the row that comes under a resting cursor rolls over, several frames later. The
  host's cursor resting on option 2 pulled the party's highlight back to 2 after the guest's W to 0 (2 of 2). Holding the
  rows' rollover (`TopicList.bListAnimating`, which `onRollOver` checks) for one frame did not stop it; held from the
  recentring until the cursor moves, it does (measured).
- **`bMouseDrivenNav` does not tell a hover from W and S in the game's SWF** (measured: it read true after W presses,
  unlike the `skyrimui` source). What does: a hover moves `MenuCursor`, W, S and the wheel do not. Rule
  (`DialogueMenuPolicy::OnHighlightMoved`, a heuristic, not an engine guarantee): a change within two frames of the
  cursor moving is this menu's own; any other is the party's, sent to every menu. A hover a same-step list refresh
  keeps (a player joining resends the list) stays the menu's own (`OnFirstHighlight`).
- The hold is `DialogueMenuPolicy::RolloverHold`, shared with the fake engine, whose `SetHighlight` queues the measured
  rollover a frame later: GameTests "A list sliding under a still cursor..." fails without the hold.
- **`Actor::SpeakSound` (37542) stops nothing:** each call plays on the caller's new handle. Saying a line again on an
  actor already voicing it overlaps the two; `NotifyDialogue`'s path stops the current line first. A guest joining
  mid-line replayed the NPC's line over the relayed one (`ReplayGreeting`, now only for a menu its own ask opened).

## A start during the NPC's last line (1.7.104, 2026-11-17)

Read in IDA (named and commented there), measured on the duo (`dialogue-guest-reasks-after-close`, MCP
`reask_after_close`):

| ID | RVA | Name (ours) | What |
|---|---|---|---|
| 35267 | 0x5ee620 | `MenuTopicManager::FirstOption` | A cursor, not a question: sets `selectedResponseNode` (+0x18) to the list's first option; true when there is one |
| 35268 | 0x5ee6a0 | `MenuTopicManager::NextOption` | Moves +0x18 to the next node; null past the last |
| 35275 | 0x5eec80 | `MenuTopicManager::ClearList` | Sets +0x18 to null and empties the list (the build's first step) |
| 35294 | 0x5f0ad0 | `MenuTopicManager::EndDialogue` | A speaker still talking keeps its line (+0x6C handle, +0x78 info; a start with the same speaker leaves it running). Left from a choices list: the speaker's walkaway topic (35321) through its AI process |

- **`BuildList` (35287) takes choices from +0x18, else `lastSelectedDialogue` (+0x38):** an option with choices
  (`Dialogue::hasChoices` +0x10, not +0x48) gives its choices; else the speaker's own topic or the top level.
- **The menu's fill (51515) walks 35267 and 35268 to the end, leaving +0x18 null.** Our hidden start's stand-in for it
  (`DialogueBridge::EndWhenDone`, through `MenuTopicManager::HasOptions`) called only 35267, leaving +0x18 on option 0.
- **Only a quick re-ask met it** (8 of 8): with the NPC still voicing a line of the conversation just closed,
  `StartDialogue` cannot say the greeting and shows the list at once, our check ran, and when the old line ended the
  build listed option 0's choices (Andurs: "What did you lose?" in place of his greeting's three). Asked 6 s later the
  greeting is said first and the list shows only after it, so no build follows the check (3 of 3 kept); one player
  alone has the menu's fill (4 of 4 kept). `HasOptions` now puts +0x18 back (`DialogueMenuPolicy::AskKeepingPicked`):
  kept 6 of 6. The fake engine models the cursor and the build's source through the same helper: GameTests "A guest's
  ask run without the host's menu keeps the greeting's choices..." fails without it.
- Harness readout: `dialogue` gives `picked` and `last_selected` (info, choices) and `last_speaker`; a debug line names
  each build's source.

## A guest leaving mid-line, and a join while the host talks (1.7.104, 2026-11-24)

Read in IDA (named and commented there), measured on the duo (`dialogue-guest-leaves-mid-line`, MCP `voice_mark`,
`expect_no_line_layered`):

| ID | RVA | Name (ours) | What |
|---|---|---|---|
| 35289 | 0x5f0730 | `MenuTopicManager::Update` | Each frame: the speaker's `UpdateInDialogue` (37541, vtable +0x260) while its handle is valid, no process check |
| 35274 | 0x5ee910 | `MenuTopicManager::Clear` | Calls the speaker's vfunc 0x270 when +0xB0 is set, sets the speaker handle (+0x68) invalid for an actor, empties the list (+0x20) and the topic arrays (+0x80, +0x98), clears +0xB1. After it 35289 no longer calls the speaker |
| 82077 | 0x1169700 | `UI::IsSavingAllowed` | `numAllowSaving` (UI+0x16C) == the menu stack's size (UI+0x120): every open menu has `kAllowSaving` (0x800). `Save_Impl` (35727) calls it at 0x140622917 and refuses otherwise |

- **A guest leaving with its menu open on a copy crashed** (measured: 2 of 2, leaving to the main menu and a dropped
  connection). Leaving deletes the temporary copies (`ReleaseCharacter`; the staged and placed-by-host NPCs here: the
  speaker's process freed, its handle still valid for a while), the
  dialogue service stops at once (`DialogueService::OnUpdate` returns offline, so `ClearOrphaned` never runs), and
  `SpeakerUpdate::Skipped` skips only in a session: the next 35289 ran 37541 on no process (fault in 39373, printed
  39372+0x40). `GuestDialogue::OnLeft` now clears the conversation (35274) when the guest leaves: every NPC a guest
  talks to is a copy. GameTests "A guest leaving the session mid-conversation ends its game's conversation..." (the
  fake counts `UpdateInDialogue` on a speaker without a process, `FakeDialogue::EngineFrame`).
- **The host cannot save with its dialogue menu open** (measured 2 of 2; read: 82077's check; inferred: the Dialogue
  Menu lacks `kAllowSaving`, its flags not read). A guest joining from the main menu then waits for the host's save:
  after ten failed tries (a working save takes two) the host tells it (`NotifySaveWaiting`, again every 600 tries), its
  join panel says why and its own 30 s wait starts over; the host gives up after 180 s (`HostSaveTransfer::kSaveSeconds`).
  Before (2026-11-24, 2 of 2) the guest gave up after 30 s with `transfer_failed`. GameTests "A join while the host's
  game cannot save waits...", HostAuthorityTests "A joining game waiting for a save the host's game cannot make yet...".
- **Closing the host's menu stops the NPC's line** (measured): 35274's path from the menu's close ends it, so no line
  plays on after a close.
- **The playtest's layered voices were the guest's, and are fixed** (bug 3: Fabien, the guest, left Lucan's
  conversation during the claw quest and talked to him again, 2026-10-31). That build replayed the NPC's last line on
  every menu opening (`ReplayGreeting`), over the copy's line; since 0d64013e (2026-11-17) only a menu the guest's own
  ask opened replays it ("The copy's voice", above; GameTests "A player joining while the NPC answers hears its line once"). Measured again on dev
  with a log line per voice start (actor and file, `Voice:`): a guest leaving the menu mid-answer and talking again,
  near and after moving 1,500 units off, gets each of the host's lines once; its rejoin stops the copy's current line
  (`SaySelected` 35283 on the copy) until the next one. The host's engine calls `Actor::SpeakSound` twice per response,
  about 20 ms apart (both the host's and the copy's logs), with one sound each (the voice handle's ids rise by one per
  response); each relay stops the copy's line before its own.

## The host talking to an NPC saying a guest's goodbye (1.7.104, 2026-11-27)

Playtest 2026-11-26: the guest handed Lucan the golden claw, the host pressed E on Lucan, and the guest's conversation
stopped. Read in IDA (commented there), measured on the duo (`dialogue-host-talks-during-guest-turn-in`):

| ID | RVA | Name (ours) | What |
|---|---|---|---|
| 24715 | 0x3c05c0 | `TESNPC::Activate` | The player's talk: on the manager's `lastSpeaker` (+0x6C) with no dialogue target in its process, reopens the menu (`menuOpen` +0xB1, 52853); else, unless the target is the active `speaker` (+0x68, 35288), starts one (37200). `HookNpcActivate` runs our join, on +0x68, before either |
| 35288 | 0x5f06c0 | `MenuTopicManager::GetSpeaker` (ours) | The active speaker (+0x68) as a reference |
| 35283 | 0x5efb90 | `SaySelected` | `forceGoodbye` (+0xB2) = the picked info's Goodbye flag (+0x3C & 1), at the pick (0x1405efcb8) |
| 35285 | 0x5efe90 | `Advance` | At the line's end: `forceGoodbye` or an end info sets `shutMenu` (+0xB3): the conversation ends after the line |
| 51515 | 0x92b0d0 | `DialogueMenu::PopulateTopicList` | Sets `shutMenu` on `forceGoodbye` or no option, whenever it runs |

- **The cause:** the host's E joins (`HostConversation::OnTalk`), and `DialogueBridge::ShowMenu` shows the engine's list
  (52857) mid-line. Lucan's claw answer (topic 5D46F, info 5D471, a line's choice) is a goodbye, so the menu's fill
  (51515) found `forceGoodbye` and shut the conversation 94 ms after the press (measured), not at the line's end. The
  host's engine ending it ends it for everyone (`HostConversation::OnUpdate`). The quest still reached stage 100.
- **Now:** the host's talk does nothing while the speaker says a goodbye (`IDialogueBridge::IsSayingGoodbye`, the flag);
  that a single player's press on a busy NPC does nothing is inferred, not measured. The line ends the conversation for everyone at its end, as in single player.
  GameTests "The host talking to an NPC saying a guest's goodbye..." (the fake keeps a voiced goodbye until its line ends
  and ends a menu shown meanwhile, as 51515).

## A menu joining mid-answer, and the replayed greeting (2026-11-24)

Read in the SWF's source (`reference/plugins/skyrimui/src/dialoguemenu/DialogueMenu.as`): `onCancelPress` (Tab, Esc)
only calls `SkipText` in `SHOW_GREETING` (eMenuState 0) and closes the menu (`StartHideMenu`) in every other state;
`DoShowDialogueList` shows the list from `TOPIC_CLICKED` (2) or a greeting with entries.

- **A guest talking again while the NPC answers** got a menu in `SHOW_GREETING` for the rest of the answer
  (`dialogue-guest-rejoins-quickly`, 1 of 1): its join starts its engine's conversation on the copy, whose greeting
  does not end while the copy voices the host's answer (inferred). Tab there skipped the line, and a guest's skip goes
  to the host, so it skipped the NPC's line for everyone. `DialogueBridge::ShowPicked` now takes a menu in
  `SHOW_GREETING` to `TOPIC_CLICKED` with the pick shown (`DialogueMenuPolicy::PickedDisplay::FromGreeting`: the list
  holder and its copy visible, as `ShowDialogueList` with its copy), the state every other menu is in while the NPC
  answers; Tab then closes it and the next list shows as after a pick. It also plays the holder's `topicClicked` frame
  and draws the never-filled list empty (`TopicList.InvalidateData`): without them the menu showed the SWF's
  placeholder rows ("Topic", "Selected Topic") over the pick (duo screenshot). Its subtitle was its own engine's
  greeting text: the menu now shows the answer's last relayed subtitle on the copy (`GuestDialogue::OnUpdate`, no
  voice). Checked by screenshot on the duo: the rejoined menu matches a menu that stayed (the pick, the answer's text).
  GameTests "A guest that talks again while the NPC answers leaves with Tab..." (the fake's menu has the greeting
  state, `FakeDialogue::MenuState`; the fake records subtitles).
- **A guest's own ask replayed the NPC's answer** (the playtest's layered voices, reproduced on the duo): the opening
  menu silences the copy, so a menu the guest's own ask opened says the host's greeting again (`ReplayGreeting`, the
  last relayed line within 3 s). A guest alone in the conversation that leaves mid-answer ends it, the NPC finishes his
  line (`EndDialogue` 35294 keeps a talking speaker's), and its talking again at once starts one in which he says no
  greeting (35282 during his line: "A start during the NPC's last line"): the last relayed line was his answer, and the
  replay layered it over the copy still saying it. Measured, `dialogue-guest-talks-again-after-leaving` without the fix
  2 of 2: Andurs's `..._000D3D5E_1` relayed at :37.7, the guest's new menu at :39.06 replayed it ("the NPC's last line
  again"); with the fix 2 of 2 pass. The walker found the same through another start (seed 1: the host's player clicked
  before its game knew the conversation). Only a line of the greeting info the host names is replayed
  now, by its voice file (`VoiceFiles::IsLineOf`). Read in IDA, `TESTopicInfo__BuildVoiceFilePath` (25502, ours):
  the file is the info that owns the audio's (a shared response's `dataInfo` +0x28, else the info), under
  `Data\Sound\Voice\<that info's plugin file name>\<voice type>\<quest>_<topic>_<id %08X>_<response>`, the id its
  form id masked 0xFFF for a light plugin (`TESFile::IsESL` 14002), else 0xFFFFFF (Andurs's greeting
  `Skyrim.esm\...\..._000D79A5_1.wav`). `IDialogueBridge::GetVoiceSource` gives the owner and its plugin
  (`TESForm::sourceFiles` +0x08, the first file as `TESForm::GetFile` 14621 with 0; `TESFile::fileName` +0x58); a
  light plugin's forms load at 0xFE. Its subtitle goes with it (`SubtitleEvent::TopicFormID` is Fallout 4's, 0 in
  Skyrim). The mid-answer subtitle is the NPC's own, relayed after the latest pick.

## The speaker dies or fights (1.7.104, 2026-11-24)

Read in IDA: `Actor::UpdateInDialogue` (37541) ends the conversation each frame (0x14068d39a, `EndDialogue` 35294)
when the speaker has no process, its process byte +0x137 is set, `MenuTopicManager` +0xB3 is set, or the process
float `AIProcess__GetMiddleHighFloat340` (ours, 0x1406F35B0: middle-high data +0x340) is below 0 without +0xB5. `EndDialogue`'s other callers: `UpdateSoundCallBack`, the manager's
`PositionPlayerEvent` sink (the player teleported), `StartDialogue`, `Actor::EndInterruptPackage`, and
`AIProcess::ConfrontAlarmTarget`. No caller is a death or combat path itself.

Measured on the duo (Andurs, both players in the conversation, the host's console):

- **Killed mid-answer** (`kill`): the host's engine ended the conversation 50 ms later ("the host's engine ended
  conversation"), after a last line of his; every menu closed.
- **A fight started** (`startcombat` on the guest's character): the conversation ended in the frame his combat state
  turned on; every menu closed.

Which of the end conditions death and combat set is not read (inferred: through the process). `DialogueBridge::Start`
already refuses a dead or fighting actor. The fake engine ends its conversation on a dead or fighting speaker
(`FakeDialogue::EngineFrame`), the dialogue walker kills or provokes the NPC mid-conversation.

## Building options (2026-10-18)

For per-player options (`shared-dialogue.md`, "A peer's option on the host"). Found through Dynamic Dialogue
Replacer (`reference/plugins/Dynamic-Dialogue-Replacer`, `src/Hooks/Hooks.cpp`), which hooks the two calls to
`AddTopic` to hide, replace or add topics while the engine builds the list. Checked in IDA on 1.6.1170.

| ID | RVA | Name (ours) | What |
|---|---|---|---|
| 35303 | 0x5e28e0 | `MenuTopicManager::AddTopic` | `(manager, topic, parent info, front)`: picks the topic's info whose conditions pass for the speaker and the player (`TESTopic` 25544), builds its option (35254), sets its `currentResponse` (+0x40) to its first response (+0x18), drops it without responses or when the list has it already, then links it in the list (at the front, or at the end while 35287 builds) |
| 35287 | 0x5e1830 | list build | The picked option (`selectedResponseNode`, else `lastSelectedDialogue` +0x38) with choices (its byte +0x10, unless +0x48): `rootTopicInfo` (+0x30) becomes its info and the list its choices (`sub_1403ED950`); otherwise `rootTopicInfo` is null and the list the speaker's topics (35276). `AddTopic` for each. Runs again after a line, so options added from outside are gone after it |
| 35285 | 0x5e1310 | advance | Plays the picked info's next response; with none left, builds the list (35287), shows it (52857 with `rootTopicInfo != null`, so a choice list slides in) and sends voice ready (52858). So the engine's next list comes once the NPC has answered. Keeps its own copy of the picked option in `lastSelectedDialogue` (+0x38) |
| 35254 | 0x5debb0 | `Dialogue` constructor | `(dialogue, quest, topic, info, speaker, flag)`: the topic's text (or the info's override), `parentQuest`, `parentTopic` (+0x38, and +0x50), `parentTopicInfo` (+0x30), and a `DialogueResponse` (35249) for each of the info's responses with the speaker's voice. Leaves `currentResponse` null. No conditions |
| 35319 | 0x5e37a0 | `Dialogue` deleting destructor | `(dialogue, free)`: its responses, then the 0x58 bytes when `free`. Not every option dies here: the list clear (35275) frees them inline |
| 35318 | 0x5e3710 | list node delete | Deletes a node and every node after it: unlink first |

**`SaySelected` (35283) says only an option's `currentResponse`:** an option built with the constructor alone
says nothing, and the list is built again at once. `MenuTopicManager::BuildOption` sets it as `AddTopic` does.
Nodes past the list's head are 16 bytes on the game's heap (`Memory::Allocate`), as the engine's.

**Setting the whole list** (2026-10-19, `MenuTopicManager::SetOptions`): the option nodes are freed and the list
chained again (the head is the list's own: cleared, never freed), the options left out destroyed;
`selectedResponseNode` moves with its option (35285 reads it, null is fine: it says from
its own copy at +0x38). With `skipHeadResponse` the head node is the greeting, never touched. A peer's menu shows
its lines for the host's topics this way; a list changed with the menu open is redrawn with 52857 (the fill, 51515), and a peer's
menu then gets voice ready (52858) so the SWF takes a pick 750 ms later, as after a line.

**A topic's line for a player** (2026-10-19, `DialogueBridge::GetLine`): `TESTopic` 25544 (0x3e82f0)
`(topic, bool* out, speaker, player, bool, prevTopic, history)`, as `AddTopic` calls it with `(…, false, prev, null)`.
It needs the topic's quest running (`TESQuest::IsRunning`: enabled, not waiting on a stage) with its dialogue
conditions passing, skips lines said within their reset
hours, tests each line's conditions (`TESTopicInfo` 25615 with the speaker and the player) and returns the first
that passes, or a random one of those passing for a random topic. A peer calls it with its copy as the speaker:
no conversation needs to run there. `TESTopicInfo` (+0x20 `parentTopic`, +0x3A `saidOnce`, +0x3C flags with
`kSayOnce` 1<<2) tells the host whether a line is the topic's and still sayable.

**Showing a pick from elsewhere** (`DialogueBridge::ShowPicked`, dropped 2026-10-19; no engine path exists, the
picked state is the SWF's answer to its own click): `Invoke("_root.DialogueMenu_mc.onSelectionClick")`
after setting the highlight plays the SWF's own click (state `TOPIC_CLICKED`, the picked text kept, the list
hidden); its `GameDelegate.call("TopicClicked")` comes back synchronously into our `TopicClicked` hook, which skips
it then. The engine's next list (52857) shows the list again, as after a click.

**Where the picked line is drawn** (2026-11-18, read in `DialogueMenu.as`, skyrimui; measured on the duo):
`onSelectionClick` scrolls the picked row to the centre (`RestoreScrollPosition`), plays `topicClicked` (the list
fades), shows `TextCopy_mc` with the row's text and puts its field at
`6.25 - (TextCopy_mc._y - List_mc._y - Entry4._y)`, over the centre row. Measured: 430, 270 and 160, so 6.25, the
field's own value, before any click; `ShowPicked`'s copy lands on the centre row without setting it. 52857 only
queues the menu's show-list message (`abNewList` at +0x20); `DoShowDialogueList` keeps the copy visible while a new
list slides in after a click.

**Speech checks in Skyrim.esm** (2026-10-19, read from the plugin): persuade lines test `GetActorValue` (14)
Speech ≥ a global (`SpeechEasy`…`SpeechVeryHard`) on the player, OR'd with `GetEquipped` of the Amulet of
Articulation list; the Persuasion perk sets a quest stage that lowers the globals. Intimidate lines test
`GetIntimidateSuccess` (655, `Actor::WillIntimidateSucceed` 37500: the player's Speech against the NPC's, times
the player's level, perk entry 43). Bribe lines test `GetBribeSuccess` (654). Trainers' "train me" tests the
base Speech (`GetBaseActorValue` 277). Since 2026-10-28 all of these are judged on the host's game for the picker's
character (shared-dialogue.md, "The rule"); intimidate and bribe read `g_thePlayer` inside the engine, so they are
worked out for the character (below, "Judging a line for another player").

**`TESContainer::GetItemCount` (14529) is `(container, item)`.** The inherited wrapper passed no item and read
garbage (the host's gold as -140); fixed 2026-10-18. Its one caller is the harness `item_count`.

The info being said is `MenuTopicManager::currentTopicInfo` (+0x70) while the line plays; `lastTopicInfo`
(+0x78) is not the last line of this conversation (it still held another NPC's info).

## Loose ends (2026-10-19)

Checked in IDA on 1.6.1170 for the open items of `shared-dialogue.md`.

| ID | RVA | Name (ours) | What |
|---|---|---|---|
| 55582 | 0xa127a0 | `Game.ShowTrainingMenu` (Papyrus native) | Calls 52942 with its actor argument, nothing else |
| 52942 | 0x97ae20 | open training | `(Actor* trainer)`: queues the Training Menu's show (`InterfaceStrings`+0x170, kShow) with a `UIMessageDataPtr<Actor>`; its only caller is 55582. Not hooked since 2026-10-22: a guest's pick runs `Game.ShowTrainingMenu` on that guest's game (`papyrus-guest-scripts.md`, natives on the player) |
| 40694 | 0x7499c0 | `PlayerCharacter::SaidRecently` (ours) | `(player, info)`: the info's form id in the player's map at +0x5D8 (its reset not over). `TESTopic` 25544 skips an info with `timeUntilReset` and this true |
| 40692 | 0x749670 | `PlayerCharacter::RememberSaid` (ours) | `(player, info)`: adds the info with the calendar's time to that map; from `TESTopicInfo::Begin` 25616. Peers call it for each line picked, so their menus skip it as the host's does |
| 37266 | 0x662a90 | `Actor::IsTalking` | Voice flags (+0xE8 & 0x180) or its voice timer (+0x110) |

- **What ends a conversation.** `Actor::UpdateInDialogue` (37541) calls 35294 when the speaker has no AI process
  (then faults on it: [copy-lifecycle.md](copy-lifecycle.md), hooked), on `shutMenu`, or when a dialogue timer runs out without `waitingToAdvance`: no distance rule (the
  host held one at 4000 units). Travel ends it through the `PositionPlayerEvent` sink. A party travelling ends
  the host's and closes every peer's menu (`dialogue-ends-on-travel`).
- **A speaker deleted mid-conversation** leaves the conversation stuck: 35294 does nothing without a speaker
  (`speaker` handle invalid), so 35274 never runs and `menuOpen` stays set, and the game starts no conversation
  again (activating an NPC does nothing). A copy is deleted that way when its NPC is removed or left behind on
  travel. `DialogueBridge::ClearOrphaned` calls 35274 then (`dialogue-npc-removed-mid-conversation` (now `placed-speaker-deleted-mid-conversation`) fails without it), and for a speaker
  with a valid handle and no process, a placed one marked deleted ([copy-lifecycle.md](copy-lifecycle.md)).
- **`StartDialogue` (35282) returns true exactly when it asks for the menu** (52853), so a peer's start that
  returns true always has its menu queued.
- **A start from code has no combat check:** `SetDialogueWithPlayer` (37200) on an NPC in combat starts it
  (activating it does not); `DialogueBridge::Start` refuses fighting or dead actors itself. The host's player in
  a menu, in combat or on the map does not stop a hidden start (tried: inventory, map, a fight).
- **A peer's own list after the copy's line.** The copy says the host's lines; when one ends, the peer's engine
  advances its own conversation (35285): builds its own list (35287) and shows it (52857). Shown while the host's
  NPC still answered a longer line, it offered the peer's root topics, pickable (Andurs, 26 s). The show is held
  until the next step's list comes.
- **`PlayerCharacter` +0x938 `skillTrainingsThisLevel`:** `TrainingMenu::Train` compares it with
  `iTrainingNumAllowedPerLevel` and increments it (CommonLibSSE-NG's `INFO_RUNTIME_DATA` at 0x8D8 + 0x60).
- **The training menu opens over the dialogue menu** as the trainer's answer ends. Tab then closes the training menu
  alone: the conversation shows its list again and takes a second Tab. The same with a guest and without a session
  (Faendal, 2026-12-23).
- **Force greets** reach 37200 with `forceGreet` set, through the same start filter: the harness's `force_greet`
  calls it as a ForceGreet package ends. Copies run no AI, so the host's game opens the greeting for everyone.
- **A line's choices** are kept per info in a global map: 25659 (0x3ed950) `(info)` returns its
  `BSSimpleList<TESTopic*>`; the list build (35287) reads it for `rootTopicInfo` and `AddTopic`s each, so a choice
  the player gets no line for is simply missing. `TESTopic` +0x48 `topicInfos`, +0x50 `numTopicInfos`.
- **`Dialogue` +0x4A:** set, the menu's fill (51515) does not list the option but `35267(manager, false)` still
  counts it, so a list of only such options does not end the conversation. The fill itself ends a conversation
  whose list shows nothing (an open menu ended at once on one), so the host's game closes its menu instead of
  filling it when it holds choices.
- **Said lines.** `TESTopicInfo::Begin` (25616) sets +0x3A (`saidOnce`) and the change flag 0x80000000 on every
  line but a refusal (flags 0x10), and 40692 for one with reset hours. `TESTopicInfo` 25615 (the conditions)
  fails a say-once line (flags 0x4) with +0x3A set, so its topic offers its next line (Onmund's greetings, Hulda's
  College lines are say-once pairs).

## Judging a line for another player (2026-10-28)

For each player's own list (`shared-dialogue.md`, "The rule"). Checked in IDA on 1.6.1170.

| ID | RVA | Name (ours) | What |
|---|---|---|---|
| 35303 | 0x5e28e0 | `MenuTopicManager::AddTopic` | At +0x88 `mov r9, g_thePlayer; call 25544`: the player is an argument. Writes only `blockingBranches`' flag (+0xB0) on the manager besides the list. Called from 35287 (choices, the exclusive branch's topic), 35297 (a topic said now, front) and the speaker topics' visitors (35304, 0x1405E2860: one rumor per list, +0xB4) |
| 25544 | 0x3e82f0 | `TESTopic` line lookup | Builds the quest's dialogue params with the speaker and the given player (`sub_14049F130`), tests each line with 25615 `(info, out, speaker, player)`; its reset-hours check (40694) reads `g_thePlayer` (the party's history) |
| 35287 | 0x5e1830 | list build | Hooked: each other player's character gets its list from the same AddTopic calls (`DialogueBridge::HookBuildList`). The speaker's topics are sorted by 35276 (35327 with 35280) |
| 35276 | 0x5e0190 | speaker's topics | Visits the blocking branches (+0x80), and the top-level ones (+0x98) only when no blocking topic was added (+0xB0); sets the speaker's exclusive branch (vfunc 0x4E) for a blocking one |
| 37500 | 0x675b10 | `Actor::WillIntimidateSucceed` | `(npc)`: the player's Speech (`g_thePlayer` AV 17) over the NPC's, `fIntimidateSpeechcraftCurve`, times the player's level, perk entry 43 (`ApplyPerkEntries` 23526); against the NPC's level times `fIntimidateConfidenceMult*` by its confidence (`TESAIForm` 14457) |
| 37499 / 37498 | 0x6759a0 / 0x675810 | bribe amount / success | Both levels, the Speech gap, `fBribe*`, perk entry 46 on `g_thePlayer`; success: the player's gold covers it |

The game settings (Address Library IDs of their `Setting` objects): `fIntimidateSpeechcraftCurve` 370633, the confidence
multipliers 370636 to 370648 (cowardly to foolhardy), `fBribeMoralityMult` 370630, `fBribeNPCLevelMult` 370618,
`fBribeSpeechcraftMult` 370627, `fBribeCostCurve` 370624, `fBribeScale` 370621.

In vanilla's 15,449 menu-topic lines (Skyrim.esm and the DLC): 1,301 test a condition run on PlayerRef, 617 the
target (the player argument), 457 a PlayerRef parameter, 373 a `GetPC*` function, 65 intimidate and 57 bribe.

## A quest's lines exist only once it starts (2026-10-30)

Found by `party-buys-house-guest`: the guest's menu dropped HousePurchase's line ("option A7B19 (info A7B31) cannot be
shown here"). The guest's game had no form `A7B31` at all; the host's had it only after `startquest`.

| ID | What |
|---|---|
| 25086 | `TESQuest` load dialogue: unless the quest starts with the game (flags `0x10`), gathers its topics (25085) and reads each one's lines from every loaded plugin (`TESTopic` 25519). Run when the quest starts (`QueuedPromoteQuestTask`) |
| 25519 | `TESTopic`: seeks its group in a plugin and makes its `INFO` forms; a topic already read this session is skipped |
| 25626 | `TESTopicInfo::GetResponseList`: a line's responses, read from its record (`fileOffset` +0x40) on demand, following `dataInfo` to the line whose data it shares |
| 35254 | The Dialogue option's constructor keeps a response only if its text (+0x28) is not empty (`sub_140208380`) |

A guest's quest is started by sync (`GuestEngine::ApplyQuest` sets its flags, no engine start), so its lines were never
read. `ApplyQuest` now calls `TESQuest::LoadDialogue` (25086) when a quest goes from stopped to started there
(`sync/scripts/QuestStarts.h`, shared with the fake's `GuestSeams`). The fake engine knows the fact (`FakeDialogue::LineQuest`,
`FakeEngine::DialogueLoaded`): GameTests "A quest the host starts in play: its lines show on a guest's menu too" went red
on it, UnitTests `[QuestStarts]`. A stopped
quest's lines stay loaded on the guest (harmless). Harness readouts: `info_conditions` (each condition of a line judged
for a player) and `info_responses` (a line's responses as the engine loads them).

## A start that opens nothing (1.7.104, 2026-11-08)

Found by the 2026-11-08 playtest: a guest's asks went unanswered. Reproduced on the duo with Hilde in Riverwood, with no
conversation before: the guest's ask started on the host's game, nothing opened, nobody was told; the host's own talk to
her opened nothing either.

```
Actor::SetDialogueWithPlayer (37200), start
  early outs (flying mount, can't talk vfunc 0x380, furniture blocking): return false
  greeting = the actor's (Character 19519), or the force greet's info
  StartDialogue (35282): Clear (35274), say the greeting (35283), build the list (35287)
    list empty (a hello-only NPC), or a goodbye greeting: Clear again, return false, no menu asked
  StartDialogue's result only picks the cleanup path
  return true                               <- whatever 35282 answered
```

**A forced start needs an empty manager** (read 2026-12-18, 0x140672E30). With `forceGreet`, 37200 first asks 35288 for
the manager's speaker and returns false while there is one (an actor running a package of type 21 is let through). An
unforced start goes on to `StartDialogue`, which ends another speaker's conversation itself. `shutMenu` (+0xB3) leaves
the speaker until its next update, so a greeting forced on the same frame was refused and lost: a guard or a courier
could not break into a talk with somebody else (`dialogue-npc-starts`, 5 of 5). Before every
forced start the host now ends whoever is left with `EndDialogue` (35294), what `StartDialogue` does for an unforced one.

So a start is real only when the manager's speaker is the actor afterwards. An NPC with no topic that passes (Hilde,
most guards) says its hello and starts nothing, in single player too. `HostConversation::OnStart` checks the speaker after
`DialogueBridge::Start` and answers such an ask with `DialogueStartFailedRequest::NothingToSay`; the asker's chat reads
"They have nothing to say." The message box after a beggar's line in the playtest is not needed: Hilde reproduced it from
a fresh boot (the playtest's 19DD8 and 4584C, in Riften, were not looked up). GameTests "A guest talks to an NPC with nothing to say" (the fake's
`HasTopics`).

A goodbye greeting with one response stops even earlier, in `TESNPC::Activate` (24715, read in IDA): the line is said
and 37200 never runs, so a guest's activate asks the host nothing. The guest's player trespassing in an open shop picked one (crime.md, "An open shop").

## The crosshair on a seated actor (1.7.104, 2026-11-08)

Found by the 2026-11-08 playtest: the guest's crosshair never took Lucan's copy while he leaned on his counter (sit state
3), so no name and no Talk prompt.

| ID | Name (ours) | What |
|---|---|---|
| 40620 | `PlayerCharacter::PickCrosshairReference` | Calls `CrosshairPickData::Pick` with the camera's ray |
| (no ID, 0x140409fd0) | `CrosshairPickData::Pick` | A sphere cast along the ray (pick layer 44, colliding with layers 1-6, 8-10, 13-15, 17-19, 28, 30, 32, 33), then per hit: clutter-like bodies by a ray against their shape, the rest by `NiPick` on the ref's 3D and a line-of-sight ray. A layer 30 (character controller) hit is also skipped when the controller's `size` (+0x2A0) is 1 and the actor sits or sleeps (a leaning Lucan measured `size` 0) |
| 78553 | `bhkCollisionFilter::CompareFilterInfo` | Across groups, a layer 30 capsule with 0x8000 (collision off) collides only with the layers in the mask at +0x3D0: the pick (layer 44) passes a seated actor's capsule by |
| (no ID, 0x14040b1e0) | `CrosshairPickData::CanPickRef` | No display name: no; sitting in furniture with `kDisablesActivation`: no |
| 39912 | `AIProcess::SetSitSleepState` | Entering (1/5, or 0 to 3/7): 40063. Leaving: capsule filter 0x8000 cleared, the 3D's bodies back to layer 8 (33 for a race with `kAllowRagdollCollision` 0x40000) and out of the world unless `bAddBipedWhenKeyframed:HAVOK` (358838); then every graph's `ResetRagdoll` (vfunc 5) under the manager's lock (+0xA0), and the graphs attached to the cell's world again (38087) |
| 40063 | `AIProcess::EnterFurnitureCollision` | Every graph detached from the physics world (38087 with null), capsule filter 0x8000 (collision off), the actor's own 3D keyframed (36925), its bodies on layer 33 (biped, no controller) with the capsule's group (36929), added to its cell's world (36922) |
| 38087 | `IAnimationGraphManagerHolder::SetWorld` | `(holder, {world, flag})`: each graph's `SetWorld` (vfunc 4, `physicsWorld` +0x238) under the manager's lock |
| 63562 | `BShkbAnimationGraph::UpdateRagdollPrePhysics` | Nothing without a `physicsWorld`. With one and ragdoll weight above 0: adds every ragdoll body to that world, then `driveToPose` (58291) or `driveWithoutAnimation` (58292), which power the bodies (dynamic) |
| 36922, 36924, 36925, 36929 | `TaskQueueInterface::QueueAddToWorld`, `QueueRemoveFromWorld`, `QueueSetMotionType`, `QueueSetCollisionLayerAndGroup` | Tasks 18, 19, 34, 38 (`BSTaskPool` runs them on the main thread) |

A seated actor is picked only through its layer 33 bodies: 40063 turns its capsule's collision off (0x8000), which keeps
the capsule out of the pick's cast (78553), and puts the bodies in instead. Measured on the duo (Lucan leaning, `ragdoll` readout): the
host's Lucan had 18 keyframed bodies in the world; his copy on the guest had none (no AI, so 39912 never ran the
entry). Copies mirrored only the capsule's 0x8000 (`actor-movement.md`, "A copy in furniture"). Now a copy's
bodies and graphs mirror its owner's the same way: each movement snapshot carries `BodiesLayer` (the layer the owner's own
bodies are on in the world, 0 when out of it: `Actor::BodiesLayer`) and `GraphsStepPhysics` (a graph of the owner's has a
physics world: `GraphsStepPhysics` in `Havok/Ragdoll.h`), and the copy's are set to match in the engine's order (detach
the graphs before the bodies go in, as 40063; reset and attach them after the bodies leave, as 39912). No furniture rule
of ours: it follows whatever changed the owner's (furniture, `bAddBipedWhenKeyframed`, a mod), as the capsule does.

The graphs matter: with the bodies alone mirrored, the copy's graph still had the cell's world, its ragdoll driver drove
the bodies (63562), and they came out dynamic (motion 2/3), 15 to 20 units off the owner's (duo, 2026-11-09). With the
graphs detached too: 18 bodies keyframed (motion 4) within 1.6 units of the host's; Lucan moved off his counter, both
games' bodies left the world and both crosshairs still took him, now by his capsule. The harness `controller` readout shows the
controller's `size`; with the fix both games' crosshairs took the leaning Lucan, both controllers at `size` 0. GameTests "A guest's crosshair takes an NPC copy seated in its furniture" (the fake's `BodiesLayer`, `GraphsStepPhysics`, `BodiesDriven`,
`CrosshairTakes`), scenario `guest-crosshair-skips-leaning-npc`.

## A still crosshair can miss the actor it points at (1.7.104, measured 2026-12-22)

The host stood 130 units from a horse's flank with nothing moving. The ray through 90.6 units above the horse's root
read no reference for 12 s (614 reads). The rays through 85 and 95 took the horse every time (over 300 reads each), and
so did 55 to 115. The eye had just settled by 0.016 units, and the first two reads were still on the horse. Which part
of `Pick` misses is not read. A player's hand never holds one ray, so the harness looks elsewhere on the body and presses
only once the crosshair has stayed (`activate_ref`).

## No talking to players (1.7.104, 2026-11-23)

Each game's crosshair offered "Talk" over the other player's copy (measured on the duo, harness `activate_text`: both
games read `Talk\nPrisoner`). Read in IDA (journal `agent-no-talk-to-players.tsv`):

```text
TESNPC::GetActivateText 24716 (npc, ref, text)   the crosshair's prompt, first that applies:
  a pet/owned name ("%s's %s"), sAttack (40665, not read), sSearch (dead, with items),
  sRide/sSteal (CanRide 38706), sPickpocket (sneaking, race flag 0x800000),
  sTalk only if Actor::CanTalkToPlayer 37469; else no prompt (returns 0)
TESNPC::Activate 24715 (npc, ref, activator)     the player pressing E on an actor:
  dead -> ContainerMenu (search); sneaking + race flag 0x800000 -> ContainerMenu mode 2 (pickpocket)
  else talk only if activator is the player and CanTalkToPlayer 37469 -> greeting, SetDialogueWithPlayer 37200
  CanTalkToPlayer false -> returns 1, nothing done
Actor::CanTalkToPlayer 37469: ExtraCanTalkToPlayer (Papyrus AllowPCDialogue) wins, else race flag 0x200000
```

37469's only code callers are 24715 and 24716 (read in IDA; its one data xref is inferred to be its `.pdata` entry).
So `HookCanTalkToPlayer` (`DialogueBridge.cpp`) answers false for another player's character
(`IDialogueBridge::Filters::OtherPlayer`, `IActorBridge::IsOtherPlayer`; the rule `DialogueMenuPolicy::TalksToPlayer`
keeps the engine's own no): pressing E on it starts no conversation. Pressing E to search or pickpocket it was already
refused where the menu opens (`HookOpenInventory`, `ContainerMenu::OpenMenu` 51140, `ContainerOpens::Refused`).

The prompts: `PlayerCharacter::UpdateCrosshairs` (40621, read) shows nothing for a reference whose base's
`GetActivateText` returns false (empty text, the HUD message's activate flag +0x40 cleared, handle 0). So
`HookGetActivateText` (`Actor.cpp`) returns false for another player's character before the engine runs
(`ActivatePrompts::Offered`): no Talk, Search or Pickpocket over a player, no name either. A player is no horse, so the
Ride prompt never applied. Since 2026-11-27 a dead player's body shows "Disrespect" and its name instead
(`ActivatePrompts::OffersDisrespect`): holding E drags it (`physics.md`, "Dragging a corpse"); a tap still opens nothing.

Measured on the duo (2026-11-23, QASmoke): before, both games read `Talk\nPrisoner` over the other player, and a sneaking
guest read `Pickpocket\nPrisoner` over the host's copy; pressing E (standing) opened nothing and sent no ask. After the
Talk fix alone the Pickpocket prompt stayed (scenario `no-prompt-over-players` failed on it); with the prompt hook it
passes. The Search prompt over a dead player is not measured (the fake's flow covers it). UnitTests `TalksToPlayer`,
`ActivatePrompts`; GameTests "A player's character offers no prompt to the other players, on every game" (the fake's
`CanTalkToPlayer`, `ActivateText`), scenario `no-prompt-over-players` (verb `expect_prompt_lacks`).

## Invisible Continue lines and hidden choices (1.7.104, 2026-11-27)

Found by the 2026-11-27 playtest: the courier ran up to the party and every menu offered one option, "(Invisible Continues
Linked to Self)", the editor text of `WICourierDeliveries`. Read in IDA (1.7.104) and in Skyrim.esm; reproduced on the
duo; checked by GameTests "A courier's force greet continues on its own".

The courier's data (Skyrim.esm, `WICourier` 39F82): his force greet line `WICourierTopic` 39F79 has flags 0x40, its one
choice `WICourierDeliveries` 39F6C, whose lines (one per delivery, 0x40 too, choices: their own topic) end on a goodbye
(39F81, flags 0x1). All three topics are in `WiCourierMainBranch` 39FBF, a blocking branch (DNAM 2).

```text
StartDialogue 35282 (greeting info)
  BuildList 35287: the greeting's choices -> [WICourierDeliveries]
  show menu; greeting topic in a blocking/exclusive branch (25552, branch flags & 6)? no list shown (no 52857)
Advance 35285, the said line's responses done
  said info (lastSelectedDialogue +0x38 -> info) flags 0x40 "Invisible Continue":
    BuildList 35287, the first option selected (head and subtype-1 topics skipped), SaySelected 35283: no list shown
  else: forceGoodbye or a goodbye info (0x1) -> shutMenu; else BuildList + show (52857) + voice ready (52858)
```

- `TESTopicInfo` flags (+0x3C): 0x40 is xEdit's "Invisible Continue" (CommonLibSSE-NG's `kEndRunningScene` is wrong
  there), 0x100 "Walk Away Invisible in Menu".
- The other hidden case: the list build (35287, read) sets an option's `hidden` (+0x4A) when it is the said line's walk-away
  topic (INFO `TWAT`, the global map read by 35321, which EndDialogue says when a choices list is left) and the line has
  0x100. The only writes to +0x4A in the dialogue code (0x1405D0000 to 0x140610000 scanned in IDA): this one, and
  clears in the `Dialogue` constructors (35254, and the empty one 35253). Our party lists do not carry it yet: no
  playtest has met it (190 vanilla lines have 0x100, the Civil War finale and bounty collectors among them).
- Starting `WICourier` takes the Story Manager: its Location alias comes from a Change Location event (node
  `WICourierNodeSharesEvent` 39FBD: `WIEventsEnabled` and `WICourierItemCount` ≥ 1, a habitation, not a dwelling), and
  its lines exist only once it runs (25086, above). `startquest WICourier` fails to fill the alias.

Our bug: the host sent every start's list as its step (`HostConversation::OnOpen` → `SendOptions`) and every menu,
the host's own too, refilled with it (`DialogueService::ShowPartyList`), while the host's engine said the deliveries
itself. At the open the host now sends no list while the said line continues invisibly (`IDialogueBridge::IsContinued`,
the check Advance makes, `DialogueMenuPolicy::OffersList`), and a guest's skip then moves the line on as the host's own
would. A list the engine does show is always sent: a flagged greeting outside a blocking branch (Barbas's
`DA03BarbasGreet` 1C4D9: 35282 shows it during the greeting, read at 0x5EFB45-0x5EFB5E) and Advance's fallback when no
choice can be said (0x5F0164 to the build and show at 0x5F01BD). Measured on the duo: before,
both menus offered the continue topic; after, neither did, and the courier's lines ended the conversation for both.
GameTests "A courier's force greet continues on its own: no menu offers its hidden next line" (a self-linked delivery,
then the goodbye; a guest's skip) and "A greeting that continues on its own but shows its list" (the fake's
`InvisibleContinue`, `Goodbyes`, `GreetingBlocks`), UnitTests `OffersList`, verb `expect_no_list_offered` (with the
goodbye 39F81 as its milestone).

## A goodbye with an end script, and a press after a line's end (1.7.104, 2026-11-29)

Bug "A guest's recruitment stalls": a guest picks "Follow me. I need your help." (`DialogueFavorGenericFollowBranchTopic`
B0EE6, info B0EE9) on a placed Lydia. The line's data (Skyrim.esm, read): INFO flags (ENAM) 0x1, a goodbye; one
fragment, `TIF__000B0EE9.Fragment_0`, flags 0x02, the end only (`pDialogueFollower.SetFollower(akSpeaker)`).

Read in IDA (named and commented there):

| ID | RVA | Name (ours) | What |
|---|---|---|---|
| 35284 | 0x5efdf0 | `MenuTopicManager::EndResponse` | The response done: the option's next one, else `canSkip` (+0xBA) = 0, then the info's end (25616 stage 1, its end fragment queued on the VM) |
| 25644 | 0x3f4550 | `TopicResultCallBack` | The VM's callback once the info's fragment returns: 19522 |
| 19522 | 0x2e0620 | `MenuTopicManager::OnLineScriptDone` | With `waitingToAdvance` (+0xB5): `canSkip` = 1 and `advanceRequested` (+0xB6) = 1. Also called directly by 35284 and 35294 when no info end is sent |
| 35289 | 0x5f0730 | `MenuTopicManager::Update` | Advance (35285) only with `advanceRequested` (+0xB6) and `canSkip`; else logs " %s is not being allowed to advance the menu waiting for the script run results" |
| 35285 | 0x5efe90 | `Advance` | `forceGoodbye` or a goodbye info: `shutMenu`, the conversation ends |

```text
line ends -> EndResponse 35284: canSkip = 0, info end (25616 stage 1) -> VM runs the end fragment
  fragment returns -> TopicResultCallBack 25644 -> OnLineScriptDone 19522: canSkip = 1
  next Update 35289 -> Advance 35285 -> goodbye: shutMenu -> the host's engine ends it (HostConversation::OnUpdate)
```

So a goodbye with an end script ends only once its script has returned (read): a script that never returns would hold
the conversation open, in single player too (inferred from the code, not measured). The entry's stall (2026-11-07: the
pick logged, then nothing, Lydia in the follower slot later) fits a fragment that ran `ForceRefTo` and did not return
(inferred); that Lydia still read `ai.talking` (37266 reads her voice flags and voice timer) this path does not explain; on 2026-11-29 dev it did not come back: 18 of 18 guest picks of B0EE9 on the duo
ended the conversation 2.1 s after the pick, `Followers: ... follows` 4 ms before the end (measured).

**What failed the scenario since** (measured, 4 of 10 rounds of `follower-guest-recruits`, "vanilla recruitment fills the
shared follower alias"): no pick reached the host. The guest's menu shows the party's list during the copy's greeting
(state 1, `bAllowProgress` set by the greeting's voice ready). When the copy's greeting ends on the guest's game, the
SWF's `bAllowProgress` drops to 0 on the same read as `Actor::IsTalking` (37266) turns false, and comes back 43 frames
(750 ms) later (measured); the harness's E came 732 ms after: swallowed. That the drop is
a voice ready (`DialogueMenu.as` `OnVoiceReady` clears it for 750 ms) is inferred from the timing: which engine call
locks it on a copy is not read (the copy's line end gets no
`TopicResultCallBack`: our 25616 hook skips a copy's line; `current_info` stays 0 on the guest). A player's press in those
750 ms is dropped as in single player, where the list shows at the line's end with its voice ready. The harness's
`menu_takes_pick` now also waits for the speaker to voice no line on that game (`dialogue` readout `speaker_talking`):
10 of 10 rounds then recruited, and the recorded `guest-recruits-lydia` (now `follower-guest-recruits`) 3 of 3.
A first try keyed on `current_info` and `canSkip` made it worse (8 of 10 swallowed: neither moves on a guest).
GameTests "A guest's goodbye with an end script (Follow me): the conversation ends once its script returns, for everyone"
(the fake's `EndScripts`, `ScriptReturns`): the fragment runs for the picker's character, every menu stays until it returns.

## A held list's voice ready (1.7.104, 2026-12-04)

Bugs "The guest's menu never takes a pick" (`follower-hireling`, `dialogue-question-answered-by-who-can`, each failing
alone on the duo).

Read in the vanilla SWF (`interface\dialoguemenu.swf` from `Skyrim - Interface.bsa`, decompiled with JPEXS ffdec):
`bAllowProgress` gates every press (`onItemSelect`, `SkipText`).

- It starts false in a new menu (the constructor), with `iAllowProgressTimerID` undefined.
- A voice ready (52858 -> `NotifyVoiceReady` -> `OnVoiceReady` -> `StartProgressTimer`) sets it false, clears the
  interval and starts a new one: `setInterval(SetAllowProgress, ALLOW_PROGRESS_DELAY)`, 750 ms, into
  `iAllowProgressTimerID`. `SetAllowProgress` clears the interval (the id stays) and sets it true.
- A press while it is true sets it false: in `TOPIC_LIST_SHOWN` through `onSelectionClick` -> `TopicClicked` (51509),
  in `TOPIC_CLICKED` or `SHOW_GREETING` through `SkipText` (51508), in `TRANSITIONING` with no call (a show's own
  voice ready locks the menu through its slide-in).

Read in IDA (comments there): who sends voice ready, and where.

| ID | Where | Voice ready |
|---|---|---|
| 35285 `Advance` | 0x1405f01d2 | right after its show (52857 at 0x1405f01cd, the next instruction) |
| 35290 `SkipLine` | 0x1405f0988 | right after its show (52857 at 0x1405f0983) |
| 35282 `StartDialogue` | 0x1405efb3b, 0x1405efb68 | none with a greeting's text (the greeting's comes from `UpdateInDialogue` 37541 once voiced); before its show without text; after it only for a noAdvance start |
| 37541 `UpdateInDialogue` | 0x14068d084 | once a line has its voice, or `SpeakSound` returned -1 (a copy's refused line: at once) |

```text
guest's engine ends a line (35285): show (52857) -> our hook: held, or skipped (menu shows the party's already)
                                     voice ready (52858) -> SWF: no pick for 750 ms, nothing new on screen
party's list arrives: DialogueBridge::ShowList releases the held show (52857 through the trampoline): no voice ready
```

Measured on the duo (guest logs, harness `dialogue` readout):

- **`dialogue-question-answered-by-who-can`:** the guest's engine ended its copy's refused line 128 ms before the
  harness's E (`the menu shows the party's already`, then `Accept` with no `the menu's click`): the skipped show's voice
  ready locked the SWF, as a press within 750 ms of a line's end does in single player, but with no list change.
- **`follower-hireling`:** the copy's greeting was refused (`SpeakSound` -1, so `UpdateInDialogue` sent voice ready)
  in the frame the menu's show was queued; the list held for the party's showed 27 ms later with no voice ready, and
  no key was pressed. The SWF read `allow_progress 0` 10 s on: no voice ready reached `OnVoiceReady`. Why the
  greeting's did not is not read (inferred: queued before the new movie's `InitExtensions` registered its
  `GameDelegate` callbacks); in `follower-guest-recruits` it did arm the SWF.

The fix (`DialogueMenuPolicy::PassesVoiceReady`, `VoiceReadyAfterShow`): Advance's and SkipLine's voice-ready calls
(+0x342 and +0x168, the same on 1.6.1170) are swapped, and the voice ready after a show the list hook held or skipped
is dropped unless the menu waits for one. The SWF's lock (`PickLockOf`) is read from `bAllowProgress` (true: open),
`iAllowProgressTimerID` (undefined: never armed) and the bridge's `TopicClicked`/`SkipText` since our last voice ready
(spent by a pick; else the 750 ms run). A running lock is not restarted. The held show's release sends a voice ready
itself, as `RefillMenu` does. A guest's menu so
locks for 750 ms only when its list changes, as single player's does. GameTests "A guest's menu takes a pick once the
party's list shows, though its copy's greeting armed nothing" and "A guest's engine ending its copy's line leaves the
party's list taking picks", "A guest's engine ending its copy's line during the menu's lock leaves the lock's end
where it was" (the fake's `VoiceReadyLockMs`, `GreetingArms`).

## A random topic's other line after the greeting (1.7.104, 2026-12-06)

Gate flow `dialogue-guest-barter-return-accepts-choice` (2 of 3 in the 2026-12-06 audit): the guest's E landed 170 ms
after its menu "refills with the party's list (no pick for 750 ms)", and barter never opened.

Read in IDA: `Advance` 35285 (comments there), at the end of a line with nothing left to say, builds the list again
(35287), shows it (52857) and sends voice ready (52858). A greeting's end is one.

Measured on the duo (host and guest logs, a passing round):

```text
host:  guest's ask -> Belethor greets (6.8 s line), step 1: 3 options sent
       greeting ends: Advance builds again, step 1: 3 options sent, the barter topic 7F6BB now line A963D
guest: the menu showed 7F6BB with line A963E; same topics, same texts, another line
       -> ReplaceOptions: changed -> RefillMenu -> voice ready -> no pick for 750 ms, nothing new on screen
```

A random topic (7F6BB "What have you got for sale?": lines A963D, A963E, 806A4) can roll another line at each build:
the list build (35287) adds each topic through `AddTopic` (35303), which takes its line from `TESTopic` 25544, a random
one of those passing for a random topic (read, "A topic's line for a player" above; that this roll is what changed here
is inferred from the two lines measured). The next round's build happened to roll the same line ("the party's list
again, as the menu shows it: not refilled").

What the menu draws of a row (read): 51515 fills the SWF with each option's text, `neverSaid` and topic index, never its
line. The Dialogue constructor 35254 sets `neverSaid` (+0x49) from the line's `saidOnce` (+0x3A, at 0x1405ed8ae): a said
line's row is grey. So another line can draw the same row, or the same text in another colour.

The fix (`DialogueMenuPolicy::ShownRow`, `DialogueBridge`'s `ReplaceOptions`, the fake's `RowsOf`): the menu shows a
list already when the rows built from it (lines this game cannot build left out) are the rows it drew: topic, text and
colour. The engine's options still get the new lines (`SetOptions`), so a pick says them. GameTests "A topic's other
line in the host's next list leaves the guest's menu taking picks" and "A topic's other line that changes the guest's
rows refills its menu" (a row turned grey; a line the guest cannot build, whose row goes, so a click on the next row
is not taken for it).

## Talking to a fighting NPC (1.7.104, 2026-12-04)

Read in IDA: `TESNPC::Activate` (24715) at 0x1403c08c9 returns with nothing done when the actor is in combat
(vfunc +0x718, `IsInCombat`, index 0xE3: a combat controller whose stopped byte is clear, 38562), unless it bleeds
out (life state 0xE00000) or is knocked down. The talk branch (`CanTalkToPlayer` 37469, `SetDialogueWithPlayer`
37200) comes after it.

Since copies hold their owner's combat controller and group (copy combat groups, 2026-11-25), a guest's copy of a
fighting NPC is in combat on the guest's game too: its press stops there, as the host's player's press on the NPC
does, and no ask reaches the host (measured: `Activate (rpc)` logged, no `asking the host to talk to`). The host's
refusal (`HostDialogue::OnStartFailed`, the chat's "The host can't talk to them right now.") is left for an ask
that reaches it before the copy's fight does. GameTests "A guest talking to the copy of a fighting NPC starts
nothing, as the host's player talking to it" (the fake's `FakeDialogue::InCombat`); scenario
`dialogue-refused-start`.

## The host talking as a guest's conversation starts (2026-12-04)

`dialogue-lucan-claw-under-stress` (1 of 5; in the timed run of 2026-12-03 the host's engine said
`MS13__0003BC61_1` twice more than the copy). Measured (host log): the guest's ask started the host's engine on Lucan
in the background (`HostConversation::OnStart`, `bridge.Start`, his greeting voiced) at 13.486; the host's E reached
`TESNPC::Activate` (24715) 30 ms later, before the conversation's open (`NotifyDialogueOpen`, over the host's in-process
route) set `DialogueService::Conversation()`. `HostConversation::OnTalk` then read no conversation, let the engine's
own talk run (`SetDialogueWithPlayer` 37200 on a speaker already talking): Lucan said his greeting again and no menu
opened. A conversation now counts as under way while the host's engine holds a speaker, so the press joins it.
GameTests "The host talking as a guest's conversation starts joins it" (it holds the window: `Conversation()` still 0
when the host talks).

## A line's menu for its picker (1.7.104, 2026-12-08)

A line's script runs on the host for its picker (`GuestScripts::ScopedCause`, 25616). An item menu it opens on
another actor belongs on the picker's screen: barter (`Actor.ShowBarterMenu` -> `BarterMenu::OpenMenu` 50955) and a
follower's trade (`Actor.OpenInventory` 54728 -> `ContainerMenu::OpenMenu` 51140). Both are NativeReach sinks
(`kPlayerMenu`): a guest's line sends the native to that guest's game (`Destination::kCauseGame`); the host's own
player's runs where it is. No lock: several players may use one merchant or follower at once, as one chest.

```
host's game: the native, cause = a guest's character -> RoutedCallRequest kOwner -> that guest's game
guest's game: the native runs (OpenInventory with abForceOpen true: Reach::Force) -> its menu opens
  DialogueService::OnMenu: BarterMenu or ContainerMenu opens -> the dialogue menu closes, the conversation kept
                           it closes -> the dialogue menu shows again
```

- 54728 read: `if (actor->flags1 & 0x4000000 /* teammate, +0xE8 */ || abForceOpen) ContainerMenu::OpenMenu(actor, 3)`.
  A guest's copy is no teammate, so the guest's game runs it with `abForceOpen` true. It is the only Papyrus native
  reaching 51140 directly (callers: `TESNPC::Activate`, `BGSOpenCloseForm::HandleOpen`, the console's
  `OpenActorContainer`, `OpenTradeIfPlayerNear` 56860).
- Input: followers.md recorded an inventory opened while the dialogue menu stayed open taking no input. Here the
  dialogue menu closes as the item menu opens, as barter's always has; that this gives the container its input is not
  yet shown in Skyrim.
- Not covered: `OpenTradeIfPlayerNear` (56860: a mode-3 open gated on distance to this game's player, reached only
  through a data table), gifts (`ShowGiftMenu`, latent, returns a count: a routed call answers None).

## A new judgement is not a new list (2026-12-17)

The host judges each player's lines again when the party's facts change (`ScriptCallbacks::Changed`: balances or the
party view, a quest stage a script set, a story native), with no native list build. The adapter reported its count of
judgements as the reading's `build`, and `HostDialogue::Refresh` counts a new build as a new list. So every new fact
raised the list number, and a pick made in flight was refused. In dialogue-question-answered-by-who-can (pair 1), after
the guest's refused click on Lucan's host-only line, three fact changes at 3 s apart raised the list from 5 to 8 with
the same rows. The reading's `build` now numbers native list builds only. A rejudge makes a new list only if its rows
or choices change.

## How a topic picks its line (25544, 25615, 40694; read 2026-12-17)

`TESTopic__LineFor` (25544) first asks the topic's quest (running, its own conditions). It then walks the topic's
INFOs in order:
- It skips an INFO with reset hours (+0x3E) that `PlayerCharacter__SaidRecently` (40694) finds. That is the INFO's
  form ID in the hash set at player +0x600.
- It skips an INFO that `TESTopicInfo__Passes` (25615) refuses. 25615 refuses a deleted form (0x20), a said say-once
  line, and a line whose quest dialogue conditions (quest +0x108) or own conditions fail. Both condition lists
  are a `TESCondition` held in place, INFO +0x30, so 29889 gets its address.
- With nothing collected, the first passing non-random line wins.
- Passing Random (0x2) lines are collected, up to a Random End (0x20) or a passing non-random line, and one is drawn
  (`GetRandomNumber`). Under the topic's DoAllBeforeRepeating (+0x30 bit 0), lines marked said in the cycle (0x8000)
  are drawn only when no other is left.
- With `a5`, or `a6` an INFO of the right subtype, INFOs in the history list `a7` are skipped too. AddTopic (35303)
  passes `a7 = 0`.

So a random topic draws again at each call. Lydia's "Wait here." (75084) draws between 5C83B (0x3) and 3015D47
(0x23). Both are Goodbye lines, and Advance (35285) shuts the menu after one.
