# Engine inventory: `IsCopy()` / `IsLocal()` (read 2026-12-07, worktree code-tour, working tree as is)

Paths are under `Code/engine/` unless they start with `Code/`. Every row was read in its source, not inferred from grep.
Not built, not run.

## After the audit (2026-12-07, phase 5a; 2026-12-08, 5b)

dev's lint audit rewrote the hooks (`Hooks::TrampolineOf<id>`, typed functions in `Code/engine/Functions/`): the
line numbers below are stale except the rows marked done; the classifications hold. A converted hook is split by its
actor's side (`Hooks/Sides.h`, ownership.md phase 5, "copy logic in one place"): the copy's function in
`Code/engine/Copy/`, the owned one in the feature's file; `SideOf` is the tokens' only maker.
`scripts/check_copy_flag.py` (the gate) counts the flag's reads outside it: 94, only down.

`IsCopy()` / `IsLocal()` / `IsOtherPlayer()` calls per file under `Code/engine/` now (grep, after 5b: 98 in 42 files;
`ActorExtension.{h,cpp}` are the definitions and one in `Actor.cpp` is `Ask`'s read, so 88 use sites in 40 files).
`EquipManager.cpp`: 12 before, 0 after; `ActorHooks/Detection.cpp`: 2 before, 0 after (its copy side reads the
target's `IsLocalPlayer()`).

- `ActorExtension.cpp` 6, `Animation.cpp` 6, `Combat/CopyCombatGroups.cpp` 6, `Bridges/SkyrimBridge.cpp` 5, `ActorHooks/Mount.cpp` 4, `ActorHooks/Movement.cpp` 4, `ActorHooks/Speech.cpp` 4, `Bridges/HostEngine.cpp` 4, `References.cpp` 4, `ActorExtension.h` 3, `ActorHooks/Combat.cpp` 3, `Combat/PartyAggro.cpp` 3, `CopyAiState.cpp` 3, `Magic/ActorMagicCaster.cpp` 3, `Magic/MagicTarget.cpp` 3, `ReferenceHooks/World.cpp` 3, `Actor.cpp` 2, `ActorHooks/Item.cpp` 2, `Bridges/BodyBridge.cpp` 2, `Combat/HitOwnership.h` 2, `Havok/GraphStreamHooks.cpp` 2, `Misc/StoryEvents.cpp` 2, `Misc/SubtitleManager.cpp` 2, `TESObjectREFR.cpp` 2, `AI/FollowerTargets.cpp` 1, `AI/KnockState.cpp` 1, `AiStateEvents.cpp` 1, `Bridges/AnimationBody.cpp` 1, `Bridges/CrimeBridge.cpp` 1, `Bridges/DevToolsBridge.cpp` 1, `Bridges/DialogueBridge.cpp` 1, `Bridges/SkyrimBridgeCombat.cpp` 1, `Bridges/SkyrimBridgeInternal.h` 1, `Bridges/SkyrimBridgeMovement.cpp` 1, `Bridges/SkyrimBridgeState.cpp` 1, `Effects/InvisibilityEffect.cpp` 1, `Havok/CopyRagdollPhysics.cpp` 1, `Papyrus/GuestScripts.cpp` 1, `Papyrus/GuestSight.cpp` 1, `PlayerHands.cpp` 1, `Projectiles/Projectile.cpp` 1, `StealthEye.cpp` 1

## Part 1 — the flag

### What the members return (`ActorExtension.h:13-77`, `ActorExtension.cpp:3-42`)

One field: `std::atomic<uint32_t> onlineFlags{0}` (private, `ActorExtension.h:74`), two bits: `kCopy = 1<<0`,
`kPlayer = 1<<1` (`ActorExtension.h:17-18`).

- `IsCopy()` = `onlineFlags & kCopy` (acquire load) — `ActorExtension.cpp:3-6`
- `IsLocal()` = `!IsCopy()` — `ActorExtension.cpp:8-11`. Nothing else: no session, no component, no host test.
- `IsPlayer()` = `onlineFlags & kPlayer` — `:13-16`
- `IsOtherPlayer()` = `IsCopy() && IsPlayer()` — `:18-21`
- `IsLocalPlayer()` = `IsLocal() && IsPlayer()` — `:23-26`
- No `IsRemote`. Writers: `SetCopy(bool)` `:28-34`, `SetPlayer(bool)` `:36-42` (fetch_or / fetch_and).

Related ownership-like fields that hooks test beside the flag (not part of `IsCopy`):
- `KillHeld` (atomic bool, `.h:33`): an owned actor taken for a claimed kill move, treated like a copy in 3 places
  (`Animation.cpp:140`, `:186`, `Combat/CopyCombatGroups.cpp:149`). Written `Actor.cpp:1275` (`Actor::HoldKill`).
- `ClaimedIn` (atomic u32, `.h:59`): the guest session this game claimed the actor in; read only by
  `Actor::IsHeldOnGuest` (`Actor.cpp:1132`). Written `Bridges/SkyrimBridge.cpp:38` (on `SetActorCopy(false)`).
- `PairedWithCopy` (`.h:31`): a cached `IsCopy()` of the last pair partner, written `Animation.cpp:120`.

### Where the extension comes from

`ExActor : Actor, ActorExtension` and `ExPlayerCharacter : PlayerCharacter, ActorExtension` (`References.h:18-24`):
the extension is tail memory of every actor object. `Actor::GetExtension()` (`Actor.cpp:305-316`) returns it for
`formType == Actor::Type` or the player, else null (a non-actor reference passed as `Actor*`), and calls
`EnsureCurrent()` (hot reload: an extension from an older plugin load is re-constructed, flags back to 0,
`ActorExtension.cpp:50-66`).

### Every write of the flag (all of `Code/`, 3 sites)

| Site | Sets | Event |
|---|---|---|
| `Actor.cpp:259` `Actor::Create` | `SetCopy(true)` | a copy's body is made (spawn of an actor this game does not have) |
| `Bridges/SkyrimBridge.cpp:36` `SkyrimBridge::SetActorCopy` (port `IActorIdentity::SetActorCopy`) | `SetCopy(aCopy)` | every sync-side change, below |
| `Bridges/SkyrimBridge.cpp:56` `SkyrimBridge::SetActorPlayer` (port `IActorIdentity::SetActorPlayer`) | `SetPlayer(aPlayer)` | kPlayer only |
| (implicit) `ActorExtension.cpp:60` `EnsureCurrent` | flags = 0 | hot reload re-makes the extension; default member init `{0}` for a new actor |

`SetActorCopy` side effects (`SkyrimBridge.cpp:30-49`): on `false` stores `ClaimedIn = GuestNpcs::Session()`; updates
`GuestScripts::SetGuest`; on a copy→owned change `EndReleasedCopyPackage()` and clears held owner's noise; always
`ApplyHeld3D()`.

Callers of `SetActorCopy` (all in `Code/sync/characters/`):

| file:line | value | event |
|---|---|---|
| `CharacterService.cpp:140` `TakeOwnership` | false | this game takes the actor (lease / handover) |
| `CharacterService.cpp:162` `GiveUpOwnership` | true | this game gives it back |
| `CharacterService.cpp:188` `OnActorAdded` | true | an engine actor appears whose form a `RemoteComponent` already names |
| `CharacterService.cpp:320` `OnDisconnected` | false | session ends: held copies become the game's own again |
| `CharacterService.cpp:420` `ReleaseCharacter` | false | a non-temporary copy released while offline (online: stays a copy, `HeldCopyComponent`) |
| `CharacterServiceSpawn.cpp:142` `OnCharacterSpawn` | true | `NotifyCharacterSpawn`: the host says this actor is another game's |
| `CharacterServiceSpawn.cpp:486` `AnnounceCharacter` | false | this game announces the actor as its own |

Callers of `SetActorPlayer`: `CharacterService.cpp:172` (`OnActorAdded`, form 0x14, true),
`CharacterServiceSpawn.cpp:181` (`OnCharacterSpawn`, `acMessage.IsPlayer`).

### Can an actor be neither local nor copy?

By the flag: **no**. `IsLocal() == !IsCopy()` exactly, so an actor that is not in the session at all (single-player,
not yet announced, a guest's own NPC the host has not spawned yet, a non-synced reference) reads `IsLocal() == true`.
"Owned by this game" and "nobody told us it is a copy" are the same value. Consequences found:

- `ActorHooks/Speech.cpp:34`: the log's third arm `"not ours"` is unreachable (`!IsCopy && !IsLocal`), and the
  `else if (IsCopy())` at `:39` is the same as `else`.
- The only place that tells "local by default" from "really this game's" is the guest hold: `GuestNpcs::Held`
  (`GuestNpcs.h:16-19`: session != 0, not this player, not a copy, `ClaimedIn != session`) through
  `Actor::IsHeldOnGuest` (`Actor.cpp:1126-1133`). Used by `HookUpdateAI` (`ActorHooks/Movement.cpp:190`, 37347: held
  NPC runs no AI), `HookLoad3D` (`ReferenceHooks/Load.cpp:14`, 19727 via `RefuseHeld3D`), `Actor::FinishLoad3D`,
  `Actor::ApplyHeld3D`. So on a guest there is a third state in practice: **held** (IsLocal true, but not simulated).
  No other hook checks it: every other `IsLocal()` use treats a held or unsynced actor as owned.
- Not in the session + extension null (a non-actor behind an `Actor*`): handled only where the hook null-checks the
  extension (list in Part 3).
- The sync side has its own truth (`LocalComponent` / `RemoteComponent`); the engine flag is set from it by the calls
  above, with windows where they differ (e.g. `Actor::Create` sets the flag before any component; a hook can run
  before `OnActorAdded`). Not traced further: UNSURE how long those windows are.

## Part 2 — every use (97 lines, 98 calls: 84 `IsCopy()`, 14 `IsLocal()`; `ActorExtension.*` itself excluded)

Class rules as applied (the task's list has no "copy-only" class, so):
- GATE-COPY: the copy returns / is refused, running no code of ours beyond a log or a constant answer.
- GATE-OWNED: non-owned returns early, owned goes on.
- BRANCH: both go on, on different code. Includes "copy runs our replacement instead of the original" and
  "owned additionally posts an event". Marked **(copy-only)** where the code is a filter that only a copy passes
  outside a bridge.
- Pos: **E** = the test is the first decision of the hook (already an entry split); **M** = mid-logic, after other
  work or after the original ran; **H** = in a helper, not a hook body.

### Hooks and engine-side helpers (non-bridge)

| file:line | function (hook id) | class | pos | copy path |
|---|---|---|---|---|
| `StealthEye.cpp:70` | `StealthEye::Read` (helper; called by `HostEngine::ReadEye`); flag is the witness's | ARG `DetectionRules::CountsOnEye` | H | rule decides if a copy witness counts |
| `EquipManager.cpp:252` | `EquipHook` (38929) | GATE-COPY unless `ScopedEquipOverride` | E | **done (5b)**: `Equip::On(CopyRef)` |
| `EquipManager.cpp:252` | `EquipHook` (38929) | BRANCH (owned posts `EquipmentChangeEvent`) | M | **done (5b)**: `Equip::On(OwnedRef)` → `PostItemChange` |
| `EquipManager.cpp:270` | `UnEquipHook` (38934) | GATE-COPY unless equip/inventory/item-removal override | E | **done (5b)**: `UnEquip::On(CopyRef)` |
| `EquipManager.cpp:270` | `UnEquipHook` (38934) | BRANCH (owned posts event) | M | **done (5b)**: `UnEquip::On(OwnedRef)` → `PostItemChange` |
| `EquipManager.cpp:289` | `EquipSpellHook` (38928) | GATE-COPY unless `ScopedEquipOverride` | E | **done (5b)**: `EquipSpell::On(CopyRef)` → `CopyTakesOurs` |
| `EquipManager.cpp:289` | `EquipSpellHook` (38928) | BRANCH (owned posts event) | M | **done (5b)**: `EquipSpell::On(OwnedRef)` → `PostSpellChange` |
| `EquipManager.cpp:301` | `UnEquipSpellHook` (38933) | GATE-COPY unless override | E | **done (5b)**: `UnEquipSpell::On(CopyRef)` → `CopyTakesOurs` |
| `EquipManager.cpp:301` | `UnEquipSpellHook` (38933) | BRANCH (owned posts event) | M | **done (5b)**: `UnEquipSpell::On(OwnedRef)` → `PostSpellChange` |
| `EquipManager.cpp:313` | `EquipShoutHook` (38930) | GATE-COPY unless override | E | **done (5b)**: `EquipShout::On(CopyRef)` → `CopyTakesOurs` |
| `EquipManager.cpp:313` | `EquipShoutHook` (38930) | BRANCH (owned posts event) | M | **done (5b)**: `EquipShout::On(OwnedRef)` → `PostShoutChange` |
| `EquipManager.cpp:324` | `UnEquipShoutHook` (38935) | GATE-COPY unless override | E | **done (5b)**: `UnEquipShout::On(CopyRef)` → `CopyTakesOurs` |
| `EquipManager.cpp:324` | `UnEquipShoutHook` (38935) | BRANCH (owned posts event) | M | **done (5b)**: `UnEquipShout::On(OwnedRef)` → `PostShoutChange` |
| `Actor.cpp:1132` | `Actor::IsHeldOnGuest` (helper; used by 37347, 19727) | ARG `GuestNpcs::Held` | H | a copy is never "held" |
| `AiStateEvents.cpp:182` | `HookProcessTracking` (38009) | BRANCH | M (after null/users check) | owner's headtrack slots written in, nothing sent |
| `Animation.cpp:50` | `HookPerformAction` (38949) | ARG `ActionRules::Before{.Copy}` | E | rule refuses engine's own actions on a copy |
| `Animation.cpp:120` | `HookPerformAction` (38949); flag is the **partner's** | ARG (stored in `PairedWithCopy`, used at `:173`) | M | — |
| `Animation.cpp:140` | `HookUpdateAnimationGraphs` (20123) | BRANCH (copy **or** `KillHeld`) | E (after form-type test) | pose-hold check may skip the original |
| `Animation.cpp:142` | `HookUpdateAnimationGraphs` (20123) | BRANCH (copy-only) | M | runs `AnimationBody::RunReplayStep` |
| `Animation.cpp:173` | `HookContactPoint` (63092); flag of each contact body's actor | ARG `ReplayState::ContactKills` | M (after original) | contact kill undone |
| `Animation.cpp:186` | `HookKillActorEvent` (42838) | BRANCH (copy **or** `KillHeld`) | E | sets `PoseHeldUntil`, then original |
| `TESObjectREFR.cpp:229` | `TESObjectREFR::LoadAnimationGraphState` (not a hook) | BRANCH | M | flags1 merged by `ActorStateRules::Take` |
| `TESObjectREFR.cpp:231` | same | BRANCH | M | flags2 by `ActorStateRules::FromSnapshot2` |
| `CopyAiState.cpp:25` | `HookGetCurrentScene` (37247) | BRANCH (original skipped) | E | answers owner's scene (`OwnerSceneId`) |
| `CopyAiState.cpp:51` | `HookGetCurrentPackage` (37399) | ARG `CopyPackage::Read` | M (after original) | owner's "none" stays none |
| `CopyAiState.cpp:61` | `HookStartCombat` (38561) | ARG `CopyCombat::MayStart(copy,false)` | E | refused (returns false) |
| `PlayerHands.cpp:191` | `PlayerHands::CopySwings` (helper; consumer `HookDamageObject` 19526, `ReferenceHooks/Destruction.cpp:27`); actor is the thread's current swinger, not the hook's `this` | GATE-COPY (at the consumer) | H | copy's swing damages no object |
| `ReferenceHooks/World.cpp:155` | `HookRotateX` (19787) | GATE-COPY | E | not rotated |
| `ReferenceHooks/World.cpp:170` | `HookRotateY` (19788) | GATE-COPY | E | not rotated |
| `ReferenceHooks/World.cpp:186` | `HookRotateZ` (19789) | GATE-COPY unless `ScopedReferencesOverride` / `ReplayState::CopyTakesEnginePlace` | E | not rotated unless engine places it |
| `Magic/MagicTarget.cpp:164` | `CopyEffectsOf` (helper of `HookHasMagicEffect` 34517, `HookHasMagicEffectWithKeyword` 34518, `HookIsSpellTarget` 34513) | BRANCH (original skipped) | E | answers from owner's effect list |
| `Magic/ActorMagicCaster.cpp:35` | `HookSpellCast` (34144) | GATE-COPY (original not called) | M (after the fail/null pass-through) | nothing: no event, no original |
| `Magic/ActorMagicCaster.cpp:61` | `HookInterruptCast` (34140) | BRANCH (owned posts `InterruptCastEvent`) | E | original only |
| `Magic/ActorMagicCaster.cpp:72` | `MarkCopyCastFree` (helper of `HookCasterUpdate` 34143, `HookCheckCast` 34145) | BRANCH | E | sets `kSkipCheckCast`: cast is free |
| `Combat/HitOwnership.h:20` | `HitRules::PartyOf` (helper) | ARG (makes `Party`; see callers below) | H | — |
| `ActorHooks/Mount.cpp:32` | `HookInitiateMountPackage` (37905) | BRANCH (owned posts `MountEvent`) | M (after original) | original only |
| `ActorHooks/Mount.cpp:45` | `HookDetachInteraction` (41539) | ARG (into `DismountEvent`'s third field; sync decides) | M (after original) | event still posted, marked |
| `Combat/CopyCombatGroups.cpp:88` | `OwnersGroup` (helper, holder-list prune) | BRANCH (copy-only) | H | stays a holder |
| `Combat/CopyCombatGroups.cpp:149` | `CopyCombatGroups::HeldByOwners` (helper, read on the combat job) | BRANCH (copy **or** `KillHeld`, copy-only) | H | group counts as owners' |
| `Combat/CopyCombatGroups.cpp:245` | `HookStartCombatGroup` (46873) | ARG `CopyCombat::MayStart(copy, s_holding)` | E | refused unless `Hold` is putting it |
| `Combat/CopyCombatGroups.cpp:255` | `HookJoinCombatGroup` (46874) | ARG `CopyCombat::MayStart` | E | refused unless `Hold` |
| `Combat/CopyCombatGroups.cpp:269` | `HookUpdateCombat` (38565) | BRANCH (original skipped) | E | only `UpdateCombatSearchState` 37273 |
| `Combat/CopyCombatGroups.cpp:284` | `HookStopCombat` (38566) | BRANCH | E (bool taken before original, used after) | posts `CopyCombatStoppedEvent`, clears key |
| `ActorHooks/Speech.cpp:34` | `HookSpeakSoundFunction` (37542) | LOG (both calls; "not ours" arm dead) | E | — |
| `ActorHooks/Speech.cpp:36` | same | BRANCH (owned posts `DialogueEvent`) | E | — |
| `ActorHooks/Speech.cpp:39` | same | GATE-COPY (returns -1) | E | no voice |
| `Havok/GraphStreamHooks.cpp:249` | `SkyrimGraphTarget::RequestClips` lambda (stream sink, deferred) | BRANCH (copy-only) | H | loads owner's clip files; dropped if released |
| `Havok/GraphStreamHooks.cpp:465` | `HookUpdateSynchronizedClip` (63050); actor is the graph's holder | BRANCH | M (after original) | `atMark = true`; owned reports its pick |
| `Combat/PartyAggro.cpp:108` | `HandleDamage` (38606) | BRANCH (owned non-player posts `ActorDamagedEvent`) | M (after original) | original only |
| `Combat/PartyAggro.cpp:125` | `Select` (47191); actor from the selector's controller | GATE-OWNED | M (after original) | engine's pick kept |
| `Combat/PartyAggro.cpp:204` | `PartyAggroNative::IsPartyEnemy` (helper of `HookIsHostileToActor` 37537, `HookGetFactionReaction` 37666, `HookShouldAttack` 37534, `HookComputeReaction` 37667; `ActorHooks/Combat.cpp:192,205,219,229`) | GATE-OWNED | H | no party-foe answer |
| `ActorHooks/Combat.cpp:97` | `HookApplyActorEffect` (35086), positive health effect only | GATE-COPY (written as `IsLocal`: owned posts `HealthChangeEvent` + original; copy returns) | M | heal not applied |
| `ActorHooks/Combat.cpp:119` | `HookRegenerateActorValue` (38459) | GATE-COPY | E | no regeneration |
| `Projectiles/Projectile.cpp:72` | `HookLaunch` (44108); actor is the shooter | GATE-COPY | M (after `TrapRules::SendsLaunch`) | null handle, no projectile |
| `ActorHooks/Detection.cpp:17` | `HookUpdateDetectionState` (42704); flag is the witness's | ARG `DetectionRules::Installed` | E | **done (5b)**: witness `Ask<SetDetectionState>(target)`; copy → `DetectionRules::CopySees` |
| `ActorHooks/Detection.cpp:43` | `HookSetActionValue` (37711) | ARG `ActorStateRules::MakesOwnNoise` | E | **done (5b)**: `Ask<SetActionValue>`; a copy makes none |
| `References.cpp:88` | `HookCheckForNewPackage` (39114) | BRANCH (original skipped) | E | `KeepCopyPackage`: owner's or do-nothing |
| `References.cpp:103` | `HookInitFromPackage` (38959) | ARG `CopyPackage::Put` | E (running slot only) | owner's package substituted |
| `References.cpp:121` | `HookPutCreatedPackage` (37570) | GATE-COPY | E | nothing |
| `References.cpp:166` | `Actor::InitiateDoNothingPackage` (not a hook) | BRANCH | M | makes the package itself, `PutOwnerPackage` |
| `ActorHooks/Item.cpp:148` | `HookResetInventory` (37322) | GATE-COPY | E | never reset |
| `ActorHooks/Item.cpp:174` | `HookAddDeathItems` (37198) | GATE-COPY | E | none added |
| `Havok/CopyRagdollPhysics.cpp:223` | `DriveToPose` (shared body of `HookDriveToPose` 58291, `HookDriveWithoutAnimation` 58292) | BRANCH (copy **or** `Played(formId)`) | M (after original) | `ApplyBodies`: owner's body frames |
| `Misc/SubtitleManager.cpp:36` | `HookShowSubtitle` (52626) | BRANCH (owned non-player posts `SubtitleEvent`) | E | — |
| `Misc/SubtitleManager.cpp:39` | same | GATE-COPY | E | no subtitle |
| `Effects/InvisibilityEffect.cpp:19` | `HookFinish` (34370); actor is the effect's target | BRANCH | E | zeroes Invisibility AV, then original |
| `AI/KnockState.cpp:17` | `HookUpdateKnockState` (39896) | GATE-COPY when alive and knock state 1 or 3 | E | no get-up choice |
| `ActorHooks/Movement.cpp:22` | `HookSetPosition` (19790); one bool used twice (`:27` refuse, `:49` rest height) | BRANCH | E + M | refused unless engine places it; then owner's height |
| `ActorHooks/Movement.cpp:67` | `HookTransformDelta` (37996); actor from the sink pointer | BRANCH | E | lying in ragdoll: original under `ScopedReferencesOverride` |
| `ActorHooks/Movement.cpp:116` | `HookApplyMovement` (37356) | BRANCH (original skipped) | E | `StepCopy`: step to owner's place |
| `ActorHooks/Movement.cpp:187` | `HookUpdateAI` (37347) | BRANCH (original skipped) | E | `UpdateCopyAI`: body upkeep only |
| `Bridges/DialogueBridge.cpp:167` | `HookBeginTopicInfo` (25616) — a hook in a bridge file; flag is the speaker's | GATE-COPY (returns 0) | E | copy begins no topic info |

`HitRules::PartyOf` callers (indirect uses, not counted above): `Magic/MagicTarget.cpp:104,105`,
`ActorHooks/Combat.cpp:36` (`HookDamageActor` 37335), `Combat/WorldHits.cpp:40`, `Combat/Traps.cpp:28,56`,
`Combat/MeleeStagger.cpp:23`, and `RideTogether` in the same header. All are ARG into `HitRules` / `TrapRules`.

### Bridges (port implementations)

| file:line | port method | class | what the test does |
|---|---|---|---|
| `Bridges/SkyrimBridge.cpp:35` | `SetActorCopy` | BRIDGE | reads old value to detect copy→owned (release) |
| `Bridges/SkyrimBridge.cpp:207` | `SetActorBaseLevel` | BRIDGE | copy only |
| `Bridges/SkyrimBridge.cpp:239` | `IsActorCopy` | BRIDGE | the port's read (40 sync callers per ownership.md) |
| `Bridges/SkyrimBridge.cpp:470` | `ApplyActorLooks` | BRIDGE | copy with temporary base only |
| `Bridges/SkyrimBridgeInternal.h:95` | `ResumeCopyGraph` (queued by `ResumeActorAnimation`, `SkyrimBridge.cpp:137`) | BRIDGE | copy only, re-checked each queued frame |
| `Bridges/SkyrimBridgeMagic.cpp:189` | `SetCopyEffects` | BRIDGE | copy only |
| `Bridges/SkyrimBridgeMovement.cpp:17` | `MoveActorTo` | BRIDGE | copy: clears `HasCopyGoal`; both moved |
| `Bridges/SkyrimBridgeMovement.cpp:94` | `SetCapsuleCollision` | BRIDGE | copy only |
| `Bridges/SkyrimBridgeMovement.cpp:115` | `SetCopyPhysics` | BRIDGE | copy only |
| `Bridges/SkyrimBridgeCombat.cpp:106` | `CopyLeaveKillMove` | BRIDGE | copy only |
| `Bridges/SkyrimBridgeCombat.cpp:164` | `CopyEnterKillMove` | BRIDGE | copy only |
| `Bridges/SkyrimBridgeCombat.cpp:173` | `TakeTrapHit` | BRIDGE | **owned** only |
| `Bridges/SkyrimBridgeCombat.cpp:180` | `StaggerActor` | BRIDGE | **owned** only |
| `Bridges/SkyrimBridgeCombat.cpp:191` | `SetCopyCombat` | BRIDGE | copy only (and in a cell) |
| `Bridges/SkyrimBridgeState.cpp:98` | `SetCopyActorStateFlags` | BRIDGE | copy only |
| `Bridges/SkyrimBridgeState.cpp:107` | `SetCopyNoise` | BRIDGE | copy only |
| `Bridges/SkyrimBridgeState.cpp:116` | `SetCopyAlpha` | BRIDGE | copy only |
| `Bridges/SkyrimBridgeState.cpp:200` | `SetCopyAiFields` | BRIDGE | copy only |
| `Bridges/AnimationBody.cpp:154` | `AnimationBody::IsCopy` (`IAnimationBody`) | BRIDGE | the port's read; no null check on `ActorOf` |
| `Bridges/BodyBridge.cpp:273` | `BodyBridge::Find` | BRIDGE | copy: body group set to `kPlayed` |
| `Bridges/BodyBridge.cpp:473` | `BodyBridge::RestRagdoll` | BRIDGE | owned, alive, not knocked: refused |
| `Bridges/HostEngine.cpp:340` | `HostEngine::ReadEye` | BRIDGE | copy only (a guest's character on the host) |
| `Bridges/HostEngine.cpp:484` | `HostEngine::Activate` | BRIDGE | activated NPC must be **owned** |
| `Bridges/HostEngine.cpp:540` | `HostEngine::TouchTrap` | BRIDGE | copy only |
| `Bridges/DevToolsBridge.cpp:35` | `DevToolsBridge::KillHostiles` | BRIDGE | skips players and copies |

Bridge shape: 17 are "copy only" (already `Copy*`/`SetCopy*` in name for 9), 4 "owned only"
(`TakeTrapHit`, `StaggerActor`, `Activate`, `KillHostiles`), 2 pure reads (`IsActorCopy`, `AnimationBody::IsCopy`),
2 mixed (`SetActorCopy`, `MoveActorTo`), `RestRagdoll` owned-refuse. These map directly onto ownership.md phase 4
(`const CopyActor&` / `const OwnedActor&` parameters).

## Part 3 — per file: split into `OnOwned` / `OnCopy`?

| File | Split | Why | Null / not-in-session at entry |
|---|---|---|---|
| `EquipManager.cpp` (6 hooks) | **yes** | each is "copy: refuse unless override; owned: post unless override/queued; then original" — two tests, same extension, top of hook | `apActor` null-checked (returns nullptr). `apItem`/`apSpell`/`apData` deref'd unchecked. Unsynced actor = owned: posts events offline too |
| `ActorHooks/Movement.cpp` | **yes** for 37356, 37347 (already `StepCopy` / `UpdateCopyAI`); **partly** 19790, 37996 | 19790 mixes non-actor refs, the player, recursion guard and two copy uses; 37996 differs only by a scoped override | 19790: `apThis` may be null and may be a **non-actor** (`formType != Actor::Type`, `:32`), extension null-checked. 37996: extension null-checked. 37347: third state **held on guest** (`:190`) — needs a place in the split (owned / copy / held) |
| `References.cpp` | **yes** 39114, 37570; **partly** 38959 | 38959 goes through `CopyPackage::Put(isCopy, …)`: the rule would become copy-only | 39114, 38959: `apActor` null-checked. 37570: `apThis` not checked |
| `CopyAiState.cpp` | **yes** | 3 entry tests; two are ARG into `CopyPackage::Read` / `CopyCombat::MayStart` whose `aCopy` parameter would go | none checked (`apThis`/`apActor` deref'd) |
| `Combat/CopyCombatGroups.cpp` | **yes** for the 4 hooks; helpers n/a | all entry; 46873/46874 need `s_holding` kept in the copy path; 38566's copy part runs after the original | hooks deref `apActor` unchecked. `HeldByOwners` null-checks; it runs on the **combat job** (flag is atomic for it) and ORs `KillHeld` |
| `ReferenceHooks/World.cpp` | **yes** | 3 entry gates; owned path = original + `RecordMove` | `apThis` is a TESObjectREFR, **often not an actor**: form-type test first; `OnOwned` must also cover non-actors |
| `ActorHooks/Item.cpp` | **yes** | 2 pure entry gates | `apThis` unchecked |
| `ActorHooks/Speech.cpp` | **yes** | post / refuse at entry; removes the dead "not ours" arm | `apThis` unchecked |
| `Misc/SubtitleManager.cpp` | **yes** | post / refuse at entry | speaker is a TESObjectREFR: `Cast<Actor>` null → falls to original (non-actor speakers, null speaker) |
| `ActorHooks/Detection.cpp` | **partly** | 37711 yes; 42704 is about **two** actors (witness copy × target local player): **done (5b)**, the witness's side answers and takes the target | 42704: witness/target from handles, null-checked |
| `Magic/ActorMagicCaster.cpp` | **yes** | 34144 gate, 34140 owned-post, 34143/34145 copy flag | caster actor **can be null** (comment `:27`): `CastingSafety::ExtensionOf` null → original. All four need a "no actor" path |
| `Magic/MagicTarget.cpp` | **yes** (3 hooks via `CopyEffectsOf`) | copy answers, else original | target may be a non-actor / null: null → original |
| `AiStateEvents.cpp` | **partly** | 38009: copy pre-step, shared original bracketed by `s_copyTracking`, owned post-step; splits as two wrappers round one call | `apActor` deref'd; early pass-through when no high process or no users |
| `Animation.cpp` | **partly / no** | 38949 **no**: one long body, the flag is one of five inputs to `ActionRules::Before`, plus the partner's flag and `PairHalf`; owner and copy share the capture/record tail. 20123 / 42838: yes but the split is "copy or `KillHeld`" vs rest, not owned vs copy. 63092: per contact body, not per hook actor | 38949: `apAction->actor` deref'd unchecked. 20123: any TESObjectREFR, player excluded by pointer. 63092: bodies' refs null/non-actor checked |
| `Havok/GraphStreamHooks.cpp` | **partly** | 63050: copy part runs after the original, owned part needs `WorldGate` + `CopiesHave`; `:249` is a deferred re-check (the actor may have been released since) — a token cannot be kept there | graph holder null-checked; holder may be a non-actor (form-type test) |
| `Havok/CopyRagdollPhysics.cpp` | **partly** | "copy **or** an owned corpse another game moves (`Played`)": not an owner split | driver's holder may be a **non-actor** (a bow; crash note `:221`), `Cast` null-checked |
| `Combat/PartyAggro.cpp` | **partly** | all three are "owned and not a player" after the original; the copy path is "nothing". `Select`'s actor comes from the controller | 38606: victim/attacker null-checked. 47191: `pActor` null-checked. `IsPartyEnemy` null-checked |
| `ActorHooks/Combat.cpp` | **partly** | 38459 yes. 35086: gate only inside (health, positive value); other effects pass both ways. 37335 goes through `PartyOf`/`HitRules::Lands` (two actors) | 35086: `apTarget` and its extension null-checked (`:94`). 38459: unchecked |
| `ActorHooks/Mount.cpp` | **partly** | 37905 owned-post after original: yes. 41539 posts for both with a flag: the event's consumer decides | 41539: rider from a handle, null-checked. 37905: `apMount` null-checked, `apThis` not |
| `Projectiles/Projectile.cpp` | **partly** | shooter may be an object or nobody: three ways (no actor / owned / copy), after `TrapRules::SendsLaunch` | `arData.pShooter` null or **non-actor**; extension null-checked |
| `Effects/InvisibilityEffect.cpp` | **yes** | copy pre-step then original | effect, target, actor null-checked |
| `AI/KnockState.cpp` | **yes** | entry gate with a state condition | `apActor` unchecked |
| `Bridges/DialogueBridge.cpp` | **yes** (25616) | entry gate | speaker handle null-checked; no speaker → original |
| `StealthEye.cpp`, `Actor.cpp`, `TESObjectREFR.cpp`, `PlayerHands.cpp`, `Combat/HitOwnership.h` | n/a (no hook body) | helpers: `PartyOf` and `IsHeldOnGuest` are the natural seeds of "make the token once" — `PartyOf` already returns None / LocalPlayer / OtherPlayer / Local / Copy, with None for a null extension | `PartyOf` handles null actor and null extension (`Party::None`) |
| Bridges (11 files) | n/a → phase 4 | tests become parameter types | all null-check `GetActor` except `AnimationBody::IsCopy` (`ActorOf(...)->`), `SkyrimBridge.cpp:470` (`pActor` guarded through `pNpc`) |

Hooks where the actor can be null, a non-actor, or not in the session at entry (summary):
- Null or non-actor possible and handled: 19790 `HookSetPosition`, 19787-19789 rotates, 52626 subtitle, 34144/34140/
  34143/34145 caster, 34517/34518/34513 magic target, 44108 launch, 58291/58292 ragdoll driver, 63050 synchronized
  clip, 20123 graph update, 63092 contact, 35086 actor effect, 41539 detach, 25616 topic info, 34370 invisibility.
- Actor dereferenced with no null check (engine is trusted to pass one): 38949, 42838, 37247, 37399, 38561, 46873,
  46874, 38565, 38566, 37570, 37322, 37198, 37542, 37711, 38459, 39896, 37356, 37347, 38009, 37905.
  UNSURE whether any of these can really receive null: not checked in IDA.
- Not in the session: every hook above runs offline and for unsynced actors with `IsLocal() == true`; none tests the
  session except through `IsHeldOnGuest` (37347, 19727) and module switches (`s_users`, `s_active`, `s_holding`,
  `GuestNpcs::Session()`). An `Own(actor)` that means "this game simulates it **in the session**" would change
  behaviour for the owned-posts-event hooks offline (today they post; the sync side drops them). To decide before
  phase 5.

## Part 4 — totals

Per class (97 lines; `Speech.cpp:34` holds two calls, both LOG):

| Class | Lines |
|---|---|
| BRIDGE | 25 |
| BRANCH | 34 (of which: owned-only event post 11; copy replaces the original 6; copy-only filter 4; other 13) |
| GATE-COPY | 21 (9 conditional on an override, a state or an effect kind) |
| ARG | 14 |
| GATE-OWNED | 2 |
| LOG | 1 |
| **Total** | **97** |

Position of the 72 non-bridge lines: E (entry) 41, M (mid / after original) 23, H (helper) 8.

Per file (lines; `C`=IsCopy, `L`=IsLocal calls):

| File | Lines | Classes |
|---|---|---|
| `EquipManager.cpp` | 12 (6C 6L) | 6 GATE-COPY, 6 BRANCH |
| `Animation.cpp` | 6 | 3 ARG, 3 BRANCH |
| `Combat/CopyCombatGroups.cpp` | 6 | 2 ARG, 4 BRANCH |
| `Bridges/SkyrimBridgeCombat.cpp` | 5 | 5 BRIDGE |
| `References.cpp` | 4 | 1 GATE-COPY, 1 ARG, 2 BRANCH |
| `ActorHooks/Movement.cpp` | 4 | 4 BRANCH |
| `Bridges/SkyrimBridge.cpp` | 4 | 4 BRIDGE |
| `Bridges/SkyrimBridgeState.cpp` | 4 | 4 BRIDGE |
| `ActorHooks/Speech.cpp` | 3 (2C 2L) | 1 LOG, 1 BRANCH, 1 GATE-COPY |
| `CopyAiState.cpp` | 3 | 2 ARG, 1 BRANCH |
| `Combat/PartyAggro.cpp` | 3 | 1 BRANCH, 2 GATE-OWNED |
| `Magic/ActorMagicCaster.cpp` | 3 (2C 1L) | 1 GATE-COPY, 2 BRANCH |
| `ReferenceHooks/World.cpp` | 3 | 3 GATE-COPY |
| `Bridges/HostEngine.cpp` | 3 | 3 BRIDGE |
| `Bridges/SkyrimBridgeMovement.cpp` | 3 | 3 BRIDGE |
| `ActorHooks/Combat.cpp` | 2 (1C 1L) | 2 GATE-COPY |
| `ActorHooks/Detection.cpp` | 2 | 2 ARG |
| `ActorHooks/Item.cpp` | 2 | 2 GATE-COPY |
| `ActorHooks/Mount.cpp` | 2 (2L) | 1 BRANCH, 1 ARG |
| `Havok/GraphStreamHooks.cpp` | 2 | 2 BRANCH |
| `Misc/SubtitleManager.cpp` | 2 (1C 1L) | 1 BRANCH, 1 GATE-COPY |
| `TESObjectREFR.cpp` | 2 | 2 BRANCH |
| `Bridges/BodyBridge.cpp` | 2 | 2 BRIDGE |
| `Actor.cpp` | 1 | ARG |
| `AiStateEvents.cpp` | 1 | BRANCH |
| `AI/KnockState.cpp` | 1 | GATE-COPY |
| `Combat/HitOwnership.h` | 1 (1L) | ARG |
| `Effects/InvisibilityEffect.cpp` | 1 | BRANCH |
| `Havok/CopyRagdollPhysics.cpp` | 1 | BRANCH |
| `Magic/MagicTarget.cpp` | 1 | BRANCH |
| `PlayerHands.cpp` | 1 | GATE-COPY |
| `Projectiles/Projectile.cpp` | 1 | GATE-COPY |
| `StealthEye.cpp` | 1 | ARG |
| `Bridges/AnimationBody.cpp` | 1 | BRIDGE |
| `Bridges/DevToolsBridge.cpp` | 1 | BRIDGE |
| `Bridges/DialogueBridge.cpp` | 1 | GATE-COPY (a hook) |
| `Bridges/SkyrimBridgeInternal.h` | 1 | BRIDGE |
| `Bridges/SkyrimBridgeMagic.cpp` | 1 | BRIDGE |
| **38 files** | **97** | |

Against `docs/design/ownership.md` ("86 `IsCopy()` in 25 files"): this count is 84 `IsCopy()` calls + 14 `IsLocal()`
in 38 files outside `ActorExtension.*` (86 with the two inside `ActorExtension.cpp`). The file count there is low.

Not in the 97 but the same question asked another way (found, not classified one by one):
- `IsOtherPlayer()` / `IsLocalPlayer()` (each reads the copy bit): 23 lines in 14 files, e.g. `Actor.cpp:494,1258,
  1301,1325,1344`, `Papyrus/GuestSight.cpp:27`, `Papyrus/GuestScripts.cpp:175`, `Bridges/CrimeBridge.cpp:55`,
  `Magic/MagicTarget.cpp:43,209`, `AI/FollowerTargets.cpp:86`, `ActorHooks/Mount.cpp:59,69`,
  `ActorHooks/Combat.cpp:221`, `ActorHooks/Speech.cpp:20`, `Misc/StoryEvents.cpp:65,214`.
- `HitRules::PartyOf` callers: 8 (listed in Part 2).
- `KillHeld` ORed with the flag: 3. `PairedWithCopy`: 1 reader (`Animation.cpp:173`).
- `Actor::IsHeldOnGuest`: `ActorHooks/Movement.cpp:190`, `ReferenceHooks/Load.cpp:14`, `Actor.cpp:1140-1166`.

## What stands out for the refactor

1. `IsLocal()` is only `!IsCopy()`: there is no "not in the session" value, and "held on a guest" is a third state
   known to two hooks. A token made at entry needs to say which of owned / copy / held / no actor it is; `PartyOf`
   is the closest thing that exists.
2. 41 of 72 non-bridge tests are already the hook's first decision; about 21 hooks split mechanically.
3. The ones that do not split by owner: 38949 `HookPerformAction` (rule with five inputs and a partner),
   42704 detection and the hit path (two actors), 58291/58292 and 20123/42838 (copy **or** `KillHeld` / `Played`),
   47191 and 38606 (owned **and** not a player, after the original).
4. 14 ARG uses pass the bool into a sync rule (`CopyCombat::MayStart`, `CopyPackage::Read/Put`,
   `ActorStateRules::MakesOwnNoise`, `DetectionRules::*`, `ActionRules::Before`, `ReplayState::ContactKills`,
   `GuestNpcs::Held`): splitting the hook makes the rule's bool parameter constant, so those rules and their unit
   tests change with it.
5. Dead code: `Speech.cpp:34` "not ours", `Speech.cpp:39` `else if (IsCopy())`.
