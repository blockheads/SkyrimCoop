# Code/encoding: what is in it, who uses it, where it belongs

An audit, 2026-12-08, of `Code/encoding` at `feature/ownership` (d59847c57). No code changed. Counts come
from a script that parsed every declaration and matched its name, as a whole word, in every file under
`Code/`; what was checked by reading and what was only inferred is listed at the end.

## Findings

`Structs/` holds three different things under one name, and that is the whole confusion.

1. **Messages** (what has an opcode). 167 messages in 20 `<Feature>Messages.h` files, carried by 120 bodies
   in `namespace Payloads`. 39 bodies serve two or more messages (86 messages; `Payloads::Mount` serves 8).
   All 167 are in `Opcodes.h`, all 167 have a golden line, and each has a sender and a handler in production
   code. No dead opcode.
2. **Values** (what a body's fields are made of). 73 top-level types: 55 in 36 headers of their own, 18
   wedged between the bodies inside messages files (`CrimeMessages.h` 6, `WorldMessages.h` 8). Most are also
   the words the ports speak: the engine's bridges fill them, sync decides on them, the wire sends them.
   That is why they look "almost engine level": they are the engine's facts with the pointers and form ids
   taken out.
3. **Things no message names.** Ten headers are reachable from no message, directly or through another type:
   seven record parts (`ActorAiState`, `ActorStatePart`, `Factions` with `Faction`, `ItemsPart`, `RidePart`,
   `CastPart`, `RagdollPart`), one saved blob (`SystemQuestState`), and `WeaponState`, an enum with three
   rules that is never serialized at all. Two more types sit in messages files but have no `Fields` and
   never cross the wire: `CrimeConfiscation` and `HostGlobal`, both port types.

What a **record part** is: an actor's owner declares pieces of its state (`CopyRecords::Declare(id, kind,
bytes)`), every other game keeps the latest for its copy, and a spawn carries them all. `RecordPart`, the
envelope (kind, version, bytes), is on the wire. The part structs are what the bytes mean: encoding carries
them blind, only sync opens them.

The candidate direction, judged:

- Right: the ten headers leave encoding. Nothing in encoding names them.
- Wrong: "one service's private format". Five of the eight kinds have a second reader: the host's rules read
  the AI state, name and ragdoll parts (`game/HostAuthority.cpp:58-64`), `mounts/HostRides.cpp:161` the ride
  part, `core/CopyRecords.cpp:17` merges items parts. So `ItemsPart` goes to `sync/core`, not `sync/items`.
- Wrong: "fold a one-feature type into its messages file". Those types are port vocabulary: `Mods` is join's
  on the wire, but `core/LoadOrder` and `engine/RunningGame.cpp` use it without join's messages. The cure
  runs the other way: take the 18 wedged types out of the messages files.
- Right: one `namespace Payloads` block per file (92 blocks in 20 files today, 15 in `DialogueMessages.h`).
  The namespace itself is needed: without it 10 bodies collide with their own message and 3 with a global
  namespace. Outside encoding it is written 185 times, for 25 names.

Also: `Inventory::Entry` and `ObjectChange` carry logic (the second a hand-rolled serializer). Two fields
are never read (`AnnounceCharacter::IsMount`, `PlayerRespawn::AnchorId`). 88 of 175 `Structs/` includes
inside encoding are unused. TPTests' golden file is messages only; six of its cases test parts and move with
them to UnitTests. `scripts/check_layout.py` does not read `Code/encoding` at all.

**Recommendation:** split `Structs/` into `Messages/` and `Values/`, move what no message names to sync
beside its service, one `Payloads` block per file, three rules in `check_layout.py`. Three PRs.

## The engine-shaped types: why they are not engine data

An engine struct (`Code/engine/`) is Skyrim's memory: pointers, form ids that mean something in one game
only, offsets that differ between 1.6.1170 and 1.7.104, each checked with `static_assert`. Sync may not
include it (`check_layout.py`: "sync uses the engine (must be 0)"), and GameTests runs sync on a fake engine
with no Skyrim header.

The types below are the same facts made portable: a `GameId` where the engine has a form pointer, a session
id where it has an actor, plain numbers elsewhere. Three parties need the same struct: the bridge that fills
it, the sync code that decides on it, and the wire. The only layer under all three is encoding, so they live
here. They are not wire formats first; they are the shared vocabulary, and the wire reuses them. A folder
named `Values/` says that; a folder named `Structs/` beside the messages does not.

| Type | What the engine has | Who converts | Sync's use |
|---|---|---|---|
| `GameId` | a form id, local to one game | `sync/core/FormIds.h`, `CreatedIds` | its id everywhere |
| `Inventory::Entry` | `InventoryEntryData` + extras | `TESObjectREFR.cpp`, `ContainerItems` | works on it |
| `Inventory::EffectItem` | `EffectItem` | `engine/Forms/MagicItem.cpp` | `RecipeBook` hashes it |
| `MagicEquipment` | the hands' spells, the shout | `Actor::Get/SetMagicEquipment` | passes it on |
| `Tints` | `TESNPC` tint masks | `SkyrimBridge`, `FaceGenSystem::Paint` | passes it on |
| `Perks` | perk ranks, added spells | `SkyrimBridgeState.cpp` | passes it on |
| `Factions` | ranks + `ExtraFactionChanges` | `Actor::Get/SetFactions` | passes it on, as a part |
| `ActorValues` | `ActorValueOwner` | `Actor.cpp`, `SkyrimBridgeState.cpp` | works on it (diffs) |
| `Movement` | nothing: several reads | `movement/MovementService.cpp` builds it | works on it |
| `TimeModel` | the calendar | `SkyrimBridgeWorld`, `GuestEngine` | works on it |
| `Mods` | the load order | `engine/RunningGame.cpp` | `LoadOrder` compares |
| `PlayerRecord` | the player's save pieces | `Bridges/JoinBridge` | keeps, saves, sends |
| `PlayerOwnState` | save globals, effects | `engine/PlayerSaveState` | `core/PlayerOwn` ages it |
| `PlayerKnowledge` | ingredients' known flags | `Bridges/JoinKnowledge.cpp` | passes it on |
| `Recipe` | a created `AlchemyItem` | `engine/Forms/AlchemyItem` | `RecipeBook` ids |
| `QuestState` | `TESQuest` | `HostEngine`, `GuestEngine` | passes it on |
| `ObjectChange` | a reference's change rows | `engine/ReferenceStates.cpp` | routes and judges |
| `BodyFrame`, `BodyPose` | `hkpRigidBody` | `Bridges/ReferenceBodies`, `BodyBridge` | works on it |
| `ActionEvent` | `TESActionData` | the action hooks, `AnimationBody` | works on it (replay) |
| `GraphOps` | a graph's inputs | `Havok/GraphStreamHooks` | works on it |
| `LocalValue`, `ScriptValue` | `BSScript::Variable` | `Papyrus/GlobalCall` | routes calls |
| `StoryEvent` | `BGSStoryEvent` | `engine/Misc/StoryEvents` | the host fills one field |
| `WeaponState` | `ActorState` flags2 bits 5-7 | nobody: `Actor.cpp:371` uses numbers | `ActorStateRules` |

None duplicates an engine struct without need: each differs from the engine's by the id translation at
least. The duplication is among the shared types themselves:

- `CrimeConfiscation` and `Payloads::NotifyCrimeConfiscation`: the same five fields; one says `Actor`, one
  `Id`.
- `GlobalValue`, `HostGlobal` (the same plus `Clock`) and `SystemQuestState::Global` (`Id`, `Value` again).
- `ActorData` is `ActorValues` + `IsDead`; `CharacterSpawn` carries those two fields inline instead.
- `AiTarget` and `ScriptForm`: both a session id and a `GameId`, "an actor in the session, else a form".
- `PlayerRecord::Perk` is borrowed by `Perks`, so `Perks.h` includes the whole player record.
- Places: `ObjectChange::Placement`, `ActorWhereabouts`, and `PlayerRecord`'s
  `Cell`/`WorldSpace`/`Position`.

"Passes it on" and "works on it" are judged from where the names appear, not from reading each service.

## Everything, one line each

### Messages and bodies

Every body below stays in encoding, in its feature's messages file. "Named in": the folders of `Code/sync`,
and ENGINE, PLUGIN or HARNESS, whose production code names the body or one of its messages. Messages the
engine names are port arguments (`IHostEngine::TransferContainer(const ContainerTransferRequest&, ...)`).

**ActorStateMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `ActorPerks` | ActorPerksRequest, NotifyActorPerks | actorstate |
| `ActorValueChanges` | RequestActorValueChanges, NotifyActorValueChanges | actorstate |
| `ActorMaxValueChanges` | RequestActorMaxValueChanges, NotifyActorMaxValueChanges | actorstate |
| `DeathStateChange` | RequestDeathStateChange, NotifyDeathStateChange | actorstate |
| `HealthChange` | RequestHealthChangeBroadcast, NotifyHealthChangeBroadcast | actorstate |

**AnimationMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `GraphOpsBatch` | GraphOpsRequest, NotifyGraphOps | animation |
| `GraphSync` | GraphSyncRequest, NotifyGraphSync | animation |
| `GraphSyncPoint` | GraphSyncPointRequest, NotifyGraphSyncPoint | animation, ENGINE |

**CharacterMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `ActorName` | NotifyActorName | characters |
| `ClaimMember` | (none: a field of Claim) | characters |
| `Claim` | ClaimRequest, NotifyClaim, NotifyClaimRefused | actorstate, characters, combat, mounts |
| `ActorGiveBack` | ActorGiveBackRequest, NotifyActorGiveBack | characters, combat |
| `Record` | RecordRequest, NotifyRecord | characters, core |
| `RecordAsk` | RecordAskRequest, NotifyRecordAsk | characters, core |
| `AnnounceCharacter` | AnnounceCharacterRequest | characters, HARNESS |
| `CharacterSpawn` | NotifyCharacterSpawn | actorstate, characters, core, death, game, magic, mounts, travel |
| `RemoveCharacter` | NotifyRemoveCharacter, RequestRemoveCharacter | actorstate, characters, core, magic |
| `Respawn` | NotifyRespawn | characters |
| `RespawnRequest` | RequestRespawn | characters |

**CombatMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `MeleeStagger` | MeleeStaggerRequest, NotifyMeleeStagger | combat |
| `TrapContact` | TrapContactRequest | combat, game, ports, ENGINE |
| `TrapHit` | TrapHitRequest, NotifyTrapHit | combat, ENGINE |
| `ProjectileLaunch` | ProjectileLaunchRequest, NotifyProjectileLaunch | combat, magic |

**CrimeMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `Crime` | CrimeRequest | crime, game, ENGINE |
| `CrimeState` | NotifyCrimeState | crime |
| `LockCrime` | NotifyLockCrime | crime |
| `NotifyCrimeConfiscation` | NotifyCrimeConfiscation | crime |
| `StealthEye` | NotifyStealthEye | crime |

**DeathMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `PlayerDeath` | PlayerDeathRequest | death |
| `PartyDeath` | NotifyPartyDeath | death |
| `PlayerRespawn` | NotifyPlayerRespawn | death |
| `PartyReload` | NotifyPartyReload | join |
| `PlayerPerished` | NotifyPlayerPerished | core, death |

**DialogueMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `Dialogue` | DialogueRequest, NotifyDialogue | dialogue |
| `Subtitle` | SubtitleRequest, NotifySubtitle | dialogue |
| `DialogueSkip` | DialogueSkipRequest, NotifyDialogueSkip | dialogue |
| `DialogueHighlight` | DialogueHighlightRequest, NotifyDialogueHighlight | dialogue |
| `DialogueStartRequest` | DialogueStartRequest | dialogue |
| `DialogueOpened` | DialogueOpenedRequest | dialogue |
| `DialogueOptionsRequest` | DialogueOptionsRequest | dialogue |
| `DialoguePick` | DialoguePickRequest | dialogue |
| `DialogueClose` | DialogueCloseRequest | dialogue |
| `DialogueJoin` | DialogueJoinRequest | dialogue |
| `DialogueStartFailed` | DialogueStartFailedRequest | dialogue |
| `DialogueStart` | NotifyDialogueStart | dialogue |
| `DialogueOpen` | NotifyDialogueOpen | dialogue |
| `DialogueList` | NotifyDialogueList | dialogue |
| `DialoguePicked` | NotifyDialoguePicked | dialogue |
| `DialogueClosed` | NotifyDialogueClosed | dialogue |
| `DialogueFace` | NotifyDialogueFace | dialogue |
| `DialogueRefused` | NotifyDialogueRefused | dialogue |

**FollowerMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `FollowerTrade` | NotifyFollowerTrade | followers |
| `FollowerTradeClosed` | FollowerTradeClosedRequest | followers |

**ItemMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `PartyGold` | NotifyPartyGold | items, join, PLUGIN |
| `PartyItem` | NotifyPartyItem | items |
| `ItemGift` | NotifyItemGift | items |
| `PartyItems` | NotifyPartyItems | items |
| `Recipes` | RecipesRequest, NotifyRecipes | core, items |
| `ContainerTransfer` | ContainerTransferRequest | game, items, ports, ENGINE |
| `DropItem` | DropItemRequest | items, ports, ENGINE |
| `ItemDropped` | NotifyItemDropped | items, world |
| `PickUpRequest` | PickUpRequest | items, ports, ENGINE |
| `PickUp` | NotifyPickUp | items, ports, world, ENGINE |
| `InventoryChanges` | NotifyInventoryChanges | characters, items |
| `InventoryChangesRequest` | RequestInventoryChanges | items |

**JoinMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `AuthenticationRequest` | AuthenticationRequest | core, game, join, HARNESS |
| `AuthenticationResponse` | AuthenticationResponse | core, game, join |
| `PlayerRecordRequest` | PlayerRecordRequest | characters, join |
| `SaveHeld` | SaveHeldRequest | join |
| `SaveChunk` | NotifySaveChunk | join |
| `CharacterChoices` | NotifyCharacterChoices | join |
| `SaveWaiting` | NotifySaveWaiting | join |

**MagicMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `InterruptCast` | InterruptCastRequest, NotifyInterruptCast | magic |
| `AddTarget` | AddTargetRequest, NotifyAddTarget | magic |
| `RemoveSpell` | RemoveSpellRequest, NotifyRemoveSpell | magic |
| `ActiveEffects` | RequestActiveEffects, NotifyActiveEffects | characters, magic |
| `EffectFlash` | EffectFlashRequest, NotifyEffectFlash | magic |
| `Summon` | SummonRequest | game, magic, ports, world, ENGINE |

**MountMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `Mount` | NotifyMount, NotifyMountRefused, BoardRequest, | mounts |
| | NotifyBoard, UnboardRequest, NotifyUnboard, | |
| | DismountRequest, NotifyDismount | |

**MovementMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `ReferencesMove` | NotifyReferencesMove, ReferencesMoveRequest | animation, characters, core, movement |

**PhysicsMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `BodyStates` | BodyStatesRequest, NotifyBodyStates | physics |

**ScriptMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `RoutedCall` | RoutedCallRequest, NotifyRoutedCall | characters, game, ports, scripts, ENGINE |
| `CallEnded` | CallEndedRequest, NotifyCallEnded | scripts |
| `PlayerNativeResult` | PlayerNativeResultRequest, NotifyPlayerNativeResult | game, scripts, world |
| `SystemQuests` | SystemQuestsRequest, NotifySystemQuests | scripts, PLUGIN |
| `StoryEventRequest` | StoryEventRequest | scripts, world |

**SessionMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `PlayerName` | NotifyPlayerName | core |
| `ChatMessageBroadcast` | NotifyChatMessageBroadcast | core, dialogue, followers, items, join, PLUGIN |
| `SendChatMessage` | SendChatMessageRequest | core, PLUGIN |
| `PlayerJoined` | NotifyPlayerJoined | core, join |
| `PlayerLeft` | NotifyPlayerLeft | core, join, scripts |
| `PlayerLevel` | NotifyPlayerLevel | characters, core |
| `PlayerLevelRequest` | PlayerLevelRequest | core |
| `SettingsChange` | NotifySettingsChange | core, death, join |

**TimeMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `TimeScale` | NotifyTimeScale, TimeScaleRequest | time |
| `TimeSettings` | NotifyTimeSettings | time |
| `SetTimeCommand` | SetTimeCommandRequest | time |
| `WeatherChange` | NotifyWeatherChange | time |
| `WeatherRegion` | WeatherRegionRequest | time |
| `Wait` | WaitRequest | time |
| `WaitState` | NotifyWaitState | time |
| `WaitWorldRequest` | WaitWorldRequest | time |
| `WaitWorld` | NotifyWaitWorld | time |

**ToolMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `BugReport` | BugReportRequest, NotifyBugReport | tools, PLUGIN |
| `DevCommand` | DevCommandRequest, NotifyDevCommand | tools |

**TravelMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `PartyTravel` | NotifyPartyTravel, PartyTravelRequest, PartySummonRequest | death, travel |
| `PartySummon` | NotifyPartySummon | death, travel |
| `Leash` | NotifyLeash | travel |
| `TravelTime` | TravelTimeRequest | time, travel |
| `EnterCell` | EnterCellRequest | characters, core, death, travel |
| `SetWaypoint` | NotifySetWaypoint, RequestSetWaypoint | travel |
| `RemoveWaypoint` | NotifyRemoveWaypoint, RequestRemoveWaypoint | travel |

**WorldMessages.h**

| Body | Messages | Named in |
|---|---|---|
| `Activate` | ActivateRequest | world |
| `CellState` | CellStateRequest | ports, world, ENGINE |
| `ConsoleCommand` | ConsoleCommandRequest | world |
| `ContainerChange` | ContainerChangeRequest | world |
| `LockChange` | LockChangeRequest | world |
| `Globals` | NotifyGlobals | world |
| `Quests` | NotifyQuests | world |
| `ObjectChanges` | NotifyObjectChanges | time, world |
| `ObjectState` | ObjectStateRequest | world |

`ClaimMember` is the one struct in `Payloads` that is not a body. Seven messages are named only in `Host*`
files (`TrapHitRequest`, `DialogueOpenedRequest`, `DialogueOptionsRequest`, `DialogueStartFailedRequest`,
`NotifyDialogueStart`, `NotifyDialogueFace`, `PlayerNativeResultRequest`): the host's game sends them to
itself over the in-process route, or `HostConversation` is the sender. All are sent and handled.

### Values every feature shares (stay in encoding, `Values/`)

"Bodies of": the messages files whose bodies name the type directly.

| Type (header) | What it is | Bodies of | Other users |
|---|---|---|---|
| `GameId` | a form, the same id in every game | 18 files | every feature; engine 142 uses |
| `Vector3_NetQuantize` | a position, quarter units | Character, Death, Travel | characters, travel |
| `Rotator2_NetQuantize` | pitch and heading, 16 bits each | Character | characters |
| `ActionEvent` + its codec | an action an actor took | Character, Travel | animation, combat, engine |
| `Inventory`, `::Entry`, `::EffectItem` | an actor's stacks | Item, World, Crime | items, core, engine 140 |
| `MagicEquipment` | hands' spells and shout | (in `Inventory`) | engine, `IFormBridge` |
| `ActorValues` | three maps by actor value | Character | actorstate, engine |
| `ActorData` | `ActorValues` + `IsDead` | Character, Travel | characters |
| `ActorWhereabouts` | where a given-up actor went | Character | characters, combat |
| `Tints` | a face's tint layers | Character | characters, engine |
| `Perks` | perk ranks, added spells | ActorState, Character | actorstate, engine |
| `Recipe` | a player-made potion | Item | core `RecipeBook`, engine |
| `RecordKind`, `RecordPart`, `RecordParts` | a part's envelope | Character | core, game, 6 features |
| `TimeModel` | the calendar and time scale | Time, Join | time, ports, engine, common |
| `ScriptForm`, `ScriptValue`, `ScriptCall` | a Papyrus value between games | Script | core, scripts, engine |
| `CallTo`, `CallControls` | where a routed call goes | Script | scripts, engine |
| `LocalForm`, `LocalValue`, `LocalCall` | the same, one game's ids | none: not sent | engine, scripts, game |
| `BodyKey`, `BodyFrame`, `BodyPose` | a physics body's state | Physics | physics, engine, ports |
| `BodyState`, `BodyAuthor` | a body on the stream | Physics | physics |
| `SeqAfter()` | a rule: sequence order | none | physics (3 uses) |
| `GraphSeed`, `GraphPick`, `GraphOp`, | a graph's inputs, and their codec | Animation | animation, engine |
| `GraphOpsRun`, `GraphOpFrame`, `GraphOps` | | | |

`LocalValue` and `LocalCall` share `ScriptValueOf<>` with the wire's types, so they stay with them.
`SeqAfter` belongs in `sync/physics`.

### Values one feature's bodies use (stay in encoding, `Values/`)

One feature on the wire, but named by core or the engine too, so not folded into the messages file.

| Type (header) | Bodies of | Other users |
|---|---|---|
| `DialogueOption`, `DialogueOptions`, `PlayerDialogueOptions` | Dialogue | dialogue, harness |
| `CharacterSummary` | Join | join, game |
| `Mods` | Join | core `LoadOrder`, engine `RunningGame` |
| `GameVersions` | Join | core `JoinRefusal`, engine |
| `PlayerRecord` (+ `Skill`, `Perk`, `Value`, `Worn`) | Join | join, core, characters, engine |
| `PlayerKnowledge` | (in `PlayerRecord`) | join's port, engine |
| `PlayerOwnState` | (in `PlayerRecord`) | core `PlayerOwn`, engine |
| `Movement` | (in `ReferenceUpdate`) | movement |
| `ReferenceUpdate` | Movement | none by name |

### Types wedged into messages files

| Type | In | Fields of | Other users | Belongs |
|---|---|---|---|---|
| `CrimeAction` | Crime | `Crime` | crime, engine | `Values/Crime.h` |
| `CrimeItem`, `CrimeItemOwner` | Crime | `Crime` | engine `CrimeBridge` | `Values/Crime.h` |
| `CrimeGold`, `CrimeReport` | Crime | `CrimeState` | crime, engine | `Values/Crime.h` |
| `CrimeConfiscation` | Crime | none: no `Fields` | crime's port, engine | `sync/crime` |
| `PartyDeathPlayer` | Death | `PartyDeath` | `death/HostDeath.h` | stays, top of file |
| `WaitAction`, `WaitPhase` | Time | `Wait`, `WaitState` | time | stays, top of file |
| `StoryEvent` (+ `Member`) | Script | `StoryEventRequest` | scripts, ports, engine | `Values/StoryEvent.h` |
| `ChangedReference` | World | `CellState` | world, game, ports, engine | `Values/WorldState.h` |
| `GlobalValue` | World | `Globals` | world, ports, engine | `Values/WorldState.h` |
| `HostGlobal` | World | none: no `Fields` | `IHostEngine`, world, engine | `sync/ports` |
| `QuestState`, `QuestObjective`, | World | `Quests` | world, ports, engine, harness | `Values/WorldState.h` |
| `QuestAliasFill`, `QuestLocationFill` | | | | |
| `ObjectChange` (+ `Kind`, | World | `ObjectChanges`, | world 54, items, time, | `Values/ObjectChange.h` |
| `Placement`, `ItemCount`) | | Item bodies | engine 150 | |

### What no message names (leaves encoding)

| Type | What it is | Written by | Read by | Belongs |
|---|---|---|---|---|
| `ActorAiState`, `AiTarget` | part `kAiState` | `AiStateService` | actorstate, death, | `sync/actorstate` |
| | | | scripts, characters, game | |
| `ActorStatePart` | part `kActorState` | `ActorStateService` | actorstate, | `sync/actorstate` |
| | | | `animation/ActorStateRules.h` | |
| `Factions`, `Faction` | part `kFactions` | the bridge, through | actorstate, engine | `sync/actorstate` |
| | | `ActorStateService` | | |
| `ItemsPart` | part `kItems` | `InventoryService`, | items, `core/CopyRecords` | `sync/core` |
| | | `core/ItemsParts` | | |
| `RidePart` | part `kRide` | `MountService` | mounts, `HostRides` | `sync/mounts` |
| `CastPart`, `HeldCast` | part `kCast` | `MagicService` | magic | `sync/magic` |
| `RagdollPart` | part `kRagdoll` | `BodyService` | physics, `HostAuthority` | `sync/physics` |
| `SystemQuestState` | a blob in | engine `SystemQuests` | `core/SystemQuestBlob.h`, | `sync/core` |
| | `PlayerRecord::Extras` | | engine, harness | |
| `WeaponState`, `HandsUp()`, | an enum and rules, | nobody | animation, actorstate | `sync/animation` |
| `ShowsHandsUp()`, `IsAnimating()` | never serialized | | | |

`kName`, the eighth kind, has no struct: its bytes are the name. Layering: every move above is into sync,
and every user is sync, the engine, the harness or a test that already builds sync, so no include points
upward. `engine/Actor.h` would include `<actorstate/Factions.h>`; the engine already includes
`sync/actorstate` 8 times. `RagdollPart` keeps including `BodyPose` from encoding, which is downward.

### Top-level headers and `Wire/`

| Name | What it is | Users | Belongs |
|---|---|---|---|
| `Opcodes.h`: the two lists, `RequestOpcode`, | every message's opcode | `Wire/`, core, game | stays |
| `NotifyOpcode`, `RequestName`, `NotifyName` | and name | | |
| `PartySize.h`: `kMaxPartyPlayers` | a list bound | Death, Dialogue; join, engine, network | stays |
| `ChatMessageTypes.h`: `kChatMaxLength` | a text bound | core, plugin | stays |
| `ChatMessageTypes.h`: `ChatMessageType` | an unscoped enum | `SessionMessages.h` only | into that file |
| `Wire/Buffer`, `Serialization` | bits, varints, strings | all of encoding; core, animation | stays |
| `Wire/Archive.h` | `Fields`' two archives, the wrappers, | every struct; sync through | stays |
| | `ToBytes`/`FromBytes`, `Quantized` | `ToBytes`/`FromBytes` | |
| `Wire/Quantize.h` | `Fixed`, `Angle`, `Rotation` fields | `BodyFrame`, `Movement`, the two | stays |
| | | `_NetQuantize` types | |
| `Wire/Message.h` | `RequestMessage`, `NotifyMessage`, | every message; core, game | stays |
| | `MessageOf`, `MessageFrom`, `MessageAs` | | |
| `Wire/MetaMessage.h` | a 10-line tag type | the two factories | into the factories |
| `Wire/*MessageFactory` | opcode to message | core, tests | stays |
| `Wire/ActionEventCodec.cpp`, | codecs of three values | linked | stays (see open questions) |
| `GraphOpsCodec.cpp`, `ScriptValueCodec.cpp` | | | |

## Logic that is not data

CLAUDE.md asks for "no logic, no .cpp" in a payload struct. A `Fields` that clamps or fixes up what it read
(`CrimeItemOwner`, `Payloads::Crime`'s shared budget, `StealthEye`, `BodyState`) is wire format and fine.
These are not:

| Where | What | Users |
|---|---|---|
| `Inventory::Entry` | `CanBeMerged`, `IsSameEnchantment`, `IsExtraDataEquals`, | engine 19 lines, 7 files, |
| | `ContainsExtraData`, `IsWorn`, and a hand-written `==` | sync 5 lines, 3 files |
| `ObjectChange` | `PackPlacement`, `UnpackPlacement`, `PackContents`, | engine 4 uses, |
| | `UnpackContents`, `Append`, `Load`: a second serializer | `world/WorldStateLog.h` 1 |
| `ObjectChange` | `HasData`, `HasItem`, `HasStacks` | its own `Fields` |
| `StoryEvent` | `TypeOf("CLOC")` | engine, tests |
| `WeaponState.h` | `HandsUp`, `ShowsHandsUp`, `IsAnimating` | sync only |
| `BodyFrame.h` | `SeqAfter` | `sync/physics` only |
| `Payloads::PartyGold` | `kGold`, gold's form id | items 6 uses, plugin 1 |

`Inventory::Entry`'s rules cannot leave on their own: its `==` is built from them, and every body that holds
a stack compares with it. `ObjectChange::Placement` already has `Fields`; the hand-rolled packing beside it
writes the same data a second way into `Data`.

## Dead and near-dead

| What | Evidence |
|---|---|
| `AnnounceCharacter::IsMount` | written at `characters/CharacterServiceSpawn.cpp:459`; no read anywhere |
| | (`grep -E '(\.\|->)IsMount\b[^(]'`: that line and the test's fill) |
| `PlayerRespawn::AnchorId` | written at `death/HostDeath.cpp:193`; read only by |
| | `tests/host_authority/session_tests.cpp:420` |
| 88 of 175 includes of `Structs/` | the including file names no type the header declares. Ten messages |
| inside encoding | files share one pasted block (`BodyFrame`, `GraphOps`, `Inventory`, `Perks`, `Recipe`, |
| | `RecordPart`, `ScriptValue`, `ActorWhereabouts`); `CharacterMessages.h` includes |
| | `Factions.h` for nothing; `WorldMessages.h` includes `<deque>`, `<list>`, `<queue>` |
| `tests/encoding.cpp:40` | includes `SystemQuestState.h` and never names it |
| about 30 includes outside | same test: `MovementMessages.h` 5, `ActionEvent.h` 4, `GameVersions.h` 3, ... |
| 19 design docs | cited in encoding's comments, absent from `docs/`: `one-simulator.md`, |
| | `copy-contract.md`, `join-flow.md`, `physics-sync.md`, `shared-dialogue.md`, ... |
| `Faction.h` | not dead: `Factions.h` includes it with quotes; `Factions` is its only user |
| opcodes | none unused |

The field scan only catches a field whose name is rare. A field called `Id` or `Count` that nobody reads
would not show; nothing here says there are none.

## What TPTests round-trips

- `encoding_fields.cpp` with `encoding_golden.h`: every message, filled deterministically, through its
  factory, against 167 recorded lines. All 167 lines are messages; no part and no bare type has one.
- `encoding_fields_fill.h`: hand-written fills for 15 values and 11 messages or bodies. All are types that
  stay.
- `encoding.cpp`: 28 cases. 22 are about the buffer, messages and values that stay. Six round-trip what
  leaves: two for `ActorAiState`, and one each for `RidePart`, `CastPart`, `RagdollPart` and
  `ActorStatePart`. "A record part longer than 64 KB" tests the envelope and stays.

What moves with what: each of the six cases goes beside its part as `<name>_tests.cpp` (UnitTests builds
those; `sync/core/items_part_tests.cpp` is already there for `ItemsPart`). TPTests links only
`SkyrimEncoding` and sees only `Code/encoding`; it must not gain a sync include, and with this it does not
need one. No golden line changes in the moves. A golden line changes only if a body's fields change (the two
dead fields) or a message is renamed (the line's key is the message's name).

## The recommended layout

```
Code/encoding/
  Opcodes.h  PartySize.h  ChatMessageTypes.h
  Wire/        how bytes are written: buffer, archive, quantize, message base, factories, codecs
  Messages/    20 <Feature>Messages.h: one `namespace Payloads` block, then the message lines
  Values/      what bodies' fields are made of, and the ports speak: GameId, Inventory, BodyFrame...
Code/sync/
  actorstate/  + ActorAiState.h  ActorStatePart.h  Factions.h
  core/        + ItemsPart.h  SystemQuestState.h
  mounts/      + RidePart.h       magic/    + CastPart.h
  physics/     + RagdollPart.h    animation/ + WeaponState.h
  crime/       + CrimeConfiscation (in ICrimeBridge.h)
  ports/       + HostGlobal (in IHostEngine.h)
```

Three rules, each checkable:

1. `Messages/`: a file is includes, then at most a few top-level types only this feature names, then one
   `namespace Payloads` block of bodies, then the `MessageOf` lines. Nothing else has an opcode.
2. `Values/`: every header is reached from some messages file. What no message names is not here.
3. Encoding includes nothing from sync, the engine, the plugin or the harness.

`CrimeMessages.h` today, bodies cut to their names:

```cpp
struct CrimeItemOwner {...};
struct CrimeItem {...};
enum class CrimeAction : uint8_t {...};
namespace Payloads { struct Crime {...}; }
struct CrimeRequest final : MessageOf<Payloads::Crime, kCrimeRequest> {};
struct CrimeGold {...};
struct CrimeReport {...};
namespace Payloads { struct CrimeState {...}; }
struct NotifyCrimeState final : MessageOf<Payloads::CrimeState, kNotifyCrimeState> {};
namespace Payloads { struct LockCrime {...}; }
struct NotifyLockCrime final : MessageOf<Payloads::LockCrime, kNotifyLockCrime> {};
struct CrimeConfiscation {...};                       // no Fields: the port's type
namespace Payloads { struct NotifyCrimeConfiscation {...}; }
struct NotifyCrimeConfiscation final : MessageOf<Payloads::NotifyCrimeConfiscation, ...> {};
namespace Payloads { struct StealthEye {...}; }
struct NotifyStealthEye final : MessageOf<Payloads::StealthEye, kNotifyStealthEye> {};
```

After:

```cpp
// Values/Crime.h
enum class CrimeAction : uint8_t {...};
struct CrimeItemOwner {...};
struct CrimeItem {...};
struct CrimeGold {...};
struct CrimeReport {...};

// sync/crime/ICrimeBridge.h
struct CrimeConfiscation {...};

// Messages/CrimeMessages.h
#include <Values/Crime.h>
namespace Payloads
{
struct Crime {...};
struct CrimeState {...};
struct LockCrime {...};
struct CrimeConfiscation {...};                       // was NotifyCrimeConfiscation
struct StealthEye {...};
} // namespace Payloads

struct CrimeRequest final : MessageOf<Payloads::Crime, kCrimeRequest> {};
struct NotifyCrimeState final : MessageOf<Payloads::CrimeState, kNotifyCrimeState> {};
struct NotifyLockCrime final : MessageOf<Payloads::LockCrime, kNotifyLockCrime> {};
struct NotifyCrimeConfiscation final : MessageOf<Payloads::CrimeConfiscation, kNotifyCrimeConfiscation> {};
struct NotifyStealthEye final : MessageOf<Payloads::StealthEye, kNotifyStealthEye> {};
```

What it costs:

- 746 include lines name `Structs/` today, in 362 files (215 lines inside encoding, 353 in sync, 38 in the
  engine, 127 in tests, 13 elsewhere): 394 become `Messages/`, 309 `Values/`, 43 a sync folder. One `sed`
  each.
- 10 headers move to sync; 6 test cases move to 5 new `*_tests.cpp`.
- 20 messages files are regrouped (92 namespace blocks become 20); 16 types move to 4 new `Values/` headers,
  2 to sync. A file that reaches those types through the messages header keeps compiling: the messages
  header includes the new one.
- About 20 lines of CLAUDE.md, `docs/` and `scripts/` name `Structs/` or the paths.
- No build file changes: encoding globs `**.h` and `**.cpp`, sync `**.cpp`.

### The alternative that lost

Keep `Structs/`, move only the ten headers out, tidy the namespaces. It touches 36 files instead of 362 and
fixes the "what even are parts" question. It lost because the folder still mixes what has an opcode with
what does not, so rule 1 and rule 2 stay rules about file names instead of folders, and the reader's first
question (which of these are messages?) still needs a grep. The rename is one mechanical commit; the user
prefers those large.

## The work

1. **Pure moves.** The ten headers to sync with their six test cases; `Structs/` to `Messages/` and
   `Values/`; every include line; the paths in CLAUDE.md and docs. No line inside a struct changes, no
   golden line changes. Gate: `scripts/check.sh`.
2. **Edits inside encoding, no wire change.** One `Payloads` block per file; the 16 wedged types to
   `Values/`, `CrimeConfiscation` and `HostGlobal` to sync; `ClaimMember` out of `Payloads`; the unused
   includes deleted; `MetaMessage.h` and `ChatMessageType` folded in; `SeqAfter` to `sync/physics`; stale
   comments (the 19 missing docs, "server id" in `GraphOps.h:44`, `s_clientMessageExtractor`). The three
   checks below, in the same PR so it lands green. No golden line changes.
3. **Wire and behaviour (only what the open questions approve).** The two dead fields; `ObjectChange`'s
   packing; the renames. Golden lines change here and only here.

## What enforces it afterwards

- `scripts/check_layout.py`: add `encoding` (and `common`, `network`) to the places it reads, and three
  counts that must be 0: encoding includes a layer above it; a header in `Values/` no messages file reaches;
  a top-level struct in `Messages/` after the `Payloads` block that is not a `MessageOf` line. The second is
  the reachability walk this audit ran; today it reports the ten headers.
- `scripts/lint.py` (`scripts/lint/ast_rules.txt`): one AST rule, a struct with `Fields` under
  `Code/encoding` has no other member function except `operator==`, `operator<=>`, `operator bool` and
  constructors. Today it would report `Inventory::Entry`, `ObjectChange`, `StoryEvent::TypeOf` and
  `GameId::LogFormat`; it lands when question 2 is settled.
- Unused includes: `misc-include-cleaner` is not in `Code/.clang-tidy` (`misc-unused-*` does not cover it).
  Turning it on for `Code/encoding` alone keeps the 88 from coming back.
- TPTests already fails on a message with no golden line and on a count mismatch against `Opcodes.h`.

## Open questions

1. **Split `Structs/` in two, or keep the folder?** Recommend the split, in PR 1.
2. **`Inventory::Entry`'s rules.** Recommend they stay, as the one stated exception: "the same stack" is
   what its `==` means on the wire, and 12 files call them. The AST rule then lists the exception by type
   name in the rule itself.
3. **`ObjectChange`'s second serializer.** Recommend replacing `PackPlacement`/`PackContents` with `Fields`
   on `Placement` and `ItemCount` through `Wire::ToBytes`, in PR 3. It changes what `Data` holds, so the
   host's rows and the guests must agree: same build, which a session already requires. Not read: whether a
   save keeps `Data`.
4. **The two dead fields.** Recommend deleting `IsMount`. `AnchorId` has a test asserting it, so someone
   meant it: recommend asking whether the guest was to stand beside the anchor, and deleting it if
   `Position` already says so.
5. **Part names.** Two parts are not called parts (`ActorAiState`, `Factions`) and `RecordPart` is the
   envelope, not a part. Recommend `AiStatePart` and `FactionsPart` when they move; `RecordPart` keeps its
   name.
6. **Message names.** 68 requests end in `Request`, 10 begin with it (`RequestRespawn`,
   `RequestInventoryChanges`, ...); one notification is `AuthenticationResponse`; ten bodies end in
   `Request`, most because the notification's body took the plain name. Recommend renaming the 10 to the
   suffix form in PR 3 (ten golden keys, a `sed`), and leaving the rest.
7. **`Vector3_NetQuantize`, `Rotator2_NetQuantize`.** The only names in this style. `Wire::Fixed` and
   `Wire::Angle` already quantize a plain `glm` field (`BodyFrame` does it that way), so the two wrapper
   types are a second way to do one thing. Recommend leaving them for now: about 15 files, and their `==`
   (equal on the wire) is used.
8. **The three codecs in `Wire/`.** They are feature code in the folder that is otherwise generic. Recommend
   leaving them: CLAUDE.md already says a codec is `Wire/<Name>Codec.cpp`, and they need the buffer's
   internals.
9. **`common/DateTime.h` includes `encoding/Structs/TimeModel.h`.** Common sits under encoding in the build
   (encoding adds `../common`), so this include points upward. Recommend moving `DateTime.h`'s use into
   `sync/time`, its only caller's layer; not read: who else includes `DateTime.h`.

## Smaller things a new reader trips on

- `TimeSettings::timeModel` is the only lower-case field; `TimeModel.h:9` has `using Wire::Buffer;` at
  global scope in a header, `Wire/Message.h:11` `using Wire::Serialization;`.
- `ActionEvent::ActorId` is "not on the wire" inside a wire struct. `CrimeConfiscation::Actor` is a form id
  in one caller and a session id in another.
- `Factions.h` includes `"Faction.h"` with quotes; the engine has its own `CrimeEngine::Faction`.
- The messages files include each other: `CharacterMessages.h` includes `MagicMessages.h` for one nested
  struct (`ActiveEffects::Held`), `JoinMessages.h` includes `CharacterMessages.h` and `TimeMessages.h`,
  `ItemMessages.h` includes `WorldMessages.h` for `ObjectChange`. Moving the wedged types to `Values/` cuts
  the last one.
- `HostConversation` is not a host-only rule in the `Host*` sense the other files use; it listens for
  notifications. Outside this audit.
- `EncodingPch.h` pulls `<deque>`, `<list>`, `<queue>`, `<mutex>`, `<functional>` into every encoding file.

## Verified, inferred, not read

Verified by reading or by a targeted grep:

- Every declaration under `Code/encoding` (script), and by reading: all 36 non-message headers, all of
  `CrimeMessages.h` and `CharacterMessages.h`, most of `WorldMessages.h`, `Archive.h`, `Message.h`, one
  factory.
- The 167/167/167 match of messages, opcodes and golden lines; the collisions and their scopes; the record
  parts' writers and readers (every `RecordKind::` and `Wire::ToBytes`/`FromBytes` line outside tests); the
  two dead fields; the nine headers (ten with `Faction.h`) no message reaches; `check_layout.py`'s places.
- Each of the seven one-sided messages, by reading its sender.

Inferred, not confirmed:

- "Named in" columns and use counts are whole-word matches. A common word (`Movement`, `Faction`,
  `Rotation`) also matches unrelated code; where that mattered the files were listed and read, elsewhere the
  count is a ceiling.
- A sender and a handler for each opcode: a pattern match (a `const X&` parameter or a `Relay`/`Listen`; a
  local `X name;`), not a reading of each rule.
- Unused includes: by symbol, not by compiling without them. A header needed only for a macro or a
  transitive type would be miscounted.
- Whether sync works on a value or passes it on.
- Nothing was built; the move's include counts are from the include lines, not from a trial move.

Not read:

- 16 of the 20 messages files beyond what the script extracted (names, bodies, opcodes, nested types).
- `Wire/Buffer.cpp`, `Serialization.cpp`, `Quantize.h`'s bodies and the three codecs.
- The bodies of the test cases in `tests/encoding.cpp` (titles and includes only); `tests/fuzz/`.
- The services in `Code/sync` beyond the lines the greps returned.
- `scripts/lint/ast_rules.txt`, `docs/design/lint.md`, `scripts/dead_code.py`.
