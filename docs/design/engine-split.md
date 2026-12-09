# Splitting Code/engine: engine and hooks

**Done:** PR A (#260, the untangle) and PR B (split and move): see "PR B: what landed" below. The survey that follows
describes `Code/engine` before the split, with its paths as they were.

A survey of `Code/engine` before it is split in two (decision of 2026-12-08). This is a survey only: it changes no
code. Surveyed on `feature/ownership` at 7a2b435ed, before the two refactors in flight land: copy-place (#253,
`Copy/` and one struct per hook) and the conversion of every hook to that form.

```
plugin   starts everything, wires the parts together
   |
hooks    what we do to Skyrim: hook framework, one folder per feature, Copy/, Bridges/
   |
engine   Skyrim as reverse-engineered: structs, offsets, Functions/, one-call wrappers
```

## The findings

**Counts.** `Code/engine` holds 254 `.cpp` and 364 `.h` files. By `.cpp`, with lines:

| Kind | Files | Lines | What |
|---|---|---|---|
| pure engine | 60 | 2.4k | struct members that read fields or make one engine call |
| mixed | 32 | 7.1k | an engine struct's home that also holds hooks or our logic |
| ours | 132 | 22.9k | hooks, event sinks, rules, Papyrus, the hook framework; 36 of them are `Bridges/` (9.5k) |
| dead | 1 | 26 | `BSRandom/BSRandom.cpp` resolves two pointers nothing uses |
| unit tests | 29 | 1.7k | `*_tests.cpp` of the rules that sit in engine |

So the engine layer is about a tenth of the folder today. Most of the work is moving our code out, not cleaning
Skyrim's.

**Our methods on engine structs: about 100.** `Actor` has 126 non-virtual members: 79 wrappers, 44 ours, 3 dead.
`TESObjectREFR`, `PlayerCharacter`, `References`, `TESQuest`, `ExtraDataList`, `EquipManager` and `SaveLoad`
have 150: 109 wrappers, 34 ours (14 of them `ReferenceStates`, a namespace that is ours), 7 dead. Other structs have
about 20 more (`MagicItem::SessionEffects`, `TESNPC::Create`, `ModManager::Place`, ...).

**The five kinds of crossing:**

1. **Our methods and data on engine structs.** These are the ~100 methods above. Then there is `Actor::GetExtension`
   with 141 call sites, and our statics on structs, such as `Sky`'s held weather and `PlayerCharacter`'s pick-up
   gate.
2. **Wrappers that lean on our hooks.** This kind is hard to see. There are two forms:
   - A wrapper raises one of our guard flags (`Scoped*Override`, `sync/items/Overrides.h`, included by 26 engine
     files) so that our own hook lets the call through. The 7 `EquipManager` calls, `TESObjectREFR::MoveTo`,
     `RemoveAllItems` and `Activate`, and `ExtraDataList::GetByType` all do this.
   - A wrapper calls a hook's trampoline to skip the hook: `BSTimer::SetSharedMultiplier`, `Sky::FadeTo`,
     `SubtitleManager::ShowSubtitle`, `ModManager::CreateReference`/`Spawn`, `TimeData::Advance`,
     `BGSSaveLoadManager::Load`, `MagicTarget::AddTarget`, `ActorMediator::PerformAction`,
     `TESObjectREFR::SetRotation`/`LockChange`/`Activate`, `PlayerCharacter::SetWaypoint`/`RemoveWaypoint`,
     `Actor::DropObject`/`RemoveSpell`/`GetOwnCurrentScene`. `Memory::Allocate`/`Free` go through our hook
     functions.

   Each of these looks like a thin wrapper but works only with our hook beside it.
3. **Hooks and our code inside the engine folder.** There are 97 files with a `Hooks::Initializer` and 302
   `HOOK_ID`s. 32 of the files also hold an engine struct's home (table below).
4. **Engine headers that speak our types.** `Actor.h`, `TESObjectREFR.h` and 13 more headers include encoding's
   `Structs/` (`Inventory`, `Factions`, `Recipe`, ...). 12 headers include sync, for `PoseBone`, `BodyRead`,
   `SaveList::Limit`, `SameName` and others.
5. **Upward includes.** 16 includes from engine reach the plugin (`Breadcrumbs`, `CrashHandler`, `HeapHistory`,
   `RenderSystemD3D11`, `Ui/`), and 2 reach the harness (`HotReload/Handoff.h`).

`ClientPch.h` makes all of this invisible to an include scan. It forces `Hooks/FunctionHook.h`,
`Hooks/Initializer.h`, `Hooks/JitAssembly.h` and `core/TaskQueue.h` into every file, so an engine file can install
a hook without including anything.

**Surprises:**

- **No include cycles.** No engine struct header includes a hook header, and no sync header includes the engine.
- **ActorExtension needs no opaque slot.** Our hook on the form allocator (`Memory.cpp`, 68115) grows every
  `sizeof(Actor)` and `sizeof(PlayerCharacter)` allocation and places the extension after the engine object
  (`ExActor : Actor, ActorExtension`). The engine layer keeps nothing for it. Only `Actor::GetExtension`,
  `AsExActor` and `AsExPlayerCharacter` sit on the struct, and they become a free `ExtensionOf(Actor&)` in hooks.
- **Many sync includes in engine are leftovers.** `Actor.cpp` includes 17 sync headers it does not use,
  `TESObjectREFR.cpp` 9, and `TESQuest.cpp`, `SaveLoad.cpp`, `References.cpp`, `Utils.h` and `Actor.h`
  (`combat/ActorUpkeep.h`) a few each. A fifth of the 452 "engine uses sync" includes `check_layout.py` counts
  may simply go.
- **An engine struct lives in sync.** `ActorMediator` (a vtable, `Get`, `PerformAction`) is declared in
  `Code/sync/animation/ActorMediator.h`, and only engine files include it.
- **30 header-only rules in engine include no engine header.** Examples are `CopyPackage.h`, `GuestNpcs.h`,
  `ItemMenuGate.h`, `QuestChanges.h`, `JudgedRules.h` and `WornStacks.h`, and most have their unit tests beside
  them. By `docs/architecture.md` ("every decision, no Skyrim header") most of them are sync, not hooks.
- **A folder named for a feature collides with sync on includes.** Includes are written relative to several flat
  roots. A header in `hooks/travel/PartyMarkers.h` and one in `sync/travel/PartyMarkers.h` would both be
  `<travel/PartyMarkers.h>`. Two names collide today (`PartyMarkers.h`, `StoryEvents.h`). On Windows, engine's
  `Combat/`, `Animation/` and `Magic/` already differ from sync's folders only by case.
- **Folders that move whole keep their include strings.** When `Bridges/`, `ActorHooks/`, `ReferenceHooks/`,
  `Hooks/` or `Papyrus/` move from the engine root to the hooks root, `<Bridges/SkyrimBridge.h>` still resolves.
  Those moves need no include edits.

## 1. Every engine .cpp, classified

Pure engine (60): `AI/AIProcess`, `AI/Movement/PlayerControls` (its hook line is commented out),
`AnimationFileManager`, `AnimationObjects`, `BGSCreatedObjectManager`, `BSAnimationGraphManager`, `BSCore/BSSpinLock`,
`Camera/{PlayerCamera,TESCamera,VATS}`, `Combat/CombatController`,
`Components/{TESAIForm,TESCondition,TESContainer,TESSpellList,TESTexture}`, `DefaultObjectManager`,
`DynamicPersistence`, `Effects/ActiveEffect`, `Events/EventDispacther`, `FormFactory`,
`Forms/{ActorValueInfo,Script,TESFaction,TESNPC,TESObjectCELL,TESTopic,TESWorldSpace}`,
`Havok/{AnimationGraphState,hkbNode,hkEventContext,Ragdoll,Raycast,SwingCast}`, `INISettingCollection`,
`Interface/{ConsoleLines,CrosshairPickData,GFxArray,IMenu,MenuCursor}`, `Interface/Menus/{ItemMenus,MessageBoxMenu}`,
`Magic/{EffectItem,MagicCaster,MagicFavorites}`, `Main`,
`Misc/{ActorState,BSFixedString,BSScript,BSString,GameVM,Lock,TaskQueueInterface}`, `NetImmerse/NiAVObject`,
`Primitives`, `RTTI`, `RttiClassName`, `System`, `TES`, `VersionDb`.

Mixed (32). Each row gives the engine part and our part, roughly in lines:

| File | Engine | Ours | Ours goes to |
|---|---|---|---|
| `Actor.cpp` (1379) | 79 wrappers, ~45% | 44 methods, a RemoveSpell hook | hooks, by feature (section 2) |
| `TESObjectREFR.cpp` (999) | 43 wrappers, ~40% | inventory conversion, graph-state blobs, container counts | hooks/items, animation, world |
| `PlayerCharacter.cpp` (397) | 11 wrappers, ~30% | 6 hooks, teleport sink, pick-up gate, `Revive` | hooks/items, travel, death |
| `EquipManager.cpp` (409) | 8 wrappers, ~30% | 7 hooks, equipment events | hooks/items |
| `References.cpp` (183) | 4 wrappers, ~35% | 3 copy-package hooks, `CalculateRealDamage` | hooks/actorstate, combat |
| `Forms/TESQuest.cpp` (153) | 17 wrappers, ~75% | a stage hook, `SetStageWithoutFragments` | hooks/scripts |
| `ExtraData/ExtraDataList.cpp` (226) | 19 wrappers, ~85% | `AliasHold` and party-item reads | hooks/items |
| `SaveLoad.cpp` (170) | 14 wrappers, ~65% | 3 hooks, `WriteId` | hooks/world |
| `Animation.cpp` (288) | `ActorMediator`, action data | 5 hooks, replayed-action flag | hooks/animation, physics |
| `BSGraphics/BSGraphicsRenderer.cpp` (150) | `Renderer::Get`, window (~20) | WndProc, init, overlay, byte patches | hooks/render |
| `BSTimer.cpp` (50) | `Get` | multiplier hook, `TimeScaleEvent` | hooks/time |
| `Combat/CopyCombatGroups.cpp` (301) | `CombatManager` calls (~17) | copy groups, 4 hooks | hooks/Copy |
| `ExtraData/ExtraContainerChanges.cpp` (57) | 3 reads | leveled-items hook and gate | hooks/items |
| `Forms.cpp` (125) | `GetById`, change flags, head parts | `TESNPC::Create`/`Deserialize`, `SetSkipSaveFlag` | hooks/characters |
| `Forms/MagicItem.cpp` (147) | spell kind reads (~100) | session-id effects | hooks/magic |
| `Forms/AlchemyItem.cpp` (49) | the AddPotion call | `RecipeOf`/`Make` | hooks/items |
| `Forms/EnchantmentItem.cpp` (17) | the add calls | `Create(EnchantmentData)` | hooks/items |
| `Havok/bhkCollision.cpp` (356) | body reads and writes (~290) | `BodyPrediction` rule, `ReadBody` | hooks/physics |
| `Interface/UI.cpp` (123) | `UI::Get`, menu lookups (~60) | menu pause swap-call, patches | hooks/fixes, core |
| `Magic/MagicTarget.cpp` (241) | `GetTargetAsActor` | `AddTarget` with JudgedFor, 7 hooks | hooks/magic |
| `Memory.cpp` (132) | `GameHeap::Get` | allocate/free hooks, the extension, heap history | hooks (framework) |
| `Misc/StoryEvents.cpp` (238) | `BGSStoryEventManager::Get` | the `StoryEvents` namespace and hook | hooks/scripts |
| `Misc/SubtitleManager.cpp` (57) | `Get`, `ShowSubtitle` | the subtitle hook | hooks/dialogue |
| `Misc/MenuTopicManager.cpp` (170) | 9 wrappers (~110) | `HasOptions`, `SetOptions`/`Relink` | hooks/dialogue |
| `ModManager.cpp` (137) | `Get`, `GetFormId`, `GetByName` | spawn and explosion hooks, `Place` | hooks/world |
| `Projectiles/Projectile.cpp` (190) | `Launch` (~25) | 2 hooks, `WorldImpact`, a code patch | hooks/combat, magic |
| `Sky/Sky.cpp` (115) | `Get`, weather and region reads (~60) | 3 weather hooks | hooks/time |
| `TimeManager.cpp` (65) | `TimeData::Get` | fast-travel and simulate-time hooks | hooks/time, travel |
| `SaveLoadManager.cpp` (123) | 7 wrappers (~55) | 3 save and load hooks | hooks/join |
| `Utils.cpp` (24) | `ShowHudMessage` | `GetFormBySessionId` | hooks/Bridges |
| `NetImmerse/NiCamera.cpp` (40) | everything | none: an Initializer resolves a pointer | engine, after the resolve becomes `ENGINE_FUNCTION` |
| `Interface/Menus/HUDMenuUtils.cpp` (34) | everything | none: as NiCamera | engine, likewise |

Ours (132). The whole file moves:

- `Bridges/` (36): every file.
- `ActorHooks/` (6) and `ReferenceHooks/` (6): every file.
- Event sinks that post into `World` (14): `ActorValueEvents`, `AiStateEvents`, `ContainerEvents`, `EffectEvents`,
  `FactionEvents`, `GlobalEvents`, `HeadEvents`, `LoadGameEvents`, `MenuEvents`, `PlayerEvents`, `QuestEvents`,
  `ReferenceEvents`, `Papyrus/{ItemEvents,WorldEvents}`.
- `Papyrus/` (12 `.cpp`): every file. None of them is an engine struct's home.
- The hook framework (4): `Hooks/{FunctionHook,PatchJournal}`, `HookSwitch`, `ActorExtension`.
- Copy and guest rules: `CopyAiState`, `GuestNpcs`, `HiddenCopies`, `Havok/CopyRagdollPhysics`,
  `Combat/{MeleeStagger,PartyAggro,RidersPassThrough,Traps,WorldHits}`.
- The rest:
  - `AI/{FollowerTargets,KnockState}`, `ActionClips`, `Audio/EmitterGuard`, `BSCore/{HangLockWatch,LockOrder}`
  - `BSInput/BSInputDeviceManager`, `BSSystem/{BSTaskletManager,BSThread}`, `ConsoleHook`, `CreationStart`
  - `CriticalStage`, `DragonSouls`, `Effects/{DrawnEffects,InvisibilityEffect,SummonCreatureEffect}`, `FarAnimations`
  - `Fixes/{HavokStepFix,PortalGraphFix}`, `FormState`, `Forms/FormChanges`
  - `Havok/{GraphCloneFixes,GraphInternalState,GraphStreamHooks}`, `IAnimationGraphManagerHolder`
  - `Interface/{ItemMenuWatch,LiveMenuHooks,PartyMarkerLabel,PartyMarkers,QuitToMainMenu}`, `Interface/Menus/SkillsMenu`
  - `Magic/ActorMagicCaster`, `MainLoopTasks`, `Misc/{AliasNames,BGSStoryManager,JudgedFor,JudgedRules,KillMoveOdds,PartyArrivals}`
  - `PlayerCollision`, `PlayerHands`, `PlayerSaveState`, `ReferenceStates`, `RunningGame`, `SaveGameHooks`
  - `SaveListHooks`, `StealthEye`

Engine layouts defined inside our files, which move into engine headers first:

- `ObjectiveEvent` (`QuestEvents.cpp`)
- `BSPortalGraphEntry` and `RoomList` (`Fixes/PortalGraphFix.cpp`)
- `TrapData` (`Combat/Traps.h`)
- `BGSStoryEvent*` (`Misc/StoryEvents.h`)
- the local `BSTaskletManager` (`BSSystem/BSTaskletManager.cpp`)

The header-only rules with no engine include (30) are:

- `CheckedPlacement`, `ClipHolds`, `ContainerCount`, `CopyPackage`, `CopyCombat`, `CriticalStageRules`
- `FormChangeRows`, `FreedWornList`, `GameListUnlink`, `GuestNpcs`, `HiddenCopies`, `HitVisualsRules`
- `ItemChanges`, `ItemMenuGate`, `ItemMenuRebuild`, `OpenPose`, `QuestChanges`, `QuestStarts`
- `ScriptAssignments`, `ScriptEquips`, `WornStacks`, `BaseChange`, `CollisionGroups`, `DisplayNames`, `ScriptMotion`
- `Misc/{JudgedRules,PartyArrivals,KillMoveOdds}`, `Interface/{MenuPauseRules,MenuAutoClose}`

## 2. Our methods on engine structs

**W** is a field read or one engine call; it stays in engine. **O** is ours; it becomes a free function in
`hooks/<feature>`, named by its callers. **D** is dead; delete it. Callers are mostly `Bridges/`.

### Actor (W 79, O 44, D 3)

Dead: `DualCastSpell` (declared, no body), `IsCommandedActor` and `IsEssential` (Actor's own; never called).

Ours, by where it goes:

| Goes to | Methods |
|---|---|
| hooks (framework, with `ActorTokens`) | `GetExtension`, `AsExActor`, `AsExPlayerCharacter`, `Ask<Call>`, `IsAskedAsCopy` (`Ask` is gone after #253) |
| hooks/items | `GetActorInventory`, `GetMagicEquipment`, `GetEquipment`, `ShouldWearBodyPiece`, `SetActorInventory`, `SetMagicEquipment`, `UnEquipAll`, `SetWeaponDrawnEx`, `ShowWeaponDrawn`, `DropOrPickUpObject` |
| hooks/actorstate | `GetFactions`, `SetFactions`, `SetActorValues`, `InitiateDoNothingPackage`, `EndReleasedCopyPackage`, `LinkFurnitureGraphs` |
| hooks/movement | `LiesInRagdoll`, `ForcePosition`, `SetBodiesLayer` |
| hooks/characters | `Create`, `IsHeldOnGuest`, `RefuseHeld3D`, `FinishLoad3D`, `ApplyHeld3D`, `FixVampireLordModel` |
| hooks/mounts | `PutOnMount`, `EndRideNow`, `SeatOnMount`, `SitOnMountQuick`, `HoldRider` |
| hooks/death | `Kill`, `KillWithDeathAction`, `KillBesideGraph`, `Respawn`, `Reanimate` |
| hooks/combat | `HoldKill`, `KillBy`, and the free `MarkAngryWithRemotePlayer` declared in `Actor.h` |
| hooks/animation | `EndPairs` |
| hooks/join | `QueueUpdate` |

These are wrappers today but become dead once their only callers move: `New` and `SetLevelMod` (for `Create`),
`GetPerkRank`, `RemoveFromAllFactions`, `OnInteractionSeated`, `SetEssential`, `StartDeferredKill` and
`EndDeferredKill`.

Some members are borderline:

- `PerformPlainly` is one engine call, but through `ActorMediator`, which lives in sync today.
- `DropObject`, `RemoveSpell` and `GetOwnCurrentScene` call a hook's trampoline (crossing kind 2).

### TESObjectREFR (W 43, O 24)

| Goes to | Methods |
|---|---|
| hooks/items | `GetInventory` (both), `SetInventory`, `SetInventoryRetainingQuestItems`, `RemoveNonQuestItems`, `AddOrRemoveItem`, `GetItemFromExtraData`, `GetExtraDataFromItem`, `SetItemExtraData`, `FindCarriedStack`, `GetItemCountInInventory`, `GetContainerCount`, `SetContainerCount`, `GetContainerItems`, `SetPicksLeveledBases`, `SetMovesContainerItems` |
| hooks/animation | `SaveAnimationGraphState`, `LoadAnimationGraphState`, `LoadGraphStateFlags` |
| hooks/world | `SetBaseObject`, `Reload3D`, `RecordMove`, `PickActivatorFurnitureEvent`, `SetLockState` |

### The other structs

- `PlayerCharacter` (W 11, O 6):
  - hooks/travel: `ConsumeTeleported`, `StopTeleportEvents`.
  - hooks/items: `SetPickUpGate`, `PickUpGranted`.
  - hooks/death: `Revive`, `HoldDeathReload`.
  - Dead: `Skills::GetSkillString`.
- `References.h/.cpp`: `GameplayFormulas::CalculateRealDamage` goes to hooks/combat. The `ExActor` and
  `ExPlayerCharacter` structs go to hooks with the extension. `Settings::GetVATSSelectTargetTimeMultiplier` is
  declared, never defined: delete it.
- `TESQuest` (W 17, O 1, D 4): `SetStageWithoutFragments` goes to hooks/scripts. Delete `Disable`, `IsEnabled`,
  `IsActive` and `IsRunning`, which nothing calls.
- `ExtraDataList` (W 19, O 3, D 2): `AliasHold`, `HeldForParty` and `HeldOnlyByDropQuest` go to hooks/items.
  `Set` and `Remove` are declared with no body: delete them.
- `EquipManager` (W 8): all 8 are one call each, but all raise `ScopedEquipOverride` (kind 2).
- `ReferenceStates` (O 14): the whole namespace goes to hooks/world.
- `SaveLoad` (W 14, O 1): `BGSSaveFormBuffer::WriteId` goes to hooks/world.
- Ours, declared on engine structs elsewhere:
  - `BSTimer::SetSharedMultiplier`
  - `ExtraContainerChanges::Data::SetRollsWorldContainers`
  - `BGSStoryManager::SetPicksQuests`
  - `ModManager::{WatchCreated,ExplosionPlaces,Place}`
  - `Projectile::WorldImpact`
  - `MagicTarget::AddTarget(..., bool, bool)`, `AddTargetData::{ShouldSync,IsForbiddenEffect}`
  - `MagicItem::{SessionEffects,NewEffects}`, `AlchemyItem::{RecipeOf,Make}`, `EnchantmentItem::Create(EnchantmentData)`
  - `TESNPC::{Create,Deserialize,Initialize}`, `TESForm::SetSkipSaveFlag`
  - `BGSSaveLoadManager::LimitSaveList`
  - `Ragdoll`'s `HoldCopyRagdollStill`/`QueueCopyBodyFrame`, `bhkCollision`'s `ReadBody`
  - `hkbPoseMatchingGenerator::TakeMatch` (inline, `Havok/hkbNode.h`)
  - `Utils::GetBySessionId`

## 3. Our data on engine structs

- **`ActorExtension`** (77 lines) holds:
  - the copy/player flags
  - replay and pair state
  - the owner's package, scene, combat group, headtrack and effects
  - the furniture links
  - the guest claim, the copy's movement goal, and the hot-reload generation stamp

  It is attached by allocation and reached in three ways:
  - **Allocation:** `Memory.cpp` hooks `GameHeap::Allocate` (68115). It grows `sizeof(Actor)` to
    `sizeof(ExActor)` and `sizeof(PlayerCharacter)` to `sizeof(ExPlayerCharacter)`, then placement-news the
    extension after the engine object.
  - **Lookup:** `Actor::GetExtension` picks the right cast by `formType` and `PlayerCharacter::Get()`, then calls
    `EnsureCurrent()`, which rebuilds the extension after a cog swap.
  - **Readers:** 141 calls in ~45 files, all in engine (Bridges 13 files), in the harness (4 files), and in
    `sync/magic/CastingSafety.h`, a template that calls `apActor->GetExtension()` duck-typed.
  - **What engine keeps:** nothing. The extension lives past the engine's object, so no slot or member is needed.
    `ExtensionOf(Actor&)` and the allocator hook move to hooks together. `Actor.h` loses `GetExtension` and the
    `ExActor` forward declarations. `References.h` loses its include of `ActorExtension.h`, which today pulls
    `animation/` and `magic/` into every user of `References.h`.
  - `PluginUnload.cpp` (harness) packs `sizeof(ExActor)` into the hand-off: it includes hooks, not engine, after
    the split.
- **Statics of ours beside engine structs** move with their hooks:
  - `Sky.h`: `s_pHeldWeather`, `s_pSetWeather`, and `s_shouldUpdateWeather`, which nothing uses.
  - `PlayerCharacter.cpp`: the pick-up gate, teleport sink, queued-travel state, and the death-reload stash.
  - `ReferenceHooks/`: the container and leveled-base gates, the freed worn list, the cancel-animation and
    alias-walk thread-locals.
  - `TESQuest`: the skip-fragments thread-local.
  - `ExtraContainerChanges`: the world-container roll gate.
  - `ReferenceStates`: the deferred destruction map.
- **Guard flags** (`ScopedOverride<T>`, `sync/items/Overrides.h`) are thread-local counters. Wrappers in engine
  raise them and our hooks read them. They belong to hooks: the hook and the call that passes it stay together.

## 4. Engine headers that include sync, encoding or plugin

| Header | Includes | Why | What breaks it |
|---|---|---|---|
| `Actor.h` | `combat/ActorUpkeep.h` | nothing in the header | delete the include |
| `Actor.h` | `Structs/{Inventory,Factions,ActorValues,ActionEvent,MagicEquipment}` | the O methods' types | goes with those methods |
| `Actor.h` | `ActorTokens.h` | `Ask` | gone with #253; the tokens move to hooks |
| `References.h` | `ActorExtension.h` (→ `animation/`, `magic/`) | `ExActor` | `ExActor` moves to hooks |
| `TESObjectREFR.h` | `Structs/Inventory.h` | inventory methods | goes with them (hooks/items) |
| `Havok/BShkbAnimationGraph.h` | `animation/PoseBlend.h` | `Pose()` returns `PoseBone` | an engine `hkQsTransform` span; hooks reinterpret it |
| `Havok/hkbNode.h` | `animation/PoseMatch.h` | `TakeMatch` | free function in hooks/animation |
| `Havok/bhkCollision.h` | `physics/BodyRead.h` | `ReadBody` | move `ReadBody` to `Bridges/BodyReads` |
| `Havok/Ragdoll.h` | `Structs/BodyFrame.h` | `QueueCopyBodyFrame` | its own header in hooks/physics |
| `Misc/BSFixedString.h` | `core/EngineNames.h` | `Is()` uses `SameName` | `SameName` to `Code/common` |
| `SaveLoadManager.h` | `join/SaveList.h` | `LimitSaveList` | method to hooks/join |
| `Utils.h` | `core/ScriptValues.h`, `core/SessionIds.h` | nothing declared needs them | delete; session-id lookups to `Bridges/` |
| `Combat/Traps.h` | `Structs/CombatMessages.h` | `Traps::TakeHit` | split: `TrapData` stays, `Traps` to hooks/combat |
| `Misc/StoryEvents.h` | `Structs/ScriptMessages.h` | `StoryEvent` | split: the engine events stay, `StoryEvents` to hooks/scripts |
| `Forms/{MagicItem,EnchantmentItem,AlchemyItem}.h` | `Structs/{Inventory,Recipe}.h` | the O methods | they move to hooks/items |
| `ClientPch.h` | `Hooks/*`, `core/TaskQueue.h`, `Wire/*` | precompiled convenience | an engine PCH without them; hooks get their own |

These are ours with no engine struct, so they move whole and need no fix:

- `ScriptEquips.h`, `CopyCombat.h`
- `Combat/{HitOwnership,WorldHits}.h`
- `Papyrus/{NativeReach,PartyNativesScope,PlayerNativeCalls,GlobalCall,GuestSight}.h`
- `AI/FollowerTargets.h`, `CreationStart.h`, `StealthEye.h`
- `Interface/MenuPauseRules.h`, and the `Bridges/` headers

**Cycles: none.** No engine struct header includes a hook header; `ClientPch.h` is the only one that does.

## 5. The harness and the plugin

- **The harness** (83 files) includes ~150 distinct engine headers.
  - The most-used are `Actor.h` (12 files) and `Hooks/FunctionHook.h` (12); `ActorExtension.h` is in 3 files.
  - It reads engine state through its own `EngineCalls`. After the split it includes both layers, which is fine:
    it sits beside the plugin.
  - Five of its calls are O methods that move: `UnEquipAll`, `InitiateDoNothingPackage`, `GetContainerCount`,
    `GetContainerItems`, `SaveAnimationGraphState`. Each needs an include edit where its free function lands.
  - `HotReload/Handoff.h` is included by two engine files (`BSCore/LockOrder.cpp`, `Bridges/PapyrusService.cpp`),
    both of which move to hooks.
- **The plugin** includes ~90 engine headers and every bridge. Its includes of `Bridges/` keep their strings if
  `Bridges/` moves whole.
- **The plugin as a dependency** is the real problem. Four sets of engine files include plugin headers:
  - `Breadcrumbs.h`: 5 bridge files.
  - `CrashHandler.h`: `Actor.cpp`, `LockOrder`, `HangLockWatch`.
  - `HeapHistory.h`: `Memory.cpp`, `LockOrder`.
  - `RenderSystemD3D11.h`, `Ui/UiInput.h`, `Ui/UiRenderer.h`, `Diagnostics/*`: the renderer, input, FaceGen and
    bug-report files.

  Every one of them is ours, so after the move the upward edge is hooks → plugin, which `plugin → hooks → engine`
  forbids. See open question 4.
- **Tests:**
  - `UnitTests` compiles `../../engine/**_tests.cpp` and six engine `.cpp` by name (`MainLoopTasks`,
    `Misc/PartyArrivals`, `Misc/JudgedRules`, `HiddenCopies`, `GuestNpcs`, ...), with `../../engine` as an
    include root.
  - `GameTests` compiles `engine/Interface/PartyMarkerLabel.cpp`.
  - `SkyrimCoopVanillaHarness` compiles `engine/VersionDb.cpp`.

## 6. Build facts, and what a move costs

| Thing | Keyed on `Code/engine` how | Cost of the move |
|---|---|---|
| `Code/plugin/xmake.lua` | `add_includedirs(".", "../engine", "../harness")`; `add_files("../engine/**.cpp\|**_tests.cpp")`; `add_headerfiles`; `set_pcxxheader("../engine/ClientPch.h")`; the plugin target repeats the include roots | add `../hooks` to roots and globs (2 targets). Recommended instead: a `SkyrimCoopEngine` object target with only engine, common and base on its path, so the compiler enforces the layer as it does for sync |
| `ClientPch.h` | forced into every client file | split: `engine/EnginePch.h` (Windows, std, `VersionDb`, `Primitives`, `RTTI`) and `hooks/HooksPch.h` (adds the hook framework, `Wire/`, `TaskQueue`, entt, spdlog) |
| `Code/tests/client/xmake.lua` | `../../engine/**_tests.cpp`, ~8 engine `.cpp` by name, include root | add hooks paths; edit each moved name |
| `Code/tests/games/xmake.lua` | `PartyMarkerLabel.cpp`, include root | one path |
| `Code/vanilla_harness/xmake.lua` | `../engine/VersionDb.cpp` | none (stays in engine) |
| `scripts/check_layout.py` | `LAYERS` tuple, `place()`, the engine findings | add `hooks`; new rules (below) |
| `scripts/coop_harness/source_tags.py` | 171 `Code/engine...` keys: 28 folder tags, ~140 file tags | rewrite every moved key (`affected --check` in the gate fails on a missing one) |
| `scripts/check_re.py` | `TABLE = Code/engine/Functions/` (stays); the untyped-call scan skips `Code/engine/Hooks/` and scans engine, plugin and harness | add `Code/hooks/`, and move the `Hooks/` exemption |
| `scripts/re/build_re_data.py` | `SOURCES` = engine, plugin, sync, harness | add hooks; regenerate `ENGINE_REFERENCE.md` (1918 path mentions) |
| `scripts/re/ida_hook.py` | `ENGINE_CODE` regex `Code/(engine/\|sync/\|plugin/...)` | add `hooks/` (else the RE reminders stop for hook edits) |
| `scripts/check_copy_flag.py` | counts reads in `Code/engine` | point it at `Code/hooks`; engine should have 0 |
| `scripts/coop_harness/mcp_tools.py` | `gated_hook_files` scans engine, plugin, harness for `HookGate` | add hooks |
| `scripts/lint.py`, `dead_code.py`, `check.sh` | not keyed on engine | none |
| Docs | 42 docs name `engine/...` paths (besides the generated reference); CLAUDE.md Layout, `docs/architecture.md` | one docs PR after the moves |
| RE journal / IDA | keyed on addresses, not paths | none |

## The target layout

```
Code/
├── engine/                     Skyrim as reversed. Builds alone: engine, common, base
│   ├── Functions/              ENGINE_SIGNATURE table (unchanged)
│   ├── Forms/ ExtraData/ Components/ Misc/ Havok/ NetImmerse/ Interface/ Magic/ Effects/
│   ├── AI/ Animation/ Camera/ Combat/ BSCore/ BSGraphics/ BSInput/ BSSystem/ Events/ Projectiles/ Sky/
│   ├── Actor.h TESObjectREFR.h PlayerCharacter.h ...   wrappers only
│   └── EngineFunction.h VersionDb.h AddressLibrary.h RuntimeVersion.h EnginePch.h
└── hooks/                      what we do to Skyrim
    ├── Hooks/                  the framework: FunctionHook, Initializer, Sides, JitAssembly, PatchJournal, HookSwitch
    ├── Actors/                 ActorExtension, ExtensionOf, ActorTokens, the allocator hook
    ├── Copy/                   a copy's rules (from #253), CopyAiState, CopyCombatGroups, CopyPackage
    ├── Bridges/                every port's real side (unchanged)
    ├── <feature>/              as Code/sync/<feature>: items, combat, magic, scripts, world, ...
    ├── fixes/                  engine bug fixes of ours: Fixes/, BSThread, BSTaskletManager, SkillsMenu
    └── HooksPch.h
```

Where each current folder goes:

- **Moves whole to hooks:**
  - `Bridges/` → `hooks/Bridges/`
  - `Hooks/` and `HookSwitch` → `hooks/Hooks/`
  - `ActorHooks/`, `ReferenceHooks/` → `hooks/<feature>/` by hook, or kept as folders in the first move
  - `Papyrus/` → `hooks/scripts/` (no engine struct lives there)
  - `Fixes/` → `hooks/fixes/`
  - root `*Events.cpp` → `hooks/<feature>/`
- **Stays in engine, minus our files:**
  - `AI/`: `FollowerTargets` and `KnockState` move out.
  - `Combat/`: `CopyCombatGroups`, `MeleeStagger`, `PartyAggro`, `RidersPassThrough`, `Traps` and `WorldHits` move
    out.
  - `Havok/`: `GraphStreamHooks`, `GraphInternalState`, `GraphCloneFixes` and `CopyRagdollPhysics` move out.
  - `Interface/`: `LiveMenuHooks`, `PartyMarkers`, `PartyMarkerLabel`, `ItemMenuWatch`, `QuitToMainMenu`,
    `MenuPauseRules` and `MenuAutoClose` move out.
  - `Misc/`: `AliasNames`, `BGSStoryManager`, `JudgedFor`, `JudgedRules`, `KillMoveOdds` and `PartyArrivals` move
    out.
  - `Magic/`: `ActorMagicCaster` moves out.
  - `Effects/`: `DrawnEffects`, `InvisibilityEffect` and `SummonCreatureEffect` move out.
  - `BSCore/`: `LockOrder*` and `HangLockWatch` move out.
  - `BSInput/`: `BSInputDeviceManager` moves out.
  - `BSSystem/`: both files move out.
  - `Audio/`: `EmitterGuard` moves out.
- **Stays whole:** `Functions/`, `Forms/` (minus the O methods), `ExtraData/`, `Components/`, `NetImmerse/`,
  `Camera/`, `Events/`, `Projectiles/` (minus its hooks), `Sky/` (minus its hooks), `Animation/`.
- **To sync instead:** the 30 engine-free rule headers and their tests, each into `sync/<feature>`, where they are
  decisions. Rules that only restate an engine algorithm (`GameListUnlink`, `WornStacks`, `ContainerCount`,
  `ScriptAssignments`) can go either way: see open question 3.

## The PRs

**Decided 2026-12-08: two PRs, not twelve.** The steps below stay as the list of work; they land as:

- **A, untangle:** steps 1-5 and 7 in one PR (step 4 in full: our methods come off the engine structs). Edits only,
  no file moves.
- **B, split and move:** steps 6 and 8-10 by script, with the rule and docs (11, 12). Moves only, reviewed as a
  rename.

Both come after the hook conversion. `scripts/check.sh` gates each; the duo runs once at the final gate. The open
questions below take their recommendations unless the user says otherwise.

### PR A (untangle): what landed

Steps 1-5 and 7 are done (branch `agent/engine-untangle`, one commit per step). What changed from the plan:

- **Our free functions, one header per future hooks folder:** `ActorStateCalls`, `AnimationCalls`, `CharacterCalls`,
  `CombatCalls`, `DeathCalls`, `DialogueCalls`, `ItemCalls`, `JoinCalls`, `MagicCalls`, `MovementCalls`,
  `PhysicsCalls`, `ScriptCalls`, `TimeCalls`, `TravelCalls`, `WorldCalls` (namespace = file name, the object passed
  first). A function stays in the file of the hook it leans on; the rest sit in `<Name>Calls.cpp`. PR B moves each
  header into `hooks/<folder>/`.
- **Step 3:** the plain calls were already `Plain` statics on the hooks (#255); their callers became free functions
  beside the hooks. `ExtraDataList::GetByType` now always locks and `GetByTypeUnlocked` is the unlocked read (only
  `GetItemFromExtraData` runs under `ScopedExtraDataOverride`). `Memory::Allocate`/`Free` call 68115/68117 through
  `ENGINE_FUNCTION`.
- **Step 4, the survey was wrong on these:** they read or call only the engine and stay members.
  - `Actor`: `ShouldWearBodyPiece`, `ShowWeaponDrawn`, `LiesInRagdoll`, `PutOnMount`, `EndRideNow`, `SeatOnMount`,
    `SitOnMountQuick`, `HoldRider`, `Respawn`, `Reanimate`, `EndPairs`, `QueueUpdate`, `PerformPlainly`. The
    wrappers expected to die (`SetLevelMod`, `GetPerkRank`, `RemoveFromAllFactions`, `OnInteractionSeated`,
    `SetEssential`, `Start/EndDeferredKill`) do not: the moved functions still call them. 27 of 44 moved.
  - `TESObjectREFR`: `GetItemCountInInventory`, `SaveAnimationGraphState`, `Reload3D`, `RecordMove`,
    `PickActivatorFurnitureEvent`. 18 moved, and `PlayerCharacter`'s 6.
  - `ReferenceStates` is a namespace of free functions already: only its file moves (PR B).
  - `TESForm::SetSkipSaveFlag` and `GameplayFormulas::CalculateRealDamage` are engine-only.
  - Renamed where a free name would be vague: `CreateEnchantment`, `PotionRecipeOf`, `MakePotion`, `CreateNpc`.
- **Step 5:** `ExtensionOf(Actor&)` is declared in `ActorExtension.h` and defined beside the allocator hook
  (`Memory.cpp`); `ExActor`/`ExPlayerCharacter` are in `ExActor.h` (the hook and `PluginUnload` read them).
- **Step 7 (open question 4):** no diagnostics layer. The engine reaches the plugin through callbacks set in
  `Plugin::InstallHooks` before any hook installs: `Bridges/BridgeTrail` (breadcrumbs), `Hooks/Diagnostics` (crash
  handler, heap history), `Hooks/UiCallbacks` (renderer, UI input), and `Hooks/Handoff` (hot reload, set by
  `TestHarness::Configure`). Engine → harness is 0 and checked. Engine → plugin is 4 includes, all in
  `Bridges/BugReportBridge.cpp`, which is plugin code (it uses only `SaveLoadManager` of the engine): PR B moves it
  to `Code/plugin`, and then that count can be checked at 0 too.

What PR B can assume: no engine struct header (`Actor.h`, `TESObjectREFR.h`, `PlayerCharacter.h`, the `Forms/`,
`ExtraData/`, `Magic/`, `Havok/Ragdoll.h` headers touched here, `Utils.h`, `References.h`) includes sync, encoding,
plugin or harness. Our code left in engine `.cpp` files is hooks and the `*Calls` functions beside them: step 6
splits those files.

### PR B (split and move): what landed

Steps 6 and 8-12, on `agent/engine-split-b`: one edit commit (step 6), one for the build and scripts, three move
commits made by `scripts/engine_split_move.py` (it reruns after a merge), then the rule and the docs.

- **Step 6:** 19 mixed files split in place, the struct's members in `Name.cpp`, our hooks and `*Calls` in
  `NameHooks.cpp`. Also: the natives table to `Misc/PapyrusNatives` (engine; the cog swap hand-off stays in
  `Bridges/PapyrusService`), `MenuTopicManager::HasOptions` to `DialogueCalls`, `ClearSaveList` into
  `SaveLoadManager.cpp`, bhkCollision's island sleep takes the stillness test as a parameter,
  `TESObjectCELL::kSavedFlags`.
- **Moves (315 renames):** to `Code/hooks` 280 (the whole folders 124: `Bridges/` 54, `Papyrus/` 21, `Copy/` 18,
  `Hooks/` 18, `ActorHooks/` 5, `ReferenceHooks/` 6, `Fixes/` 2; the root 106; the engine's groups 50), to
  `Code/plugin/Bridges` 2 (`BugReportBridge`), to `Code/sync/<feature>` 32 (17 rules with their tests and `.cpp`), to
  `Code/engine` 1 (`GraphReference.h`). Every moved file kept its path under its new root, so include strings
  changed only for the rules and `GraphReference.h`.
- **Not as planned:** `hooks` keeps the engine's groups for now, not `hooks/<feature>/` (open question 5's collisions
  and ~90 include rewrites, left for its own pass). `Papyrus/` stays `hooks/Papyrus/`, not `hooks/scripts/`.
- **Stayed in engine, called by engine wrappers:** `Interface/ItemMenuWatch` (with `ItemMenuGate`,
  `ItemMenuRebuild`, `GameListUnlink`), `Effects/DrawnEffects`, `Interface/PartyMarkerLabel`, `BSCore/LockOrder.h`
  (`Primitives.cpp` reports a nonblocking write lock; its `.cpp` with the hooks moved).
- **Rules that stayed in engine:** `GuestNpcs`, `FreedWornList` and `MenuPauseRules` would need edits under sync's safe
  lint (a mutable global, pointer arithmetic, a C array).
- **Rules to hooks, not sync:** the engine algorithms of open question 3 (`WornStacks`, `ContainerCount`,
  `ScriptAssignments`, `OpenPose`) and the copy rules (`CopyPackage`, `CopyCombat`, `HiddenCopies`: their place
  waits on the copy folders' rules).
- **The rule (step 11):** `SkyrimCoopEngine` builds `Code/engine` alone with its own PCH (`EnginePch.h`), so the
  compiler refuses a flat include of ours. `check_layout.py --strict` fails on an engine file that includes hooks,
  sync, the plugin or the harness (also through `Code/`) or names `Hooks::`, `HOOK_ID`, `TrampolineOf`,
  `Initializer`, `World` or `Copy::`; on hooks including the plugin or the harness; on sync including the engine or
  hooks; and on an include string two layers answer.
- **Hooked IDs:** `ENGINE_REFERENCE.md`'s hook rows by ID, against #260: 680 rows over 315 IDs, identical.

Each PR builds and passes `scripts/check.sh` alone. Pure moves are separate from changes. All of them come after
#253 and the conversion of every hook. That conversion helps: `Real` becomes a protected static on each hook's
struct, so the wrappers that call a trampoline (kind 2) stop compiling and must move into their hook. Expect that
PR to absorb some of step 3.

**Cleanups first (no moves):**

1. **(Done, PR A.) Dead code and dead includes.** About 25 files, low risk. Delete:
   - `BSRandom/`
   - the 3 dead `Actor` members and the 7 dead ones on `TESQuest`, `ExtraDataList`, `Settings` and `Skills`
   - `Sky::s_shouldUpdateWeather`
   - the unused sync includes in `Actor.cpp` (17), `TESObjectREFR.cpp` (9), `TESQuest.cpp`, `SaveLoad.cpp`,
     `References.cpp`, `PlayerCharacter.cpp`, `Utils.h`, and `combat/ActorUpkeep.h` in `Actor.h`

   Lowers `check_layout`'s count.
2. **(Done, PR A.) Engine pieces in the wrong place.** About 20 files, low risk.
   - `ActorMediator` from `sync/animation` to `engine/Animation`.
   - `NiCamera` and `HUDMenuUtils` off `Hooks::Initializer`, onto `ENGINE_FUNCTION`/`POINTER_SKYRIMSE`.
   - The five engine layouts out of our files into engine headers.
   - `SameName` to `Code/common`.
   - An engine `hkQsTransform` for `hkbGeneratorOutput::Pose()`.
   - `ReadBody` and `TakeMatch` off the structs.
3. **(Done, PR A.) Wrappers that lean on our hooks** (kind 2). 25-30 files, medium risk. A missed guard flag shows up as an equip
   or move a copy refuses (the duo's equipment and container flows catch it).
   - A wrapper that raises a guard flag splits in two. The engine keeps the plain call; the flagged call becomes a
     free function in the file of the hook that reads the flag (the 7 `EquipManager` calls, `MoveTo`,
     `RemoveAllItems`, `Activate`, `GetByType`).
   - A wrapper that skips a hook through its trampoline moves into that hook's struct, if the conversion has not
     moved it already.
   - `Memory::Allocate`/`Free` get a plain engine path.
4. **(Done, PR A.) Our methods off the structs**, in three PRs by struct, each 15-25 files, low-medium risk (the compiler finds
   every caller):
   - 4a: `Actor`, 44 methods.
   - 4b: `TESObjectREFR`, `PlayerCharacter` and `ReferenceStates`, 44.
   - 4c: the ~20 on the other structs, with the `Structs/` includes they drag.

   Each method becomes a free function, still under `Code/engine` for now, in a file named for its future hooks
   folder (`ActorItems.cpp` and so on), so the later move is pure.
5. **(Done, PR A.) `ActorExtension` off `Actor`.** About 50 files, mechanical, low risk.
   - `GetExtension()` becomes `ExtensionOf(actor)`: 141 call sites, plus the `CastingSafety.h` template and the
     harness.
   - `ExActor`/`ExPlayerCharacter` move next to the allocator hook.
   - `References.h` drops `ActorExtension.h`.
6. **Split the mixed files.** About 30 files become about 60, low risk.
   - Each struct home loses its hooks to a new file beside it, still in engine (`Sky.cpp` → `Sky.cpp` +
     `SkyHooks.cpp`).
   - Watch `Hooks::Initializer` order: initializers run in static-init order across files. Check the boot log's
     hook list is unchanged.
7. **(Done, PR A, but `BugReportBridge`: see above.) Upward includes.** About 12 files, medium risk. Breaks the 16 engine → plugin and 2 engine → harness edges
   (open question 4).

**The moves (pure, no edits but paths):**

8. **Create `Code/hooks`.** About 15 files of build and scripts, medium risk (build).
   - The `SkyrimCoopEngine` target, the PCH split, and the hooks include root.
   - Every script in section 6, and `source_tags.py`.
   - Move the folders that move whole (`Bridges/`, `Hooks/`, `ActorHooks/`, `ReferenceHooks/`, `Papyrus/`,
     `Fixes/`). Their include strings do not change.
9. **Move the remaining ours files** into `hooks/<feature>/`. About 130 files, low risk, but include strings change
   for the ~90 root-level ones. A script does the move and the include rewrite; review it as a rename.
10. **The 30 rules to `sync/<feature>`**, with their tests. Low risk: `check_layout` and the sync build check them.

**The rule:**

11. **`scripts/check_layout.py`.** Small, low risk.
    - Add `hooks` to `LAYERS`.
    - Must be 0: engine includes hooks, sync, plugin or harness.
    - Must be 0: hooks includes plugin or harness.
    - Must be 0: an engine file uses `HOOK_ID`, `TrampolineOf`, `Hooks::`, `Initializer`, `World` or `Copy::`
      (a token scan: the include scan alone misses what a PCH brings in).
    - A header name in both `sync/<f>` and `hooks/<f>` fails.
    - `check_copy_flag.py` then counts hooks only.
12. **Docs.** `docs/architecture.md`, CLAUDE.md (Layout, the engine-access rule), `docs/re/README.md` and the 42
    docs with paths; regenerate `ENGINE_REFERENCE.md`.

## Open questions

1. **Is `hooks` the right name?** Recommendation: yes. It says what the layer does to Skyrim, and "hooks" already
   means our side in conversation. `Bridges/`, event sinks and rules are hooks in the broad sense. The other
   candidate, `game`, clashes with `sync/game`.
2. **Where do `Bridges` go?** Recommendation: `hooks/Bridges/` as one folder for the move, unchanged, so the plugin's
   includes stay. Later, a bridge that serves one feature (`CrimeBridge`, `DialogueBridge`, `WaitBridge`) can move
   into `hooks/<feature>/`. `SkyrimBridge*`, `HostEngine*` and `GuestEngine*` span features and stay in `Bridges/`.
3. **Rules with no engine include: sync or hooks?** Recommendation: sync. `docs/architecture.md` defines sync as
   "every decision, no Skyrim header", and they already build in `UnitTests` with no engine. Rules that only
   restate an engine algorithm (`GameListUnlink`, `WornStacks`, `ContainerCount`, `ScriptAssignments`, `OpenPose`)
   can stay beside the hook that uses them in hooks; they are engine facts, not decisions.
4. **The plugin pieces hooks use** (PR A chose callbacks for all of them, no `Code/diagnostics`; see PR A above) (`Breadcrumbs`, `CrashHandler`, `HeapHistory`, `RenderSystemD3D11`, the UI
   input and renderer). Recommendation: move `Breadcrumbs`, `HeapHistory` and the crash handler's API (not its
   handler) down to a `Code/diagnostics` that hooks may use. `RenderSystemD3D11` and the two UI pieces register
   with hooks through a callback set by the plugin at start-up, since the UI is the plugin's.
5. **Include style for hooks feature folders.** Two names already collide with sync (`travel/PartyMarkers.h`,
   `scripts/StoryEvents.h`), and new ones will. Recommendation: keep the flat roots, rename the two, and let
   `check_layout` fail on a header name present in both `sync/<f>` and `hooks/<f>`. The alternative, a
   `<hooks/combat/X.h>` prefix, is safe but unlike every other include in the codebase.
6. **A separate xmake target for engine?** Recommendation: yes, `SkyrimCoopEngine` with only engine, common and
   base on its include path. The compiler then enforces the layer the way it does for sync, and `check_layout`
   only backs it up. It also forces encoding's `Structs/` out of engine headers, which step 4 does anyway.
7. **Does `Copy/` sit under hooks or beside `Actors/`?** Recommendation: `hooks/Copy/`, as decided. The extension
   (`hooks/Actors/`) is read by `Copy/` and by `Hooks/Sides` (`SideOf`); it is one small folder of its own, not a
   feature.

## What I did not read

- **Bridge internals.** `Bridges/` is classified as ours by folder; I did not read their 9.5k lines, only their
  includes.
- **Small mixed files.** The splits by lines in "Mixed" are estimates from reading each file's functions, not
  counted line by line, for files under ~150 lines.
- **Unused-include lists.** The lists of unused sync includes come from searching each file for the included
  header's names; a header used only through a macro could be missed. The build will say.
- **Initializer order.** I did not check whether any `Hooks::Initializer` depends on running before another
  (step 6's risk).
- **The branches in flight.** I read the 1.6.1170 build only as far as `RuntimeVersion.h`: no file moves change it.
  #253 and the hook conversion were read from the PR description, not reviewed. Their final shape may move some
  rows here: `Ask`, `ActorTokens`, `Copy/`, `Hooks/Sides`.
- **Scripts not keyed on paths.** `scripts/lint/ast_rules.txt` and the other lint rules are not keyed on paths; I
  did not check whether a rule assumes a file's folder.
