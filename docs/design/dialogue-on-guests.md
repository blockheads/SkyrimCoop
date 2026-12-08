# Dialogue on guests: can a guest's game judge its own list?

An audit (2026-12-08, branch `feature/ownership` at `433c11b13`). No production code changed. The question:
can a guest's own Skyrim build and judge its player's topic list correctly today, with the host only told what
was picked?

## The answer

**Yes, with additions. But judging is the small part of the dialogue code, and moving it deletes little by
itself.**

- **71% of vanilla menu lines can be judged by a guest's game today** (10,778 of 15,164, base game and DLC):
  every condition on them reads something a guest's game holds and keeps current.
- **29% (4,383 lines) need state a guest's game does not have.** Seven named items, all bounded:

  | Missing on a guest | Lines | Who notices |
  |---|---|---|
  | Quest script variables | 2,989 | Thieves Guild jobs, marriage, adoption, houses, Serana |
  | Said-line history (say once, reset hours) | 943 | a line said once is offered again |
  | An actor's state while its copy is not loaded | 429 | "is he dead" checks, Companions jobs |
  | Location data (civil war hold owner, cleared) | 202 | hold dialogue after the civil war changes a hold |
  | Relationship ranks | 147 | favours, marriage, buying a house, "friend of the Jarl" |
  | Speaker flags (teammate, bribed, alarmed, scene) | 136 | follower commands, guard arrest lines |
  | Who holds a party item (`GetInContainer`) | 39 | fetch-quest hand-ins ("I have your item") |

  Script variables are the one hard item: the engine raises no event when a script writes a variable, so the
  host has to compare snapshots (633 variables of 170 quests in vanilla) at some moment. The rest are rows or
  hooks of kinds the code already has.
- **What failed in October is mostly gone.** Quest stages, running flags, objectives, alias fills and globals
  reach a guest now, and a quest's lines are loaded when sync starts it. Script variables were missing then
  and
  are missing now.
- **A wrong local judgment cannot change the world wrongly if the host re-checks the pick**, which costs about
  ten lines with what exists (`JudgedFor`, already kept for spells and story events). The player sees an
  option
  the host refuses, or misses one.
- **What the redesign deletes depends on two other decisions, not on who judges:**
  1. *The host's game says every line* (its NPC speaks, its scripts run). The proposal keeps this, so the
     host's
     conversation without its menu stays, and with it one conversation at a time for the party.
  2. *Every menu shows the party's list* (decided 2026-10-29: everyone's options, named, one highlight). Most
     of what reads as spaghetti on a guest (its engine's list replaced, held shows, the voice-ready swaps, the
     shared highlight) serves this, not host-side judging. It goes only if each menu shows its own list.

  Moving the judging alone removes about 200 production lines (the judged list build and its relay) and adds a
  pick re-check, a guest's list report and the seven items above. Dropping the party's list as well removes
  roughly another 600 to 800 lines and most of the guest-menu hooks.
- **Nothing elsewhere shrinks.** Perks, spells, items and factions on a player's copy all have readers other
  than dialogue (scripts run for a guest, spell conditions, crime, alias item filters).

So: the data supports "guests can judge", conditionally. It does not support "guests can run their own
dialogue
and the host-side machinery goes away": the machinery that would go is tied to the party's list, and the
machinery that stays is tied to the host saying the lines.

## How the numbers were made

`scripts/re/dialogue_census.py` (new, kept: it is the only way to redo these counts; it sits beside the older
`dialogue_conditions.py`). It reads every `INFO` and every quest's dialogue conditions from `Skyrim.esm`,
`Update.esm`, `Dawnguard.esm`, `HearthFires.esm` and `Dragonborn.esm` (the test install's copies), resolves
overrides (the last plugin's record wins), and names each condition's function and parameter types from
CommonLibSSE-NG's `FunctionID` and PapyrusExtender's `ConditionParser` (both fetched references).

```
scripts/re/dialogue_census.py "<Skyrim>/Data"
```

- 40,679 lines in all. 15,164 are menu lines (topic category `Topic`: what a player picks), carrying 39,830
  conditions. The rest are the NPC's own speech (hellos 6,535, scenes 10,773, combat and detection barks...),
  which the host's game picks and says under either design.
- `docs/re/systems/dialogue.md` says 15,449 menu lines; this count resolves overrides, which is the likely
  difference (not checked).
- A line's class is its worst condition's, with its quest's dialogue conditions added (91 quests have some,
  1,740 menu lines under them). OR groups are not evaluated: a line with one unknowable condition in an OR
  counts as unknowable, so the 29% is an upper bound.
- Left out: mods, Creation Club plugins other than what `Update.esm` carries, the unofficial patch. A mod's
  lines read the same functions, so the method carries over; its script variables are not in the 633.
- What "a guest holds" is from reading the code (file and line below). Nothing was run in Skyrim.

## What a guest's game holds

A guest joins by loading the host's save (`sync/join/JoinService.h`, `HostSaveTransfer.h`), so it starts with
everything: quests, script objects, said flags, relationships. The lists are what stays current afterwards
(lists, not tables: the evidence does not fit 110 columns).

### The world

- **Quest stage, done stages, objectives**: synced, a frame or two late. Evidence: host:
  `engine/QuestEvents.cpp:81-164` (event sinks and hooks), `Bridges/HostEngine.cpp:111` `ReadQuest`; guest:
  `Bridges/GuestEngine.cpp:351` `ApplyQuest`
- **Quest running, completed, failed**: synced; a quest started by sync has its lines loaded. Evidence:
  `GuestEngine.cpp:361-366` (`LoadDialogue`, 25086)
- **Reference alias fills**: partly. Evidence: below
- **Location alias fills**: synced. Evidence: `HostEngine.cpp:140`, `GuestEngine.cpp:486`
- **Globals**: synced for script and console writes. Evidence: `engine/GlobalEvents.cpp` (hooks 55923, 23329,
  52538); calendar globals are the clock's
- **Quest script variables**: **absent** (frozen at the join's save). Evidence: no message carries them; the
  guest drops events to those scripts (`Papyrus/WorldEvents.cpp:54`)
- **Said-line history**: **absent**. Evidence: `Bridges/DialogueBridge.cpp:181`: `Begin` (25616) returns for a
  copy speaker, so neither `saidOnce` nor the reset-hours map is written; nothing else writes them
- **Scenes**: per actor only (a copy answers its owner's scene). Evidence: `engine/Copy/AiState.cpp:25`; a
  scene's playing state is not sent
- **Story manager**: off; its events go to the host. Evidence: `GuestEngine.cpp:424`,
  `Misc/BGSStoryManager.cpp`
- **Enabled, lock, open state of a reference**: synced to every guest, for a reference in its memory.
  Evidence: `world/HostWorldState.cpp:126`; a row for a reference not in memory waits 3 s and is dropped
  (`animation/ObjectAnimations.h:14`)
- **Where a far reference is**: **absent** past a cell change. Evidence: `engine/ReferenceStates.cpp:139`
  (in-cell moves only)
- **Location keyword data, cleared state**: **absent**. Evidence: `engine/FormChangeRows.h:48` (`default:
  return 0`); save-data fallback off
- **Relationship ranks**: **absent**. Evidence: `Papyrus/GuestScripts.cpp:529-543` only maps a guest's
  character to the player on the host
- **Party bounty**: synced into the guest's own crime data. Evidence: `crime/HostCrime.cpp:55`,
  `Bridges/CrimeBridge.cpp:846`

Alias fills, verified in `HostEngine.cpp:74-108` and `GuestEngine.cpp:452-498`:

- a persistent reference goes by id with its cell; the guest finds it or reads it from the plugin;
- a temporary actor goes by session id and waits until its copy exists (retried each frame, no time limit);
- a reference the host created goes once its create row went out; before that the guest leaves the role as it
  was (`HostOnly`);
- a non-actor reference the guest cannot find is skipped and not retried, so an old fill can stay.

A persistent reference being always in a guest's memory is inferred, not read.

### The speaker (a copy on the guest)

- **Base, voice, race, sex, keywords**: the owner's, for placed and leveled actors. Evidence:
  `characters/CharacterSpawn.h:19`, `CharacterServiceSpawn.cpp:262`; an actor with a temporary base (some
  random-event NPCs) gets a new base: `GetIsID` fails
- **Factions and ranks**: synced on every write. Evidence: `engine/FactionEvents.cpp:30-81`,
  `actorstate/ActorStateService.cpp:202,230`; the crime faction is not in the record
- **Actor values (all 164)**: synced at spawn and on change. Evidence:
  `actorstate/ActorValueService.cpp:57,176,501`; the current value is written as the copy's base (inferred),
  so a copy's own modifiers could stack
- **Level**: players' copies only. Evidence: `characters/CharacterServiceLooks.cpp:105`; an NPC levelled to
  the player may differ
- **Items and worn**: synced. Evidence: `items/InventoryService.cpp:339-366`
- **Package, scene, combat, sitting, sleeping**: the owner's. Evidence: `actorstate/AiStateService.cpp:167`,
  `engine/Copy/AiState.cpp:25-108`
- **Alarmed, a scene playing, talking**: not the owner's. Evidence: `docs/re/systems/actor-ai-and-copies.md`
  ("Still open")
- **Teammate, talked to the player, bribed, favour and friend state**: **absent**. Evidence: flags1 bit 26 is
  outside the record's mask; no code for the rest
- **Dead**: a loaded copy dies with its owner; a death while unloaded is not sent. Evidence:
  `actorstate/ActorValueService.cpp:371,598`; `engine/FormChangeRows.h:49` (actors send only an owner row)
- **Detection of this game's player**: zeroed. Evidence: `crime/DetectionRules.h:23`
- **Place**: the copy stands where its owner does. Evidence: movement sync

## Conditions

### Who a condition is about

This decides most of it. A condition about **the picker's own player** (run on the target or `PlayerRef`, the
`GetPC*` functions, a player parameter) is read from the guest's own game under the proposal. Today the host
reads it from its copy of that player, which holds what that guest's game sent. So for those the guest is the
source either way, and local judging is at least as right. Two exceptions: `GetRelationshipRank` (the party's
standing: the host's player's, decided 2026-10-30) and `GetInContainer` (party items).

A condition about **the speaker or the world** is read today from the real NPC and the real quests. Under the
proposal it is read from the copy and the mirrored quests. That is where the risk is.

### By function (menu lines; items, then lines touched)

Class: **a** a guest's game answers as the host's today; **b** it would with the named addition; **c** only
the host's game can know.

- **`GetIsID` (speaker's base)**: Items: 9,015. Lines: 8,747. Class: a. Why: same reference and base
- **`GetIsAliasRef`**: Items: 6,094. Lines: 5,224. Class: a. Why: alias fills (the speaker is loaded)
- **`GetStage`, `GetStageDone`**: Items: 8,116. Lines: 6,485. Class: a. Why: quest sync
- **`GetVMQuestVariable`**: Items: 4,353. Lines: 2,735. Class: b. Why: script variables
- **`GetInFaction`, `GetFactionRank`**: Items: 3,058. Lines: 2,440. Class: a. Why: factions record; the
  player's are its own
- **`GetIsVoiceType`**: Items: 1,922. Lines: 1,703. Class: a. Why: base
- **`GetGlobalValue`**: Items: 1,335. Lines: 1,161. Class: a. Why: globals
- **`GetItemCount`**: Items: 757. Lines: 698. Class: a. Why: 730 of 757 on the player; the rest on synced
  items
- **`GetActorValue`, `GetBaseActorValue`**: Items: 553. Lines: 498. Class: a. Why: below
- **`GetInCurrentLoc`, `GetInCell`, `GetInWorldspace`, `IsInInterior`**: Items: 749. Lines: 738. Class: a / b.
  Why: 94 on an alias: far actors
- **`GetPCIsSex`, `GetPCIsRace`, `GetIsSex`, `GetIsRace`**: Items: 723. Lines: 649. Class: a. Why: the
  player's own, or base data
- **`IsInDialogueWithPlayer`**: Items: 226. Lines: 226. Class: a. Why: this game's own conversation (inferred)
- **`GetDead`, `GetDeadCount`**: Items: 313. Lines: 248. Class: b. Why: far actors
- **`GetQuestRunning`, `GetQuestCompleted`**: Items: 372. Lines: 362. Class: a. Why: quest sync
- **`GetKeywordDataForLocation`**: Items: 366. Lines: 188. Class: b. Why: location data
- **`GetRelationshipRank`**: Items: 156. Lines: 147. Class: b. Why: relationship ranks
- **`GetDisabled`**: Items: 199. Lines: 146. Class: a. Why: enabled rows (186 on plain references)
- **`GetEquipped`, `HasSpell`, `HasPerk`, `HasKeyword`, `GetGold`, `GetLevel`**: Items: 418. Lines: 356.
  Class: a. Why: the player's own
- **`GetIsCurrentPackage`**: Items: 88. Lines: 87. Class: a. Why: the owner's package
- **`GetInCurrentLocAlias`, `LocAlias*`**: Items: 148. Lines: 148. Class: a. Why: location alias fills
- **`GetIntimidateSuccess`, `GetBribeSuccess`**: Items: 121. Lines: 121. Class: a. Why: own Speech; the copy's
  values
- **`GetOffersServicesNow`**: Items: 59. Lines: 59. Class: a. Why: faction and place (inferred)
- **`GetCrimeGold*`, `CanPayCrimeGold`**: Items: 79. Lines: 75. Class: a. Why: party bounty in the guest's
  crime data
- **`GetInContainer` (alias in the player)**: Items: 39. Lines: 39. Class: b. Why: party item holder
- **`GetPlayerTeammate`, `GetTalkedToPC`, `IsBribedbyPlayer`, `IsInFavorState` and 3 more**: Items: 172.
  Lines: 136. Class: b. Why: speaker flags
- **`GetVMScriptVariable`, `GetQuestVariable`**: Items: 21. Lines: 18. Class: b. Why: script variables
- **`GetRandomPercent`**: Items: 4. Lines: 3. Class: c. Why: each game rolls its own
- **about 45 more functions**: Items: under 600. Class: a mostly. Why: the script prints each

Notes on the rows:

- **Speaker flags, the other three**: `IsInFriendStateWithPlayer`, `GetAlarmed`, `IsScenePlaying`.
- **Speaker actor values** (294 lines): `Variable06` and `Variable07` (follower and hireling state),
  `WaitingForPlayer` (a follower told to wait), `Variable01`, `Variable02`, `LastBribedIntimidated`. Scripts
  on
  the host set them and the value relay carries them. Class a rests on the relay writing the right number on
  the copy, which the first experiment below checks.
- **`GetVMQuestVariable`** was read in IDA (21446, comment there): it asks this game's own VM for the named
  variable of the script objects bound to the quest, 0 when none has it. A guest's VM holds those objects from
  the join's save and nothing writes them afterwards.
- **Player factions** (466 lines; 418 are `BYOHRelationshipAdoptionFaction`, then Thieves Guild, Orc friend,
  College, civil war sides, married): a story script's faction write on a guest's character is routed as that
  player's progress (`Papyrus/NativeReach.cpp:161`, `cStoryOnCopy`). That it reaches the guest's own player
  was
  not traced end to end.
- **`GetRelationshipRank`**: 86 of the 156 have an empty parameter in the record. What the engine compares
  against then was not read.

### Totals

| | Menu lines | Share |
|---|---|---|
| a: a guest's game holds everything the line reads | 10,778 | 71.1% |
| b: needs one or more of the seven items | 4,383 | 28.9% |
| c: host only (a random roll) | 3 | 0.02% |

- **Script variables**: Lines: 2,989. Lines needing only this: 2,639. Largest quests:
  `RelationshipMarriageFIN` 406, `TGRShell` 389, `BYOHRelationshipAdoption` 118, `HousePurchase` 107,
  `DarkBrotherhood` 84, `CW` 66, `DLC1NPCMentalModel` 59, `MQ302` 56, `TG01` 51, `MG01` 44
- **Said-line history**: Lines: 943. Lines needing only this: 677. Largest quests: `CW` 61, `FreeformRiften05`
  37, `MG01` 31, `MQ101` 25, `MQ304` 24
- **Far actors**: Lines: 429. Lines needing only this: 258. Largest quests: `MS01` 23, `DialogueRiften` 22,
  `WIAssault02` 20, `stables` 20, `MS13` 19, `CR01`-`CR11` 9 each
- **Location data**: Lines: 202. Lines needing only this: 130. Largest quests: `CW` 93, the hold dialogue
  quests
- **Relationship ranks**: Lines: 147. Lines needing only this: 81. Largest quests: `DialogueFavorGeneric` 12,
  `RelationshipMarriage` 11, `HousePurchase` 11, `MS13` 8
- **Speaker flags**: Lines: 136. Lines needing only this: 121. Largest quests: `DialogueFollower` 21,
  `DialogueCrimeGuards` 19, `MQ201Party` 14
- **Party item holder**: Lines: 39. Lines needing only this: 38. Largest quests: `FreeformRiverwood01` 8,
  `Favor001` 6, `Favor205` 5

What each would take:

- **Script variables.** The reader and writer exist and are generic (`Papyrus/SystemQuests.cpp:59-110`
  `VariablesOf`, `:275` the write; today only called for system quests). Missing: knowing when one changed.
  Two
  ways: snapshot the variables of the quests whose lines the speaker could say when a conversation opens and
  after each line's script returns; or leave them out and let the host judge the lines that read them (below,
  question 2). Arrays and alias-typed variables are dropped by the reader; conditions read numbers and bools.
- **Said-line history.** The host sends each line it says (it already names the greeting and each pick); the
  guest sets `saidOnce` and the reset-hours entry (40692, not typed yet). A joiner has the save's.
- **Far actors.** Dead and disabled for actors with no copy on that guest: a row kind for actors, as
  references have. `GetDeadCount` needs the count per base.
- **Location data.** One row kind for a location's keyword data and cleared flag; `SetKeywordData` is a
  Papyrus native.
- **Relationship ranks.** The host already hooks the write (24075); it would send it.
- **Speaker flags.** Bits in the actor-state or AI record.
- **Party item holder.** A rule, not data: the alias's item is the party's, so the answer is yes for whoever
  the party model says holds it.

## Beyond conditions

- **Which topics are offered at all (the exclusive branch, one rumour, blocking and top-level topics)**: the
  guest's own list build (35287, 35276) does it natively from the same quest data. Who: guest
- **A topic's random line**: each build rolls; the pick names the line, the host says that one. Who: guest
  picks, host says
- **Say-once and reset hours**: written on the host as today; sent to guests (item above). Who: host, then
  guests
- **The line's script and fragments**: the host's game, for the picker (`BeginTopicInfo`,
  `GuestScripts::ScopedCause`). Who: host, unchanged
- **Natives on the player in that script (training, Speech experience, barter)**: routed to the picker's game
  as today (`RoutedCallRequest`). Who: unchanged
- **The NPC's voice, lip sync, subtitles**: the host's NPC says it, copies get it (`NotifyDialogue`,
  `NotifySubtitle`). Who: unchanged
- **The NPC stands and faces the talker on the host**: needs a conversation on the host's game with that NPC:
  the `LookAt` filter and `ShouldRotateToTrack` hook. Who: host, unchanged
- **Force greets, scenes**: the NPC's AI is the host's; the host opens it for the players it greets. Who:
  host, unchanged
- **The greeting when a guest talks**: today the host picks it and names it to the guest; a copy "may find no
  eligible local greeting" (arrest lines). Who: host, unchanged
- **Option text with tokens (a fine's amount)**: the guest's bounty is synced now; whether its engine then
  renders the same text is not measured. Who: guest, to check
- **Others watching**: they hear the NPC through the relay as today; whether they see the list is the
  party's-list question. Who: open (1)
- **Two players talking to one NPC**: the host's engine holds one conversation (`MenuTopicManager` is a
  singleton): picks are taken one at a time, in the host's order. Who: host
- **Two players talking to two NPCs**: not possible while the host's engine says the lines through its one
  conversation. Who: open (3)
- **Follower trade, gifts**: opened by the line's script, which still runs on the host: `FollowerService`,
  `HostFollowers`' trade part and `FollowerMessages.h` stay. Who: unchanged

`FollowerService` and `HostFollowers` exist because the line's **script** runs on the host's game, not because
the host judges. They do not go.

## The design, sketched

Two versions. Both keep "the host's game says the line and runs its script".

### Version 1: guests judge, the party's list stays

```text
guest's game                         host's rules            host's game
------------                         ------------            -----------
E on the copy -- DialogueStart ----> one at a time --------> hidden conversation (as today)
                                                             greeting said, relayed
own engine builds its list
  (AddTopic, its own player)
its list -- DialogueOptions -------> merge with the host's
                                     own list (as today)
party's list shown <---------------- NotifyDialogueList
pick -- DialoguePick(topic, info) -> on its own list? -----> re-check: the line's conditions
                                                             for the picker (JudgedFor)
                                                               no  -> refused, list sent again
                                                               yes -> PickOption: said, script
                                                                      run for the picker
copy speaks <----------------------- relay <---------------- voice, subtitle
quests, globals, said line <-------- world state <---------- the script's changes
"line done" <----------------------- after that state
own engine builds the next list (the said line's choices)
```

- Goes: the judged build (`BuildList` and `AddTopic` hooks, `Judgement`, `GetOptionsFor`, the `Judged` filter,
  `HostConversation::Judged` and `OtherPlayers`, `DialogueOptionsRequest::Players`): about 200 lines, plus
  their
  tests.
- New: a guest's list as a request, the re-check, "line done" ordered after the world state, and the class b
  items.
- Stays: everything a guest's menu does to show a list that is not its engine's (`ReplaceOptions`,
  `SetOptions`, the held show, `PassesVoiceReady`, `ShownRow`, the highlight), since the merged list still
  replaces its own.

### Version 2: each menu shows its own list

```text
guest's game                         host's rules            host's game
------------                         ------------            -----------
E on the copy -- DialogueStart ----> one at a time --------> hidden conversation (as today)
own engine: greeting (the host's), list, shown natively
pick -- DialoguePick(topic, info) -> first pick of the step -> re-check, PickOption
menu shows its own pick natively                              said, script for the picker
copy speaks <----------------------- relay
world state, said line, "line done" <-------------------------
own engine advances: the next list, natively
other players: hear the NPC, read "<name>: <line>" in chat; a second talker's menu
  is its own list of the same step
```

- Goes, beyond version 1: the merge (`MergeDialogueLists`, `SameOptionIn`, `PartyOptionText`, `CanSay`),
  `NotifyDialogueList`, the highlight relay (`DialogueHighlightRequest`, `SyncHighlight`, `RolloverHold`,
  cursor reads), `ShowPicked`, and on guests the list replacement with its held shows and voice-ready swaps.
  Roughly 600 to 800 lines of `DialogueService`, `GuestDialogue`, `HostDialogue`, `DialogueMenuPolicy` and
  `DialogueBridge` (2,574 lines in `sync/dialogue`, 898 in the bridge today), and a large part of the 97 fast
  tests about the party's list and highlight.
- Lost: the 2026-10-29 decision. Players no longer see each other's options or point at them.
- New problem: a guest's engine must stay in step with the host's line. A copy's refused line counts as said
  at
  once (`SpeakSound` returns -1), so its engine would show the next list while the NPC still answers. Either
  the
  copy says the talker's line itself (voice and timing native, no relay to that guest for that line) or the
  advance is held until "line done". The first is closer to "it just runs", and is untried.

### What stays in both

`HostConversation` and the bridge's hidden-conversation hooks (show menu, turn to speaker, show list, menu
close, `EndWhenDone`, `AskKeepingPicked`), the start filter, the head and body turn, `BeginTopicInfo`, the
voice
relay, joins and leaves, skips, refusals, `JudgedFor` (spells, story events, and now the re-check),
`PerkService` and every other copy record, the follower trade.

## What went wrong in October, and whether its cause is gone

- **2026-10-19: "a guest's engine judged quest topics against quest state it does not run"**: no quest state
  reached a guest at all (quest sync landed 2026-10-20 and after). Now: stages, flags, objectives, alias fills,
  globals: synced (lists above). Script variables: still absent
- **2026-10-22: "could not get quest topics right on a guest (aliases, running quests)"**: the note does not
  say which topics. Three causes found since fit it (inferred): a quest started by sync had no lines (fixed
  late October, `LoadDialogue`); fills of created, unloaded or temporary references (built since: `HostOnly`,
  `LoadFromPlugin`, session ids); script variables. Now: the first two are fixed; the third is not
- **2026-10-22: "two list builders"**: each game builds for its own player. Now: inherent to the proposal; the
  host's second builder (judging for others) is what goes
- **2026-10-22: "a pick carrying the picker's own line that the host's game then said without its menu
  offering it"**: the host's engine says only a listed option. Now: solved since: `DialogueBridge::PickOption`
  builds an option for any topic and line (`MenuTopicManager::BuildOption`)
- **2026-10-22: "held choices for answers only a guest had"**: the host's list had no such choice to pick.
  Now: same fix: the host says a line it does not list
- **2026-10-22: "a guest leaving when its engine had none"**: the engine's fill ends a menu with nothing to
  show. Now: still the engine's behaviour; in version 2 it is correct (that player has nothing to say), in
  version 1 the merged list covers it

## Risks

- **A stale guest.** State arrives a frame or two after the host changes it. The next list is built right
  after a
  line, which is exactly when its script changed things. Without "line done" ordered after the world state, a
  guest builds the next list on the old stage. With it, the remaining window is changes from elsewhere
  (another player's line, a timer).
- **What a wrong judgment looks like.** An option shown that the host refuses: the pick does nothing and the
  list comes back, with a chat line. An option missing: the player cannot say something they should (Vex has
  no
  new job; the Jarl does not offer the house). The second is silent, so it is the worse one, and it is what
  the class b lines produce.
- **Can the host re-check cheaply?** Yes. `TESTopicInfo`'s conditions for that speaker and the picker's
  character under `JudgedFor::Scope`, as the harness's `CheckInfoConditions` does
  (`harness/TestHarness/EngineCalls.cpp:1989`), plus the topic's quest running and the say-once flag. It
  checks
  the named line, not the topic's roll. It keeps `JudgedFor`'s dialogue rules and the speech-check arithmetic
  (`JudgedFor.cpp:60-112`) alive. Today the host does not re-check at pick time either: a pick must be on the
  list it judged at the step's build (`HostDialogue.cpp:198-210`).
- **Mods.** A mod's lines can read anything; its script variables and custom conditions fall in class b or
  worse with no list to check against. Host-side judging is right for a mod by construction.
- **Each game's copy must be loaded and right.** The speaker's actor values and flags on a copy have had less
  testing as condition inputs than the host's real actor has.

## Open questions, each with a recommendation

1. **Does every menu keep showing the party's list?** This, not the judging, decides how much code goes.
   Recommendation: decide it first, on its own merits. If the party's list stays, moving the judging buys
   little and costs the seven items; leave judging on the host.
2. **Script variables: sync them, or keep judging those lines on the host?** A mixed rule ("a line that reads
   a
   script variable is judged by the host") keeps both judges and is the worst of both. Recommendation: if the
   proposal goes ahead, sync them by snapshot at conversation open and after each line's script, and measure
   the cost on a late save first (experiment 3).
3. **One conversation at a time?** Lifting it needs the host to say a line without `MenuTopicManager`, which
   nothing does today. Recommendation: out of scope; say so in the design.
4. **Re-check on the host?** Recommendation: yes. It is small, and it turns every sync gap from a wrong world
   into a refused pick.
5. **Whose greeting?** Recommendation: the host's, as today (arrests, force greets).
6. **Relationship ranks: the party's or each player's?** Decided 2026-10-30 as the party's. Local judging
   needs them sent either way. Recommendation: keep the decision, send the rank.

## Experiments for the final gate (the user runs them)

1. **Does a guest judge class a lines as the host does?** The harness has `info_conditions`
   (`{"info", "speaker", "player"}`, each condition's own result). For a list of named lines, on a late save
   with both players beside the NPC: on the host with `player` the guest's character, on the guest with
   `speaker`
   its copy and `player` 0x14; compare item by item. Lines to name: a follower's commands (`DialogueFollower`:
   `Variable06/07`, `WaitingForPlayer`, `CurrentFollowerFaction`), a merchant's barter line
   (`GetOffersServicesNow`), a guard's arrest lines (`GetCrimeGold`), a persuade, an intimidate and a bribe, a
   steward's house line, Lucan's claw, a quest giver mid-quest (`GetIsAliasRef`, `GetStage`). Any difference
   in
   a class a line is a finding against the 71%.
2. **A sweep instead of a list.** A new harness command (not written): for one loaded NPC, every menu topic's
   line for the player on each game (`TESTopic::LineFor`, as `GetJudgedLine` in `EngineCalls.cpp:1977`),
   compared.
   Run over the NPCs of a town on a late save. This measures the real miss rate, OR groups included.
3. **Script variables: how many change, how often.** On the host, snapshot the 633 with `VariablesOf` every
   minute through a quest walk (`coop_test.py quest-walk`) and count changes: it sizes the snapshot approach.
4. **Do class b lines fail as predicted?** After the host finishes a Thieves Guild job, read
   `GetVMQuestVariable TGRShell` lines on the guest with `info_conditions`: predicted stale.
5. **Option text.** A guard's fine line built by a guest's engine with a party bounty: the same amount as the
   host's?
6. **Version 2's timing.** A guest's engine saying the picked line on its copy itself while the host's NPC
   says
   it: do the two stay within a response of each other, and does the next list show at the right time?

## Not read, not verified

- No game was run: every "synced" is from the code, not from a measurement of the value on a guest.
- The engine's condition functions themselves, except `GetVMScriptVariable` (21446). Classes for
  `IsInDialogueWithPlayer`, `GetOffersServicesNow`, `GetIntimidateSuccess` on a copy and `IsTrespassing` are
  inferred from what they are documented to read.
- Whether a persistent reference is always in a guest's memory; what `SetValue` writes on a copy; whether
  `KillImpl` on a copy bumps the dead count.
- Line counts of what goes are estimates from the functions named, not from a trial deletion.
- The two code surveys behind "What a guest's game holds" were made by sub-agents; the claims this document
  rests on (the `Begin` hook, the alias fills, the quest apply, the faction and value relays, the 3 s row
  wait,
  the pick's list check, the `JudgedFor` callers) were read again here. The rest of those tables were not.
- `docs/re/systems/dialogue.md` still says guests call 40692 for each picked line; they do not.
