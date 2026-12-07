# Ownership inventory: Code/sync (read 2026-12-07, branch agent/code-tour, working tree)

Paths are under `Code/sync/` unless said. Tests (`*_tests.cpp`) left out. Classes: READ / OWNED / COPY / EITHER /
NOT-ACTOR / UNSURE. "guard" = the ownership test the caller makes before the call.

## Findings that change the plan (read first)

1. **Most acting methods are COPY, not OWNED**: 73 COPY, 10 OWNED, 14 EITHER, 6 UNSURE (103 acting; 78 READ, 16 NOT-ACTOR).
   `CopyActor` (phase 2) carries the weight; `OwnedActor` alone converts only combat (8) and two others.
2. **A third state exists: a held copy.** `HeldCopyComponent` actors have neither Local nor Remote and no session id
   (`core/SessionIds.cpp:33`), yet are acted on: `KeepActor` (`characters/GuestCopies.cpp:22`), `SetActorHidden` (`:29`),
   `SetActorCopy/SetActorHidden/EnableActor` (`characters/CharacterService.cpp:318-325`). `OwnedActor` holds a session id;
   a `CopyActor` for these cannot.
3. **A fourth: an actor in no session.** `DeleteActor` on a guest-made stranger (`characters/CharacterService.cpp:254-258`,
   `:297-299`): not a copy, not owned. No token fits; stays on form id or needs its own.
4. **Two sources of truth disagree in the checks**: 39 `IsActorCopy(` (engine flag) vs ~80 Local/Remote component tests.
   Several sites ask both for one actor (`characters/CharacterService.cpp:211`, `:407+410`, `:511+521`;
   `actorstate/ActorStateService.cpp:91+108`): the second catches a reused form id. A token made from one source loses that.
5. **Acting calls with no guard today** (a token would add a check, not remove one):
   - `magic/MagicService.cpp:127-157` ApplyCast -> `GenerateMagicCasters:153,163`, `SetMagicCasterDualCasting:165`,
     `CastSpell:179`, `InterruptCast:154`. A record applier, and `CopyRecords::OnSessionId` runs appliers for an owned
     actor too (`characters/CharacterServiceSpawn.cpp:482`).
   - `magic/MagicService.cpp:230-238` (`InterruptCast`), `:422-437` (`RemoveSpell`).
   - `magic/EffectVisualsService.cpp:225` `StopEffectHitVisuals` on a cached form id.
   - `characters/CharacterServiceLooks.cpp:84` `ApplyActorLooks` (session id only). Done (3h): `Copy()`, a non-copy's
     looks stay pending with a debug line, as the bridge's own copy test kept them before.
   - `characters/CharacterServicePlacement.cpp:168,176` `KillActor/RespawnActor/ActorFixVampireLordModel` (WaitingFor3D view).
     Done (3h): `Copy()` once per actor, both skipped with a debug line when there is none.
   - `characters/CharacterServiceSpawn.cpp:247` `SetActorCommandingActor`. Done (3h): `Copy()` of the summon, a debug line
     when there is none.
   - `dialogue/GuestDialogue.cpp:105,138,176,178` speech on `NpcSessionId()`'s form (copy by role only). Done (3b):
     `Copy()` before each, a debug line when there is none.
   - `crime/CrimeService.cpp:44,50,65,71` `Judge/AskWitnesses`; `death/DeathService.cpp:248` `SetSpectatorTarget`.
     Crime done (3f): `Copy()` before each, a debug line and no judgment (not caught) when there is none.
   - `actorstate/ActorValueService.cpp:416` held blow applied later with no re-check (guard was at `:389`, frames before).
     Done (3d): `Own()` before it, a warn and the blow dropped when the actor is no longer this game's.
   - `mounts/MountService.cpp:409,412` `ActorHoldMount/ActorEndMountPair`.
6. **Order problem**: in `OnCharacterSpawn` the copy is marked at `characters/CharacterServiceSpawn.cpp:142`, but
   `SetupActorFaceGen:105` and `PaintFace:107` run before it, and `RemoteComponent` is only added at `:207` after ~15
   acting calls. A `CopyActor` made from the component cannot exist for lines 142-206.
7. `IActorMagic::ActorEquipShout` duplicates `IFormBridge::ActorEquipShout` (`ports/IFormBridge.h:109`); sync calls only
   the IFormBridge one (`items/InventoryService.cpp:280`). Items' acting calls are almost all on IFormBridge (skipped
   here), so phase 4 "items first" converts 2 methods unless IFormBridge is in scope.

## Part 1: port methods

### actorstate/IActorState.h
| method | class | evidence |
|---|---|---|
| GetActorValue / GetActorPermanentValue / GetActorTemporaryValue / GetActorBaseValue | READ | const |
| SetActorValue | COPY (done) | comment; actorstate/ActorValueService.cpp:486 (guard :465 BySession<..Remote>) |
| ForceActorValue | EITHER (owner heals; copy's max and pools) | owned :437 (guard :389); copy :516 (guard :499), :540 (guard :535) |
| SetActorValues | COPY (done) | ActorValueService.cpp:525 (guard :524); characters/CharacterServiceSpawn.cpp:179 (after SetActorCopy :142) |
| GetActorFactions | READ | const |
| SetActorFactions | COPY (done) | actorstate/ActorStateService.cpp:224 (guard :222) |
| GetActorStateFields | READ | const |
| SetCopyActorStateFlags | COPY (done) | comment; ActorStateService.cpp:139 (guard :132) |
| SetCopyNoise | COPY (done) | comment; ActorStateService.cpp:147 |
| SetCopyAlpha | COPY (done) | comment; ActorStateService.cpp:150 |
| GetActorAiFields | READ | const (read for copies too: ActorStateService.cpp:143) |
| SetCopyPerks | COPY (done) | actorstate/PerkService.cpp:52 (guard :50) |
| SetCopyAiFields | COPY (done) | actorstate/AiStateService.cpp:66 (guard :63), :165 (guard :163) |

### animation/IActorAnimation.h
| method | class | evidence |
|---|---|---|
| IsAnimationGraphReady | READ | const |
| SaveActorGraphState | READ | const |
| LoadActorGraphState | COPY, done (3c) | comment ("loading it into a copy"); no caller in Code/sync (GameTests only) |
| GetActorLatestAnimation | READ | const |

### animation/IAnimationBody.h
Every acting call is in `AnimationSystem::Update`, reached only from `movement/MovementService.cpp:298-305`, a
`view<RemoteComponent, RemoteAnimationComponent, FormIdComponent>`: `aFormId` is a copy.
| method | class | evidence |
|---|---|---|
| Exists, IsDead, IsCopy, IsPlayer, IsMount, InKillMove, InPairClip, GraphReady, KnockState, StateOf, Direction, ClashPartner, PoseHeldUntil | READ | const |
| KindOf | NOT-ACTOR | an action id |
| Step | COPY, done (3g) | comment; animation/AnimationSystem.cpp:95 |
| PairStops | COPY, done (3g) | comment; AnimationSystem.cpp:43 |
| DriveGraph | COPY, done (3g) | comment; AnimationSystem.cpp:40 |
| SetState | COPY, done (3g) | AnimationSystem.cpp:160 |
| SetLatestAnimation | COPY, done (3g) | AnimationSystem.cpp:37 |
| LoadGraphStateFlags / LoadGraphState | COPY, done (3g) | AnimationSystem.cpp:67 |
| RequestClips | COPY, done (3g) | AnimationSystem.cpp:319 |
| PlayReplayed | COPY, done (3g) | AnimationSystem.cpp:197 |
| StopPairClip | EITHER (copy, then this game's player) | AnimationSystem.cpp:48 (copy), :52 (cPlayer = ClashPartner) |
| EnterKillMove | EITHER (copy half; partner copy or taken) | AnimationSystem.cpp:141 (copy), :142 (action.TargetId, either per :133) |
| YieldPair(aCopy, aOwn) | COPY + OWNED (two tokens), done (3g) | AnimationSystem.cpp:298; partner own per :287-289 |
| KillBesideGraph | COPY, done (3g) | AnimationSystem.cpp:111 |
| KillWithDeathAction | COPY, done (3g) | AnimationSystem.cpp:229 |
| StandUp | COPY, done (3g) | AnimationSystem.cpp:150 |

### characters/IActorIdentity.h
| method | class | evidence |
|---|---|---|
| ActorExists, IsActorStillLoading, IsActorDead, IsPlayerSummon, IsOtherPlayer, IsActorCopy, GetCommandingActor, IsBleedingOut, GetActorBaseFormId, GetActorDisplayName, GetActorRaceFormId, GetActorBaseWeight, ActorHas3D, IsActorTemporary, IsActorMount, IsActorVampireLord, IsActorDisabled, IsActorDeleted, GetActorCommandingActorFormId, GetActorMount, GetActorSitState, GetActorNpcTemplateBaseFormId, IsActorNpcTemporary, IsActorLeveled, GetActorFaceTints, IsActorFacePainted | READ | const (26) |
| SetActorCopy | EITHER (it is the transition itself) | characters/CharacterService.cpp:140,162,188,320,420; CharacterServiceSpawn.cpp:142,486 |
| SetActorPersistent | EITHER (own ridden mount; players' copies, party mounts) | mounts/MountService.cpp:212 (own, guard :208), :244 (any); CharacterServiceSpawn.cpp:186 (copy) |
| KeepActor | EITHER (3h: OnDisconnected lets go of kept copies after DropCopies and SetActorCopy(false) made them this game's) | characters/GuestCopies.cpp:22; CharacterService.cpp:336 |
| SetActorPlayer | EITHER (own 0x14; a player's copy) | CharacterService.cpp:172; CharacterServiceSpawn.cpp:181 |
| KillActor | COPY (done, 3h) | actorstate/ActorValueService.cpp:577 (guard :563); CharacterServiceSpawn.cpp:196; CharacterServicePlacement.cpp:168 |
| RespawnActor | COPY (done, 3h) | CharacterServiceSpawn.cpp:196; CharacterServicePlacement.cpp:168 |
| ResurrectActor | COPY (done, 3h) | ActorValueService.cpp:582 (guard :563) |
| ReanimateActor | COPY (done, 3h) | comment; ActorValueService.cpp:579 |
| ResumeActorAnimation | COPY (done, 3h) | ActorValueService.cpp:584 |
| DeleteActor | EITHER (copy; or an actor in no session: finding 3) | copy CharacterService.cpp:380 (:369), :415 (:407,:410); stranger :258 (:254), :299 |
| PayCrimeGoldToAllFactions | UNSURE (deleted, 3f) | no caller anywhere; PlayerCharacter's, its only use, went too |
| SetActorBaseFormId | COPY (done, 3h) | CharacterServiceSpawn.cpp:265 via ApplyNpcSnapshot (:143 after :142; :289 from :74) |
| SetActorDisplayName | EITHER (owner's name on copy; host's quest name on own) | copy actorstate/ActorStateService.cpp:215 (guard :213); own CharacterServiceSpawn.cpp:282 (guard :281) |
| SetActorBaseLevel | COPY (done, 3h) | CharacterServiceLooks.cpp:106 (from :96 under :90, and Spawn :191), :113 (view :111) |
| EnableActor | EITHER (3h: OnDisconnected enables a held copy after SetActorCopy(false)) | CharacterServiceSpawn.cpp:153,176; CharacterService.cpp:325 (held, guard :318) |
| DisableActor | COPY (done, 3h) | comment-free; CharacterServicePlacement.cpp:97 (FollowOwner, from CharacterService.cpp:385 guard :384, ClaimService.cpp:309) |
| SetActorHidden | EITHER (3h: OnDisconnected unhides a held copy after SetActorCopy(false)) | comment; GuestCopies.cpp:29; CharacterService.cpp:323; CharacterServiceSpawn.cpp:175 |
| SetActorIgnoreFriendlyHit | COPY (done, 3h) | CharacterServiceSpawn.cpp:187 |
| SetActorNotOnStealthMeter | COPY (done, 3h) | comment; CharacterServiceSpawn.cpp:188 |
| SetActorPlayerFaction | COPY (done, 3h) | CharacterServiceSpawn.cpp:189 |
| SetActorCommandingActor | COPY (done, 3h) | CharacterServiceSpawn.cpp:202, :247 (no guard at :247) |
| ActorFixVampireLordModel | COPY (done, 3h) | CharacterServicePlacement.cpp:176 (WaitingFor3D, set only at Spawn :220, :293) |
| ActorPutOnMount | COPY (rider; the mount is either) (done, 3h) | comment; mounts/MountService.cpp:258 (guard :229), :375 (guard :359) |
| ActorEndRide | COPY (done, 3h) | comment; MountService.cpp:395 (guard :394), :463 (guard :462) |
| ActorSeatOnMount | COPY (done, 3h) | comment; MountService.cpp:384 (guard :359) |
| ActorHoldMount | EITHER (copy rider; or the driver, maybe own player) | MountService.cpp:252 (copy, :229); :409 (driver, no guard) |
| ActorFinishDismount | COPY (done, 3h) | movement/MovementService.cpp:248 (view :196) |
| ActorEndMountPair | UNSURE | MountService.cpp:412: caller tests the driver is this game's player, never whose the mount is |
| SpawnActorFromNpc | NOT-ACTOR | an NPC base id; CharacterServiceSpawn.cpp:99 |
| ApplyActorLooks | COPY (done, 3h) | comment; CharacterServiceLooks.cpp:84 (no guard) |
| SerializeActorNpc | EITHER (a read in effect; non-const) | own CharacterServiceLooks.cpp:141, Spawn :427 via :470,:510; copy via :522 |
| MarkActorNpcChanged | OWNED (this game's player only) (done, 3h) | CharacterServiceLooks.cpp:140 (0x14); CharacterServiceSpawn.cpp:424 (isPlayer) |
| RelevelActor | COPY (done, 3h) | CharacterServiceSpawn.cpp:264 |
| SetupActorFaceGen | COPY, on form ids (3h: runs before SetActorCopy at spawn; that call releases a guest's held 3D, which painting needs, so it was not moved) | CharacterServiceSpawn.cpp:105 |
| PaintActorFace | COPY, on form ids (3h: as SetupActorFaceGen; its spawn call precedes SetActorCopy) | CharacterServiceLooks.cpp:121 (from :94 under :90; Spawn :107; :128 by FaceGenComponent) |
Not listed (no id): GetLoadedActorFormIds, CreateCustomActor.

### combat/IActorCombat.h
| method | class | evidence |
|---|---|---|
| DamageActorHealth | OWNED (done, 3d) | actorstate/ActorValueService.cpp ApplyForwardedHit (guard: Own() in OnHealthChange); RunHeldBlows makes its own Own() frames later, a warn and the blow dropped when none (decision 7) |
| GetCombatTargetFormId, GetKillerFormId, ActorKillCounted, ActorKillQueued, ActorCanPair, GetCombatGroup | READ | const |
| ReactToAttack | OWNED (done, 3d) | comment; ActorValueService.cpp ApplyForwardedHit (as DamageActorHealth); magic/MagicService.cpp:385 (Own() at the call; the :364 copy test stays for IFormBridge::AddMagicTargetEffect, 3e) |
| CopyEnterKillMove | COPY (done) | comment; actorstate/ActorStateService.cpp:174 (guard :132) |
| CopyLeaveKillMove | COPY (done) | comment; ActorStateService.cpp:179 |
| ActorHoldKill | OWNED (done; at the take itself) | characters/CharacterService.cpp:144, 4 lines after SetActorCopy(false) :140 |
| KillActorBy | OWNED (done) | comment; combat/HostTakeBacks.cpp:67 (after TakeOwnership :57) |
| ActorYieldPair | OWNED (done) | combat/KillMoveService.cpp:47 |
| ActorPerformPlainly | OWNED (done) | KillMoveService.cpp:101 |
| TakeTrapHit | OWNED (done) | comment; combat/GuestTraps.cpp:50 (guard :46) |
| StaggerActor | OWNED (done) | combat/CombatService.cpp:131 (guard :130) |
| SetCopyCombat | COPY (done) | comment; actorstate/AiStateService.cpp:166 (guard :163) |

### crime/ICrimeBridge.h
| method | class | evidence |
|---|---|---|
| Judge | COPY (done) (host: a guest's character) | crime/CrimeService.cpp:44,71; only guests' requests: crime/HostCrime.cpp:18-28. No guard in CrimeService |
| AskWitnesses | COPY (done) | comment ("this copy"); CrimeService.cpp:50,65 |
| PartyIsCriminalTo | READ | const |
Not id-first: UpdatePlayers(span of copies' form ids, CrimeService.cpp:157-159), LockCaught(attempt).

### dialogue/IActorSpeech.h
| method | class | evidence |
|---|---|---|
| ActorSpeakSound | COPY, done (3b) | dialogue/SpeechService.cpp:69 (guard :55); GuestDialogue.cpp:176 (no guard) |
| ActorStopCurrentDialogue | COPY, done (3b) | SpeechService.cpp:68; GuestDialogue.cpp:105 (no guard) |
| ActorShowSubtitle | COPY, done (3b) | comment; SpeechService.cpp:109 (guard :99); GuestDialogue.cpp:138,178 (no guard) |

### dialogue/IDialogueBridge.h
| method | class | evidence |
|---|---|---|
| GetOptionsFor | READ | const; dialogue/HostConversation.cpp:292 |
| GetVoiceSource | NOT-ACTOR | a topic info |
| Start | EITHER (host talks to own NPC; guest to a copy) | HostConversation.cpp:100; GuestDialogue.cpp:51,69 |
The Filters' callbacks take actor ids from the engine (not port calls into it).

### items/IActorItems.h
| method | class | evidence |
|---|---|---|
| IsWeaponDrawn, GetEquippedWeaponFormId, GetWeaponState | READ | const |
| SetActorWeaponDrawnEx | COPY (done) (in sync; name is general) | actorstate/ActorStateService.cpp:165 (guard :132), its only caller |
| ShowActorWeaponDrawn | COPY (done) | comment; ActorStateService.cpp:163 |

### magic/IActorMagic.h
| method | class | evidence |
|---|---|---|
| ActorEquipShout | UNSURE, deleted (3e) | no caller through IActorMagic anywhere (Code/engine, Code/harness too); IFormBridge's twin stays, called for a copy's worn repair (items/InventoryService.cpp:280) |
| GenerateMagicCasters | COPY, done (3e: tests added at ApplyCast and OnNotifyInterruptCast) | magic/MagicService.cpp:153,163 (ApplyCast), :237 (relay FromOwner, magic/HostMagic.cpp:19) |
| SetMagicCasterDualCasting | COPY, done (3e) | MagicService.cpp:165 |
| CastSpell | COPY, done (3e) | comment ("remote spell cast sync"); MagicService.cpp:179 |
| InterruptCast | EITHER (3e: the harness's `interrupt` ends this game's own cast, caster 0x14 by default) | MagicService.cpp:154, :238 (copy, behind the GenerateMagicCasters token); harness/TestHarness/CommandsInput.cpp:107 (own) |
| GetCastingSpellFormId, GetActiveMagicItemFormId, GetActorActiveEffects, GetActorInventory, GetEffectsDrawnOn, IsPlayingEffectHitVisuals | READ | const |
| RemoveSpell | EITHER (relayed to every other game, no test) | MagicService.cpp:437; HostMagic.cpp:21 (FromAnyone); sent for any target :401-417 |
| SetActorInventory | UNSURE (deleted, 3f) | no caller anywhere (Actor::SetActorInventory stays: CreationStart.cpp) |
| EffectHasHitVisuals | NOT-ACTOR | a magic effect |
| SetCopyEffects | COPY, done (3e) | comment; magic/EffectVisualsService.cpp:213 (guard :210) |
| PlayEffectHitVisuals | COPY, done (3e) | EffectVisualsService.cpp:216 (guard :210) |
| StopEffectHitVisuals | EITHER (3e: StopShown stops them on an actor that is no longer a copy: on disconnect CharacterService::OnDisconnected runs first and gives every placed copy back to its game, SetActorCopy(false)) | EffectVisualsService.cpp:201 (guard :198); :225 (no guard, cached form id) |
| FlashEffectHitVisuals | COPY, done (3e) | EffectVisualsService.cpp:113 (guard :112) |

### movement/IActorMovement.h
| method | class | evidence |
|---|---|---|
| MoveActorTo | EITHER (copy follows owner; own player, mount, taken-back NPC) | copy characters/CharacterServicePlacement.cpp:86,148, Spawn :170; own travel/TravelService.cpp:240 (0x14), mounts/MountService.cpp:487 (guard :484), Placement :55 from combat/HostTakeBacks.cpp:64 |
| SetActorRotation | EITHER (same callers) | copy Placement :87, Spawn :171; own Placement :56 (HostTakeBacks.cpp:64) |
| ApplyRemoteMovement | COPY, done (3c) | movement/MovementService.cpp:187,244,294 (view :196) |
| GetActorPosition, IsKnockedDown, IsLyingInRagdoll, IsOnGround, CapsuleCollides, BodiesLayer, GraphsStepPhysics, GetActorRotation, GetActorParentCellFormId, GetActorWorldSpaceFormId, IsActorCellAttached | READ | const |
| SetCapsuleCollision | COPY, done (3c) | comment; MovementService.cpp:287 |
| SetCopyPhysics | COPY, done (3c) | comment; MovementService.cpp:292 |

### ports/IPlayerBridge.h (the id is another actor; the player itself is always own)
| method | class | evidence |
|---|---|---|
| OpenFollowerInventory | UNSURE, left on form ids (plan) | followers/FollowerService.cpp:84: no ownership test; the NPC is own on the host, a copy on a guest, if both take this path |
| PlayerSitOnMountQuick | COPY, done (3i): a non-copy is a refused seat (the seat goes back) | comment; mounts/MountService.cpp:330 (asked only for a copy :301; no test at :328) |
| PlayerTakeReins | OWNED, done (3i): `Own()`, a warn when the horse is a copy here | MountService.cpp:221 (guard :208 + Holds :209) |
| SetSpectatorTarget | COPY, done (3i): 0 became `ClearSpectatorTarget()`; a non-copy is skipped with a debug line (decision 7) | death/DeathService.cpp:248 (own character left out :227) |
| ShowEnemyHealth | COPY, done (3i): `Copy()` after the component test (kept); skipped with a debug line | combat/CombatService.cpp:149 (guard :142), :166 |
| ShowItemChangeMessage, EquipSpell, EquipShout | NOT-ACTOR | item / spell / shout |
Not id-first: SetPassThrough(vector: own player + players' copies, travel/TravelService.cpp:246-264).

### ports/IHostEngine.h
| method | class | evidence |
|---|---|---|
| ReadEye | READ | const (a session id) |
| RecordActivation, RecordAnimation, RecordItems | NOT-ACTOR | an object (the 2nd id is an actor, data only) |
| Summon | COPY, done (3i): HostService's `HostGame::Summon` makes the token (session id there), a warn without | comment; magic/HostMagic.cpp:30-33 (host's own sender left out) |
| HearItemChange | COPY, done (3i): `InventoryService::ApplyItems`'s `IsActorCopy` became the `Copy()` handed to the hearer | comment (`aCopyFormId`); game/HostService.cpp:356 |
| RunFor | COPY, done (3i): `HostService::OnWorldCall` makes it, the existing warn without | comment ("its copy"); game/HostService.cpp:123,139 |
| RunConsoleOnTarget | UNSURE, left on form ids (plan) | world/HostObjects.cpp:69: the target is whatever the guest's console named (a host NPC or a player's copy); no test |
Not id-first: Activate(GameId, aNpcId, aActivatorId): the activator is a guest's copy (comment).

### ports/IGuestEngine.h
| method | class | evidence |
|---|---|---|
| ReadContainerItems, ReadObjectState, ReadCellChanges, ReadDrop, AdoptDrop, ReadPickUp | NOT-ACTOR | object / cell / drop tag |
No actor-id method.

### ports/IFormBridge.h (classified in 3j)
Callers read in `Code/sync`, `Code/engine`, `Code/plugin`, `Code/harness` and `Code/tests` (the engine and harness call
none of these but `SetObjectLock`). Paths are as of 3j.
| method | class | evidence |
|---|---|---|
| FormExists, GetFormType, IsTwoHandedWeapon, GetFormName, GetGlobalValue, LookupCellByCoords, GetLoadedMods, Is*Spell, IsMagicItem, ObjectHasLock, ObjectIsLocked, GetObjectLockLevel, GetObjectOpenState, IsObjectBaseFormType, IsLoadDoor, GetObjectInventory, GetActorEquipment, ActorIsWearingBodyPiece, ActorShouldWearBodyPiece | READ | const |
| SetGlobalValue, SetObjectLock, PoseObjectOpenState | NOT-ACTOR | a global; a door's or container's lock and lid |
| AddMagicTargetEffect | OWNED, done (3j) | magic/MagicService.cpp OnNotifyAddTarget (its copy test becomes `Own()`; the token also serves ReactToAttack below it). The fake models the engine's own AddTarget on any actor with its helper `AddsTargetEffect` |
| LaunchProjectile | NOT-ACTOR (acts on the world) | magic/ProjectileLaunches.h:47 from combat/CombatService.cpp:109: the shooter is attribution, a copy found by `RemoteComponent` (routing) or 0 for an object's shot; left on form ids |
| ActorDropOrPickUpObject | UNSURE | items/InventoryService.cpp OnNotifyInventoryChanges' Drop arm: no host rule sends `NotifyInventoryChanges` with `Drop` set (HostItems.cpp:37, :186), so it is never reached; left on form ids |
| TagStackInPlace | EITHER | items/InventoryService.cpp RenameAsParty: this game's player (0x14) and, from OnInventoryChangeEvent, another player's copy (`IsOtherPlayer`) |
| ObjectAddOrRemoveItem | EITHER | InventoryService.cpp: own player (OnNotifyItemGift, SetPartyItem(0x14), SetGold), other players' copies (SetPartyItem, CarryForEquip), the owner by routing (OnNotifyInventoryChanges), containers |
| SetCopyItemCount | COPY, done (3j) | InventoryService.cpp ApplyItems (its copy test becomes `Copy()`) |
| ActorResetInventory | OWNED, done (3j) | InventoryService.cpp RunNakedNPCBugChecks (its copy test becomes `Own()`) |
| ActorEquipShout, ActorUnequipShout, ActorResetEquipment, ActorEquipItem, ActorUnequipItem | COPY, done (3j) | InventoryService.cpp ApplyWorn, reached only from ApplyItems after its `Copy()`; ApplyWorn and CarryForEquip take the token (CarryForEquip's own copy test goes) |
| ActorWearStack | OWNED, done (3j) | InventoryService.cpp: OnNotifyItemGift and WearPartyItem (this game's player); OnNotifyInventoryChanges (HostItems delivers `ToOwner`, or to the looter's own player): `Own()` before each, a warn when the owner changed in flight |

### physics/IBodyBridge.h (classified in phase 6; not converted)
Callers read in `Code/sync`, `Code/engine`, `Code/plugin`, `Code/harness` and `Code/tests` (the harness calls none).
Classes are of a body (a `BodyKey`): AUTHORITY (this game is its `BodyAuthority`), FOLLOWER (another game is: its
state placed here), EITHER, NOT-BODY. "Test" is the `BodyAuthority` test at the call today, if any.
| method | class | evidence |
|---|---|---|
| Read, ReadTouching, ReferenceFormId | READ | const or reads; the only bridge calls behind a `GuestBodies` authority test (`ScriptKeyframed`, `Elsewhere`: `!Is(key, me)`, then `Read`) |
| Drive | FOLLOWER | physics/BodyService.cpp Show (another game's frames, from the playback the keeper's `Hears` let through) and Apply (a copy's ragdoll rest); no test at the call: on the host's game there is no `BodyAuthority` in `BodyService` at all |
| Glide, Place, Sleep, HoldAt | FOLLOWER | physics/BodyService.cpp PlaceRests: `RestPlacer`'s steps of another game's rest; no test at the call (`m_rests` is fed by the stream) |
| RestRagdoll | FOLLOWER | physics/BodyService.cpp Apply: another game's ragdoll rest on a copy or this game's own corpse; the only test is per actor (`SimulatesActor(session)`, waiting), not per body |
| Release | EITHER (an ownership change) | game/HostService.cpp EndPlayback (HostBodies' `EndPlayback`): a guest's states end and the host's own physics has the body again |
| SetMoving | EITHER | `true` is the authority's act: physics/BodyService.cpp Apply (the keys `GuestBodies::Update` took: no test, its `Touch`/`Grab`/`Spread` just made it so) and engine/Bridges/HostEngineBodies.cpp TakeBodies (the host's engine reads a body awake; the engine has no `BodyAuthority`). `false` gives it up: GuestBodies Drop (authority lost) and Update (its rest), HostEngineBodies (rested) |
| Forget | EITHER (an ownership change) | physics/BodyService.cpp Forget: on a take (this game becomes the authority), on a lost stream, from GuestBodies' confirm and HostService's EndPlayback |
| KeepMotion, Settle | NOT-BODY authority (world state) | engine/Bridges/GuestEngineBodies.cpp PlaceAtHostRest / FreePlaced: a host's world state row placed on a guest; no `BodyAuthority` in the engine |
| KnockDown, SetCopies | NOT-BODY | a copy's form id: BodyService KnockDown, Apply (the copies list) |
| ForgetAll, SetReferences | NOT-BODY | session end (BodyService OnDisconnected, HostEngine teardown); id lookups (HostEngine, GuestEngine) |

Result: no AUTHORITY-only method. The one authority act, `SetMoving(key, true)`, shares its method with giving a body
up, and one caller (`HostEngineBodies`) is in the engine, which holds no `BodyAuthority`. The 6 FOLLOWER methods sit
behind no authority test (the stream decides what they get), so a follower token would be a new per-body lookup and,
on the host's game, a new authority to ask: both outside phase 6's rules. Of `GuestBodies.cpp`'s 14 `Is`/`Of` tests,
none guards an acting bridge call (two guard `Read`; the rest route data). Phase 6 stops at this table.

## Part 2: check sites (Code/sync, non-test)

Left out as not ownership tests: `on_construct/on_destroy/on_update<Local|Remote>` listeners and their handlers'
`get<>` (actorstate 5, animation 2, combat 2, magic 3, core/ActorIndex 16), `emplace/remove/clear` of the components
(characters/CharacterService.cpp:116,145,159-160,341,438; CharacterServiceSpawn.cpp:207,478), the component headers.
"-> token": the test becomes making the token. "making place": an ownership transition, stays (moves to core).

### actorstate (25 sites; 12 -> token)
| file:line | guards | acting calls that would take the token |
|---|---|---|
| ActorStateService.cpp:91 view<FormId,Local> | owners declare state and name | none: reads, Declare |
| ActorStateService.cpp:108 !IsActorCopy | renamed event for own player only (second test inside the Local view) | none |
| ActorStateService.cpp:132 !IsActorCopy | state record applied to a copy | SetCopyActorStateFlags:139, SetCopyNoise:147, SetCopyAlpha:150, ShowActorWeaponDrawn:163, SetActorWeaponDrawnEx:165, CopyEnterKillMove:174, CopyLeaveKillMove:179 |
| ActorStateService.cpp:195 IsActorCopy | owner declares factions | none |
| ActorStateService.cpp:213 !IsActorCopy | owner's name onto copy | SetActorDisplayName:215 |
| ActorStateService.cpp:222 !IsActorCopy | owner's factions onto copy | SetActorFactions:224 |
| ActorValueService.cpp:124 ByForm<Remote> | copy's pools queued again | none here (-> :535) |
| ActorValueService.cpp:141 ByForm<Remote> | copy's death after its replayed action | none here (-> :563) |
| ActorValueService.cpp:153 ByForm<Remote> | copy loaded: pools, death again | none here (-> :535, :563) |
| ActorValueService.cpp:181 view Local | owners send value changes | none |
| ActorValueService.cpp:235 all_of<Local> | a hit on own actor is not sent | none |
| ActorValueService.cpp:305 view Local | owners send pools | none |
| ActorValueService.cpp:345 view Local | owners send death state | none |
| ActorValueService.cpp:374 view Remote | copy's death on a local death event | none here (-> :563) |
| ActorValueService.cpp:389 IsActorCopy | forwarded hit only on own | DamageActorHealth:427, ForceActorValue:437, ReactToAttack:446 (also reached late from :416) |
| ActorValueService.cpp:465 BySession<FormId,Remote> | owner's values onto copy | SetActorValue:486 |
| ActorValueService.cpp:499 BySession<FormId,Remote> | owner's maxima onto copy | ForceActorValue:516 |
| ActorValueService.cpp:524 IsActorCopy | copy's values after looks | SetActorValues:525 |
| ActorValueService.cpp:535 !IsActorCopy | copy's pools restored | ForceActorValue:540 |
| ActorValueService.cpp:563 !IsActorCopy | owner's death state onto copy | KillActor:577, ReanimateActor:579, ResurrectActor:582, ResumeActorAnimation:584 |
| AiStateService.cpp:63 !IsActorCopy | seated copy relinked | SetCopyAiFields:66 |
| AiStateService.cpp:90 IsActorCopy | only own read for scene refresh | none |
| AiStateService.cpp:123 view Local | owners send AI state | none |
| AiStateService.cpp:163 !IsActorCopy | AI record onto copy | SetCopyAiFields:165, SetCopyCombat:166 |
| PerkService.cpp:50 IsActorCopy | owner's perks onto copy | SetCopyPerks:52 |

### animation (5 sites; 0 -> token, 1 partly)
| file:line | guards | acting calls |
|---|---|---|
| AnimationSystem.cpp:121 body.IsCopy(partner) | pair on stream: whose the partner is | rule input (ReplayState); EnterKillMove:142 takes the partner either way |
| AnimationSystem.cpp:265 body.IsCopy(partner) | pair off stream | rule input; partly: YieldPair:298's own half |
| GraphStreamService.cpp:42 BySession<Remote,FormId> | ops fed to a copy's stream | none: GraphStreams::Feed (not a listed port) |
| GraphStreamService.cpp:61 BySession<Local,FormId> | owner asked for a sync point | none: WantPoint |
| GraphStreamService.cpp:67 BySession<Remote,FormId> | sync point loaded on a copy | none: GraphStreams::Load |
Signature: `AnimationSystem::Serialize(..., LocalComponent&, ...)` (AnimationSystem.cpp:350): owner-only by type already.

### characters (35 sites; 8 -> token, 10 making place)
| file:line | guards | acting calls |
|---|---|---|
| CharacterService.cpp:157 all_of<Local> | give up ownership | making place: SetActorCopy:162 |
| CharacterService.cpp:177 view<Remote> by CachedRefId | a loaded actor is a known copy | making place: SetActorCopy:188 |
| CharacterService.cpp:211 all_of<Remote,Player> && IsActorCopy | party copy kept on unload | none |
| CharacterService.cpp:254 !IsActorCopy && no session | guest-made actor refused | DeleteActor:258 (no token fits) |
| CharacterService.cpp:318 IsActorCopy (held copy) | held copy returned at disconnect | making place: SetActorCopy:320, SetActorHidden:323, EnableActor:325 |
| CharacterService.cpp:369 BySession<Remote> | a copy's removal | DeleteActor:380 |
| CharacterService.cpp:384 IsActorCopy | placed copy follows its owner | FollowOwner -> MoveActorTo/SetActorRotation (Placement :86-87), DisableActor (:97) |
| CharacterService.cpp:407 all_of<Remote> | release: a copy | making place (with :410) |
| CharacterService.cpp:410 IsActorCopy | still our copy (form id not reused) | making place: DeleteActor:415, SetActorCopy:420 |
| CharacterService.cpp:429 try_get<Local> | owner tells others it left | none |
| CharacterService.cpp:454 view<Remote,FormId> | party copies listed for travel | none |
| CharacterService.cpp:464 IsActorCopy | party copy not dropped | none |
| CharacterService.cpp:511 view<Remote,...> | presence of copies | with :521 |
| CharacterService.cpp:521 !IsActorCopy | a reused form id is a stranger | MoveActor:545 -> MoveActorTo (Placement :148) |
| CharacterService.cpp:566 view<Remote> | drop copies | none here (-> :407) |
| CharacterServiceLooks.cpp:57 BySession<FormId,Remote> | respawn a copy | none here (-> :407) |
| CharacterServiceLooks.cpp:90 ByForm<Remote> | face and level after looks | PaintActorFace:121, SetActorBaseLevel:106 (ApplyActorLooks:84 is before it) |
| CharacterServiceLooks.cpp:111 view<..Player,Remote> | level onto players' copies | SetActorBaseLevel:113 |
| CharacterServiceLooks.cpp:133 ByForm<Local>(0x14) | own player's looks sent | MarkActorNpcChanged:140, SerializeActorNpc:141 |
| CharacterServiceLooks.cpp:158 ByForm<Local>(0x14) | own player's revive sent | none |
| CharacterServicePlacement.cpp:171 try_get<Remote> | records applied at 3D | none |
| CharacterServiceSpawn.cpp:74 BySession<Remote> | spawn of a known copy: refresh | RelevelActor:264, SetActorBaseFormId:265 (via :289) |
| CharacterServiceSpawn.cpp:114 ByForm<Local> | spawn of an actor that is ours: ignored | none (it gates the whole copy-making body :142-207) |
| CharacterServiceSpawn.cpp:281 !IsActorCopy | host's name for own actor | SetActorDisplayName:282 |
| CharacterServiceSpawn.cpp:346 try_get<Remote> | a copy is not announced | none |
| CharacterServiceSpawn.cpp:352 any_of<Remote,Local> | in the session already | none |
| CharacterServiceSpawn.cpp:501 view<FormId,Local> | spawns of own actors | none |
| CharacterServiceSpawn.cpp:519 BySession<FormId,Remote> | spawn read from a copy | none (SerializeActorNpc, a read in effect) |
| CharacterServiceSpawn.cpp:551 BySession<FormId,Remote> | copy's live state read | none |
| ClaimService.cpp:67 IsActorCopy | `Own()` | THE making place |
| ClaimService.cpp:167 all_of<Local> | the claim is this game's | making place: TakeMember |
| ClaimService.cpp:179 all_of<Local> | ours taken by another game | making place: GiveUpOwnership:180 |
| ClaimService.cpp:206 !all_of<Remote> | take only a copy | making place: TakeOwnership:209 (SetActorCopy, ActorHoldKill) |
| ClaimService.cpp:231 all_of<Local> | give-back reads own actor | none |
| ClaimService.cpp:299 all_of<Local> | given back: a copy again, or copy follows | making place: GiveUpOwnership:302; FollowOwner:309 |
`GuestCopies.cpp` tests `HeldCopyComponent` only (finding 2).

### combat (10 sites; 3 -> token, +1 if the HUD call takes one)
| file:line | guards | acting calls |
|---|---|---|
| CombatService.cpp:71 ByForm<Local> | only own shots sent | none |
| CombatService.cpp:97 BySession<Remote,FormId> | shot relaunched from a copy | IFormBridge (ProjectileLaunches::Launch:109), not in Part 1 |
| CombatService.cpp:118 !IsActorCopy | own player's stagger of a copy sent | none |
| CombatService.cpp:130 !IsActorCopy | stagger applied to own | StaggerActor:131 |
| CombatService.cpp:142 ByForm<Remote> | hit feedback for a copy | ShowEnemyHealth:149 (HUD) |
| GuestTraps.cpp:46 IsActorCopy | trap hit on own | TakeTrapHit:50 |
| HostAggro.cpp:36 !IsActorCopy | threat counted for host's NPCs | none |
| HostAggro.cpp:69 IsActorCopy | pairs with copies dropped | none |
| HostAggro.cpp:78 view<FormId,Local> excl Player | host NPCs fighting the party | none |
| HostTakeBacks.cpp:45 !all_of<Remote> | take back only a copy | TakeOwnership:57, then PlaceAt:64 (MoveActorTo), KillActorBy:67 |
`KillMoveService.cpp:34,36,46,95` already use `claims.Own()`.

### core (2 sites; 0)
| file:line | guards | acting calls |
|---|---|---|
| CopyRecordsService.cpp:52 BySession<Local> | only the owner answers a record ask | none |
| SessionIds.cpp:12-19 try_get<Local>, try_get<Remote> | session id of either | none: pure data routing |
`ActorIndex.cpp:59-72` reads both components to key its index: where a single making place would sit.

### crime (1 site; 0)
| file:line | guards | acting calls |
|---|---|---|
| CrimeService.cpp:157 view<Remote,Player,FormId> | host: the players' copies | UpdatePlayers:159 (a span, not id-first) |

### death (1 site; 0)
| file:line | guards | acting calls |
|---|---|---|
| DeathService.cpp:266 BySession<Remote,Player> | spectated copy's name | none |

### dialogue (3 sites; 2 -> token)
| file:line | guards | acting calls |
|---|---|---|
| DialogueService.cpp:91 ByForm<Remote> (CopySessionId) | is the speaker a copy | none: session id out (GuestDialogue.cpp:128 closes the menu) |
| SpeechService.cpp:55 BySession<Remote,FormId> (+ `Copy()`, 3b) | owner's voice on the copy | ActorStopCurrentDialogue:68, ActorSpeakSound:69 |
| SpeechService.cpp:99 BySession<Remote,FormId> (+ `Copy()`, 3b) | owner's subtitle on the copy | ActorShowSubtitle:109 |
No test on the sending side: SpeechService.cpp:35, :77 send for any actor with a session id.

### game (2 sites; 0)
| file:line | guards | acting calls |
|---|---|---|
| HostService.cpp:241-245 ByForm<Local> else ByForm<Remote> | session id of either, for bodies | none: pure data routing |
| HostService.cpp:252 BySession<Remote> | copies' ragdoll rests kept for HostBodies | none (bodies, phase 6) |

### items (7 sites; 0 with the listed ports, 3 if IFormBridge is converted)
| file:line | guards | acting calls |
|---|---|---|
| InventoryService.cpp:80 IsActorCopy | waits for a copy's 3D | none |
| InventoryService.cpp:299 !IsActorCopy | only own actors' items touched | none |
| InventoryService.cpp:327 !IsActorCopy | own: declare; copy: apply again | none |
| InventoryService.cpp:338 view<FormId,Local> | owners declare items | none |
| InventoryService.cpp:365 !IsActorCopy | items record onto copy | IFormBridge only (add/remove, equip, :256-282). Done (3j): `Copy()` |
| InventoryService.cpp:637 !IsActorCopy | carry-for-equip on a copy | IFormBridge::ObjectAddOrRemoveItem:646. Done (3j): gone, CarryForEquip takes ApplyWorn's token |
| InventoryService.cpp:697 IsOtherPlayer or IsActorCopy | naked fix on own only | IFormBridge::ActorResetInventory:714. Done (3j): `Own()` |

### magic (7 sites; 4 -> token)
| file:line | guards | acting calls |
|---|---|---|
| EffectVisualsService.cpp:88 ByForm<Local> | own effects sent | none |
| EffectVisualsService.cpp:112 IsActorCopy | flash on copy | FlashEffectHitVisuals:113 |
| EffectVisualsService.cpp:198 IsActorCopy | visuals stopped on copy | StopEffectHitVisuals:201 |
| EffectVisualsService.cpp:210 !IsActorCopy | owner's effects shown on copy | SetCopyEffects:213, PlayEffectHitVisuals:216 |
| MagicService.cpp:36 ByForm<Local> (LocalIdOf; used :106, :188) | own caster's cast declared | none |
| MagicService.cpp:212 try_get<Remote> | applied casts forgotten with the copy | none |
| MagicService.cpp:364 IsActorCopy | effect applied to own only | ReactToAttack:385 (and IFormBridge::AddMagicTargetEffect:378). Done (3j): `Own()` for both |

### mounts (11 sites; 6 -> token)
| file:line | guards | acting calls |
|---|---|---|
| MountService.cpp:160 try_get<Local> | only own rider claims a ride | none |
| MountService.cpp:206 BySession<Local> (rider) | the ride is ours | with :208 |
| MountService.cpp:208 BySession<Local,FormId> (mount) + Holds | the mount is ours now | SetActorPersistent (KeepMount:212), PlayerTakeReins:221 |
| MountService.cpp:229 BySession<Remote,FormId> | copy rider onto its mount | ActorHoldMount:252, ActorPutOnMount:258 |
| MountService.cpp:301 ByForm<Remote> | board only a copy horse | none (request; PlayerSitOnMountQuick:330 comes a message later) |
| MountService.cpp:359 !IsActorCopy | ride part onto a copy | ActorPutOnMount:375, ActorSeatOnMount:384 |
| MountService.cpp:394 IsActorCopy | copy gets off | ActorEndRide:395 |
| MountService.cpp:441 ByForm<Local> (rider) | own ride's end sent | none |
| MountService.cpp:443 ByForm<Local> (mount) | own mount given back | none (ClaimService::GiveBack) |
| MountService.cpp:462 BySession<Remote,FormId> | copy rider off | ActorEndRide:463 |
| MountService.cpp:484 BySession<Local,FormId> | own mount carried on travel | MoveActorTo:487 |

### movement (4 sites; 2 -> token)
| file:line | guards | acting calls |
|---|---|---|
| MovementService.cpp:62 BySession<Remote,Interp,RemoteAnim> | snapshot points for a copy | none |
| MovementService.cpp:127 view<Local,LocalAnim,FormId> | own snapshots sent | none |
| MovementService.cpp:196 view<Remote,Interp> (+ `Copy()`, 3c) | copies driven | ApplyRemoteMovement:187,244,294, ActorFinishDismount:248, SetCapsuleCollision:287, SetCopyPhysics:292 |
| MovementService.cpp:298 view<Remote,RemoteAnim,FormId> | copies replayed | AnimationSystem::Update: every IAnimationBody acting call |

### physics (5 sites; 0 here: bodies are phase 6)
| file:line | guards | acting calls |
|---|---|---|
| BodyService.cpp:185 BySession<Remote> (CopyEntity/CopyOf) | a copy's ragdoll target | physics ports (skipped) |
| BodyService.cpp:197 BySession<Local,FormId> (OwnActorOf) | own corpse another moves | physics ports |
| BodyService.cpp:221 view<Remote,FormId> | the copies list | physics port SetCopies:224 |
| GuestBodies.cpp:355 ByForm<Remote> | copy's session id | none |
| GuestBodies.cpp:362 ByForm<Local>(0x14) | own player's session id | none |

### scripts (1), travel (2), world (1): 0 -> token
| file:line | guards | acting calls |
|---|---|---|
| scripts/GuestScene.cpp:27 BySession<Remote,Player> | host player's copy drives the scene | none |
| travel/TravelService.cpp:247 view<FormId,Remote,Player> | players' copies on the stack | SetPassThrough:264 (a mixed vector) |
| travel/TravelService.cpp:273 view<..Remote,Player..> | copies' places | none |
| world/ObjectService.cpp:84 !all_of<Local> | only own actors' activations sent | none |

## Part 3: totals

### Per interface (methods with an id first)
| interface | READ | OWNED | COPY | EITHER | UNSURE | NOT-ACTOR |
|---|---|---|---|---|---|---|
| IActorState | 7 | 0 | 8 (done) | 1 | 0 | 0 |
| IActorAnimation | 3 | 0 | 1 (done) | 0 | 0 | 0 |
| IAnimationBody | 13 | 0 | 13 (done; YieldPair takes both) | 2 | 0 | 1 |
| IActorIdentity | 26 | 1 (done) | 19 (done) | 10 (KeepActor, EnableActor, SetActorHidden found in 3h) | 1 (PayCrimeGoldToAllFactions deleted) | 1 |
| IActorCombat | 6 | 8 (done) | 3 (done) | 0 | 0 | 0 |
| ICrimeBridge | 1 | 0 | 2 (done) | 0 | 0 | 0 |
| IActorSpeech | 0 | 0 | 3 (done) | 0 | 0 | 0 |
| IDialogueBridge | 1 | 0 | 0 | 1 | 0 | 1 |
| IActorItems | 3 | 0 | 2 (done) | 0 | 0 | 0 |
| IActorMagic | 6 | 0 | 6 (done) | 3 (InterruptCast, StopEffectHitVisuals found in 3e) | 0 (2 deleted) | 1 |
| IActorMovement | 11 | 0 | 3 (done) | 2 | 0 | 0 |
| IPlayerBridge | 0 | 1 (done) | 3 (done) | 0 | 1 | 3 |
| IHostEngine | 1 | 0 | 3 (done) | 0 | 1 | 3 |
| IGuestEngine | 0 | 0 | 0 | 0 | 0 | 6 |
| **total** | **78** | **10** | **73** | **14** | **6** | **16** |
Acting (OWNED+COPY+EITHER+UNSURE): 103.

### Per feature folder (check sites)
| folder | sites | -> token (the test goes into making it) | making place | pure routing / other |
|---|---|---|---|---|
| actorstate | 25 | 12 | 0 | 13 |
| animation | 5 | 0 (1 partly) | 0 | 5 |
| characters | 35 | 8 | 10 | 17 |
| combat | 10 | 3 (+1 HUD) | 0 | 7 |
| core | 2 | 0 | 0 | 2 |
| crime | 1 | 0 | 0 | 1 |
| death | 1 | 0 | 0 | 1 |
| dialogue | 3 | 2 | 0 | 1 |
| game | 2 | 0 | 0 | 2 |
| items | 7 | 0 (3 with IFormBridge) | 0 | 7 |
| magic | 7 | 4 | 0 | 3 |
| mounts | 11 | 6 | 0 | 5 |
| movement | 4 | 2 | 0 | 2 |
| physics | 5 | 0 (phase 6) | 0 | 5 |
| scripts | 1 | 0 | 0 | 1 |
| travel | 2 | 0 | 0 | 2 |
| world | 1 | 0 | 0 | 1 |
| **total** | **122** | **37** | **10** | **75** |
Of the 39 `IsActorCopy(` calls: 21 -> token, 4 making place (ClaimService.cpp:67, CharacterService.cpp:318, :410, and
:254's no-token case), 14 pure routing. A site counted "-> token" does not vanish: its test becomes `Own()` / `Copy()`.

## Not verified
- Only Code/sync callers were read; the engine's own callers of these bridge methods (hooks, Papyrus) were not, so a
  COPY here may still have an owned caller in Code/engine (SetActorWeaponDrawnEx and KillActor are the likely ones).
- The fake engine was not consulted: every class came from a comment or a caller.
- The "making place" split of the IsActorCopy count is by reading, not by tool.
