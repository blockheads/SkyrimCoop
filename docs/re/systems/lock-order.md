# Lock order: what the checker's reports mean

`BSCore/LockOrder.cpp` hooks the engine's `BSReadWriteLock` calls (68233/68234, unlock 68239/68240) and reports two
threads taking the same two locks in opposite orders, the first time it sees it. A report is history, not a wait.
`[ours]` means our DLL is below an engine frame on that stack; pass-through hooks are excluded with
`LockOrder::IgnoreFrames` (main loop, VM update, `HookUpdateAI`, `HookCheckForNewPackage`, `HookApplyMovement`'s
engine path, `HookSendEvent`, the alias name hooks around 24011 and 24012, the 3D job's ends `HookEndLoad3D` and
`HookFinishLoad3D` since 2026-11-23: 13023 is on the Havok world pattern below, which read as ours once it was hooked;
`HookUpdateCombatGroup` on 44703 since 2026-12-05 (below), `LiveMenuHooks`' `UpdatePlayer` on 36581 too: a guest whose grid shifted by itself detaches cells under it, 19130 >
`DetachHavok` 19717 > 12355 > 77803, the list-first side of that pattern, seen in `guest-leash`). Its list once held 8 of the 10 hooks and dropped the
rest silently, so the engine's own orders read as ours and failed `party-buys-house-host`: the alias walk 39213 > 37172 > 12721 >
11737 (`[ours]`: its frames were pass-through) against `ClearRefAlias` > 12047 > 12719. Now 32, a critical log past that, and
a harness unit counting the calls.

Each hook's code is measured, not written (2026-11-22): `IgnoreFrames(&Hook)` takes the range from the hook's own unwind
entry (`RtlLookupFunctionEntry`, `RUNTIME_FUNCTION` Begin to End). The written sizes had drifted both ways in the
2026-11-16 build: `HookUpdateAI` was 0x5F against 0x50 (its call returns at +0x59, so its frame read as ours), and four
were long enough to cover the next function's start (`RunTasksInStretch`, `UpdateInStretch`, `HookScriptCalled`,
`JudgedIsTrue`), hiding our own frames there. A hook with destructors keeps its cleanup funclets in later entries; they run
only while an exception unwinds, never on a lock stack. A hook with no entry starting at it (a leaf, or one inlined
into another's entry) is a critical log and `lock_order.unmeasured_hooks`, which fails every lock audit. A report tagged
`[ours]` names the frame that tagged it (`ours from backtrace #NN`): a hook missing from the list shows there, which
measuring cannot catch (`HookNativeCalled`, 2026-11-20).

## A lock freed and used again (2026-11-23)

Pairs are kept by the two locks' addresses. An extra data list is freed and allocated again all the time, so a pair seen
on a dead list read as the pair of the new list at its address: `alias-item-guest-drops` and `party-item-moves-host`
reported the boot's quest alias fill (`TESQuest` 25083 under `coc`, a created reference's list copied into a container's)
against a drop much later (a new reference's list), both the engine's copies of extra data, which lock source then
destination (`ExtraDataList__MoveExtrasFrom` 11591 `0x14015A2F0`, `ExtraDataList__CopyExtrasFrom` 11590 `0x14015A0B0`, read in IDA).
Each lock now has a generation in the pair's key (`LockOrderHistory::Key`), bumped after `ExtraDataList__Destroy`
(11572, which the thunk 11584 and the deleting destructor 418612 call): a list at a reused address starts with no pairs.
Generations are kept by the lock's own address (`LockGenerations`), so destroying one list never moves another live
lock's (review of PR #118: a shared slot had erased a live lock's history).
Other objects holding locks are not tracked (none seen this way). UnitTests `[locks]`.

What that left (measured the same day, the report now naming each side's stretches): a quest's own reference (never
freed) picked up and later dropped copies its list into the inventory's and back, both in our update but on different
worker threads (436 and 440). Our update is one job a frame, finished before the next starts (above), so two of its
orders never overlap: `KeptApartByFrame` now keeps our update against our update apart too, and `StretchOverlap` checks
the claim each run (a second thread entering our update while one is inside turns `stretches_overlapped` true, and
nothing is kept apart for the rest of the run). `alias-item-guest-drops` and `party-item-moves-host` pass.

## Orders the frame keeps apart

A report needs two threads, not two threads at once. `BSReadWriteLock` spins with no timeout, so a real overlap of an inversion would hang for good; whether one
can happen is a question about the frame (read in IDA 1.7.104, 2026-11-07):

1. `HookMainLoop` (36564's entry) drains `MainLoopTasks` on the main thread: `GuestWorldState`'s quest updates run here.
2. Only then does `Main::Update` release the frame's job lists (`SetJobTaskEvent`, 69514; `BSThreadStagesManager`). `VM update` (`Job_VM_update` 39074) is entry 25 of the job
   table, and `World::Update` runs inside it, on a job thread (`HookVMUpdate`).
3. The render step (36555) waits, in job mode 1 (`JobListManager +108`, IDA's misnamed `coop_menuMode`), on event 2 from `Job_UI`, entry 33: after `Ragdoll signal/sync` 26,
   `JobListEnd` 30 and `Quests/Scenes update sync` 32. So the update has finished before the next frame's step 1.

So a main loop task and our update do not overlap. Measured with a temporary counter at step 1, through respawns, cell changes, a mount, a house purchase and rejoins: our
update was running 0 times in 32,700 frames (16,500 host, 16,200 guest). Not read: what the other job modes do. A save's freeze runs `ProcessRegisteredUpdates` too, and
`HookVMUpdate` skips our update while `isFrozen`. An inversion between our update and a job in the same stretch of the table has no such protection.

### How the checker tells them apart

Each thread carries the stretch of the frame it is in (`LockOrder::FrameStretch`): main loop tasks while `HookMainLoop` drains
`MainLoopTasks` (`RunTasksInStretch`), our update while `HookVMUpdate` runs `World::Update` (`UpdateInStretch`), elsewhere otherwise.
Every observed order (an edge, per pair of locks) keeps the set of stretches it was ever taken in, not only the first stack's.
An inversion is "kept apart by the frame" (`LockOrderAttribution::KeptApartByFrame`, UnitTests `[locks]`) only when this side's stretch is
one of the two and the reverse order was seen in the other one alone; elsewhere on either side, or the reverse also seen elsewhere, is a risk.

- The report is still logged, with `kept apart by the frame:` before the kind. The harness logs it and does not fail on it.
- It is reported apart from the risk: the same call sites met later from elsewhere make their own report, which fails as before.
- The live overlap check is unchanged: a kept-apart pair that ever overlaps is reported live and fails.
- The frame's claim is checked every run, not trusted: step 3 is read for job mode 1 only, and its "the update has finished" leans on
  the sync entries' names (inferred) and the measured count. Each stretch counts its threads inside it (`StretchOverlap`); if main loop
  tasks start while our update runs, or the other way round, a critical log says so, `lock_order.stretches_overlapped` turns true, and
  nothing is kept apart for the rest of the run. The harness then fails a kept-apart report as `[ours]`.
- An edge's history is OR'ed, also while it is being published, so a sighting from elsewhere at that moment is not lost.
- The helpers are out of line so what they run stays ours, apart from the pass-through `HookMainLoop` and `HookVMUpdate`.

The case that needed it (bugs.md, 2026-11-07, `guest-rides-host-horse` after a respawn in the same boot), read in IDA 1.7.104:

- Main loop tasks: `GuestEngine::ClearFills` > `BGSRefAlias::ClearRefAlias` 24012 > `TESObjectREFR::RemoveAliasInstance` 19653 >
  `ExtraDataList::RemoveAliasInstance` 12047, which writes the reference's extra-data list lock (list +0x18), then 12719 the alias array's (+0x28).
- Our update: `DeathService::OnRespawnArrival` > `PlayerCharacter::Revive` > `Actor::CastPermanentMagic` 38753 > 12720 (the alias visit, the
  array's read lock) > `CastAliasSpellVisitor` 38846 > `PermanentMagicFunctor` 34464 > `MagicCaster::FindTargets` > 38786 > `Actor::IsGhost`
  37275, a read of the same list lock (actor +0x88). Read in IDA: 12047, 19653, 12719, 12720, 34464, 37275 and the call from 24012;
  the rest of each chain is the duo's symbolized stacks.

On the duo (2026-11-07, `death-spectate-guest` then `guest-rides-host-horse`, one boot, both passed), the guest showed the add side of the
same pair: `GuestEngine::ApplyFills` > `TESQuest::ForceRefIntoAlias` 25052 > `BGSRefAlias::InitializeRefAlias` 24011 > `TESObjectREFR::AddAliasInstance`
19652 (read) > `ExtraDataList::AddAliasInstance` 12046 (list, write) > `ExtraAliasInstanceArray::AddSorted` 12718 (array, write), from
`RunTasksInStretch`, against the respawn's 12720 > 37275: reported `kept apart by the frame`. The respawn's own report, earlier in the
run, stayed a risk: that reverse order was also taken by the duo's start `coc` on the main thread outside the tasks (the reviewed
`lock_order_known-1.7.104.txt` entry for it).

## Reports read

The 2026-11-04 playtest's reports (12 on the host, read in IDA 1.7.104) are all the engine's own orders, none live:

- Havok world (`bhkWorld` 77851) against a reference's extra-data list: trigger events reach the VM inside the world's
  write lock; `Job_IO`'s motion-type change takes them the other way.
- Path arbiter (90873) against the combat manager job's lock.
- A reference's extra-data list against its alias array: `CastPermanentMagic`'s alias walk (38846) against
  `ExtraDataList::AddAliasInstance` (12046). Our respawn calls it, as the engine does from `Load3D` and `Set3D`.
- Quest and alias locks during the wipe's load.

2026-11-16, `party-buys-house-guest` on the host (read in IDA 1.7.104, each named that day):
`ExtraAliasInstanceArray::FindAliasPackageThatCanRun` 12721 (array lock, read) > `TESPackage::CanRunFor` 29619 (once per
day, `kOncePerDay` 0x400, then schedule and conditions) > `ExtraDataList::HasRunOncePack` (11737, `0x140165460`, the list
lock for read, looking for the package in `ExtraRunOncePacks`, type 0x1B) against `ClearRefAlias` > 12047 (list, write) > 12719 (array, write). The engine's own
pair again, under an AI job and the guest's alias clears. It read `[ours]` only because `HookUpdateAI`'s frame (+0x59)
lay past its written 0x50-byte size; measured since 2026-11-22 (above).

2026-11-22, with measured hook sizes (agent/hook-sizes), one boot each of `party-buys-house-guest`, `party-buys-house-host`,
`host-dies-guest-still-fought` and `host-guard-arrest-jail` (now `guest-guard-arrest-jail`):

- The alias/list pair above now reads engine-only on the host (`party-buys-house-guest` passed).
- The Havok world against a reference's extra-data list, at fast travel's cell load, in all four. Read in IDA 1.7.104
  and named that day: 12000 `ExtraDataList::SetActionRef` (`ExtraAction`, type 0x0D), 11837
  `ExtraDataList::SetMultiBoundRef` (type 0x60), 77803 `bhkWorldObject::SetProperty`, each under the lock the report
  names, and where 13676 takes the cell's world lock (+0x1b5bfa). The frames between are the duo's symbolized stacks.
  - World first: `bhkWorld::Step` 77851 holds the world's write lock (taken at +0x104ad57) while its callbacks reach the
    list lock: 26053 > 26036 > 12000, or 61410 > 25850 > 11968 > 12329. In the third pattern the world lock is
    `TESObjectCELL` 13676's (+0x1b5bfa, cell vfunc 0x140, +0x430), held through 77921 > 77851 > 61410 > 25849 > 11837.
  - List first: `ExtraDataList::RemoveExtraData` 12355 > 11576 > 19932 > 77803 on the main thread, or `Job_IO`'s
    reference 3D (13023 > 13355 > 19742 > 11979 > 19535 > 77883 > 19538) > `bhkRigidBody::SetMotionType` 78077.
  - Only pass-through hooks on the stacks, so they warn and fail nothing. Not added to the reviewed list: that would
    also hide a later `[ours]` report at the same sites. The `Job_IO` side runs beside the frame, so nothing keeps it
    apart: none was live.
- On the guest (`party-buys-house-host`), two reviewed load pairs read `[ours]`, rightly: `GuestEngine::ApplyFills` >
  `QuestEvents::HookForceRef`, and `CharacterService::OnCharacterSpawn` > `HookMoveTo` > 56626 > `HookForceState`, each
  against fast travel's alias fills (25083 > 24011). The new `ours from` line named those two frames.
- Not seen in these runs: the pair "After the host dies" named (12720 > 37275 against 12047 > 12719), and
  `host-guard-arrest-jail` (now `guest-guard-arrest-jail`)'s guest pair of 2026-11-05 (`+0x10587a6 > +0x16a695` against `+0x17014d > +0x1058a00`, the
  same Havok/list family, which frame made it ours unread).

2026-12-02 and 2026-12-03, `guest-murder-party-alarm` on the host, `[ours]` (`+0x8185a5 > +0x11d4493` against
`+0x11d394e`/`+0x11d4685 > +0x818c83`): the 2026-11-04 path arbiter / combat group pair again. The frames are the
symbolized stacks a later run of the same pattern logged (2026-12-03, `agent/resurrect-follower-frozen`); read in IDA
1.7.104: 44703, 41623, 90868, 37766, 44706 and the lock sites; 44760, 90875, 92192, 93169 named from the stack only.
That the 2026-12-02 murder-flow reports (no stacks logged) took the same path is inferred from their lock sites:

```
combat manager job (Job_Combat_manager 39044 -> CombatManager__UpdateGroups 46869)
  HookUpdateCombatGroup (ours) -> CombatGroup__Update 44703     group lock +0x160, write (+0x8185a5)
    44760 -> Actor__PathingStateHasPath 41623 -> 90868   an actor's path state, arbiter lock, read (+0x11d4493)
an AI job (Actor::UpdateMovement 37350)
  HookApplyMovement (ours) -> Actor::ApplyMovement 37356 -> MovementControllerAI 91877
    MovementPathManagerArbiter::UpdatePath 90873                arbiter lock, write (+0x11d4685; SetGoal 90853 +0x11d394e)
      90875 -> 92192 -> 93169 -> Character__SeesTarget 37766 (its group's targets first)
        CombatGroup__HasTarget 44706                            group lock, read (+0x818c83)
```

The engine's own orders, both under its jobs; our frames are only the two hooks passing the call through.
`HookApplyMovement` was already listed, so the movement side's report read engine-only; `HookUpdateCombatGroup` was
not, so the combat side's read `[ours]` and failed the flow. Listed now; what the hook does itself after the update
(the members' target hash, under the group's read lock) moved out of line (`RaiseTargetChanges`) so it stays ours.
Not seen in 22 runs of the flow on 2026-12-05, 3 of them with the hook listed.

### Arrival and travel on 1.7.104

Call `CenterOnCell` only with AI jobs quiescent. A main-thread write to `TESQuest` or
`ExtraDataList` followed by `ExtraAliasInstanceArray` conflicts with AI reading the alias
array before either outer lock. The two-sided stacks of run `20261212-035537-duo` tie
all six post-ENet reports to that order during the harness's earlier boot call. Keep other
calls that take the same order outside the AI jobs too.

### Pass-through hooks after the handler rewrite (2026-12-17)

`LockOrder::IgnoreFrames` only covers the unwind entry of `Hook` itself. Taking the address of
`Detour<Id>::Real` (passing `&Real` or `Real` to a callback) forces the compiler to emit an
out-of-line `Detour<Id>::Real` inside `SkyrimCoop.dll` and puts both `Detour<Id>::Real` and the
callback frame on the stack above the ignored `Hook`. During the rewrite, five ignored hooks
(`Travel.cpp` `ProcessQueuedTravel` 40438, `References.cpp` `FinishAliases` 12728, `Scripts.cpp`
`SendEvent` 104800 and `CheckItem` 29924, `Spatial.cpp` `List` 29889) passed `Real` to callbacks,
turning Skyrim's own Havok/extra-data and alias/quest lock orders into `[ours]`.

All five now call `Real` directly from `Hook` on pass-through paths, using stack-owned POD scope
slots on `Hook`'s stack (keeping the existing intrusive `thread_local` pointers with zero heap
allocation), or returning `std::nullopt` from `CheckItem`'s callback so `&Real` is only invoked
when our callback actually rewrites the condition (where the callback frame intentionally keeps the
stack `[ours]`). `test_coop_harness.py` (`LockOrderPassThroughTests`) enforces this invariant.

Lock audit — none of our locks can be held when `Real` runs in any of the five changed hooks or the
four newly-listed pass-through hooks:
- `Travel.cpp` `ProcessQueuedTravel` (40438): `BeforeTravel` reads atomic `ActionInput`/`travel`,
  takes `TravelGate::m_mutex` (a leaf lock) inside `Before()` and releases it before returning, and
  constructs `TravelClock` (writing only `thread_local`). `AfterTravel` runs after `Real` returns.
- `References.cpp` `FinishAliases` (12728): `BeginAliases` only links a stack `Frame` onto
  `thread_local s_walks` (no lock). `EndAliases` takes `BSWriteLockGuard(list->lock)` only after
  `Real` returns, in its own unignored frame.
- `Scripts.cpp` `SendEvent` (104800): `BeforeEvent` reads atomic `Active()`, takes
  `ScriptCallbacks::m_lock` (a leaf lock) inside `Event()` and releases it before returning, and
  links a stack `ActiveEvent` onto `thread_local s_active`. `AfterEvent` runs after `Real` returns.
- `Spatial.cpp` `List` (29889): `BeginList` checks atomic `Active()` and links a stack `Walk` onto
  `thread_local s_walk` (no lock). `EndList` runs after `Real` returns.
- `Scripts.cpp` `CheckItem` (29924): on every `std::nullopt` pass-through return, `CasterCondition`,
  `Dispatch::Condition`, and `Dispatch::Evaluate` check only `thread_local`s, atomic snapshots, and
  `ActorCopies::Key` (whose lock is released before return). No lock is held when `Hook` calls `Real`.
- `Loading.cpp` `RunLoad` (442580, `LoadGame_HookTarget_Enter`): `started` posts a `LoadEvent`
  (releasing its queue lock before returning) and starts an async file read; `finished` runs after
  `Real`. No lock is held across `Real`. Missing from the list made native load orders
  (`+0x17fa69 > +0x1047ff2` and `+0x15d694 > +0x167d55`) read as `[ours]`.
- `Quests.cpp` `QuestStep<25049>` (`TESQuest::ClearAllAliases`, `0x1403d44b0`, read in IDA 1.7.104:
  locks quest `+0xD0` for write and calls `BGSRefAlias::ClearRefAlias` -> 12719): `Refused(apQuest)`
  reads only atomics and `thread_local` (`Journal::Replaying()`); no lock is taken or held. Missing
  from the list made `[+0x3d44f2 > +0x187881 vs +0x1884d1 > +0x3d85c7]` read as `[ours]` alongside
  `FinishAliases`.
- `Quests.cpp` `Force<25052>` (`TESQuest::ForceRefIntoAlias`, `0x1403d4fa0`, read in IDA 1.7.104: locks the
  quest's alias lock for write at `+0x3d5006`, then `BGSRefAlias::InitializeRefAlias` 24011 reaches
  `ExtraAliasInstanceArray::AddSorted` 12718, the array's write lock at `+0x18772f`): `Refused(apQuest)` reads only
  atomics and `thread_local`; `Changed` runs after `Real` returns. Papyrus `ReferenceAlias.ForceRefTo` 55288 jumps
  straight into it from its native call 55307. Missing from the list made `[+0x3d5006 > +0x18772f vs +0x1884d1 >
  +0x3d85c7]` (against a load's `FinishAliases`) read as `[ours]`, about four a run (suite-one,
  `20261218-061219-shout-disintegrates-lying-host`). `Force<25054>` (locations) has the same shape and is not
  listed until a report shows it.
- `References.cpp` `Moved` (56626): runs `Real` first with no code of ours before it, and notifies
  `s_refs.moved` only after `Real` returns.
- `References.cpp` `Created` (13723) and `Followers.cpp` `Resolve` (29846), 2026-12-21: each runs `Real` first and
  notifies only after it returns. Missing from the list made Skyrim's own pair read as `[ours]` in `npc-copies`
  (`20261221-044515`): the low AI update holds the process lists for read (41296, `+0x77b820`) and evaluates a
  package target's condition, which reads a quest's lock (25066, `+0x3d85c7`) under `Resolve`; a quest start's IO job
  holds that quest for write (25083) and creates a reference that moves an actor to high (37621), which asks the process
  lists for write (41291, `+0x77a97b`) under `Created`.
- `Physics.cpp` `Drive<58291>` and `Drive<58292>` (`hkbRagdollDriver::driveToPose`, 2026-12-21): `Real` first,
  `driven` after it returns. Missing from the list made `[+0x104ad57 > +0x16a695 vs +0x175992 > +0x1048265]` read as
  `[ours]` (`native-mounts` `20261221-054614`, and twice on 12-20): the Havok step's driveToPose sets a ragdoll body's
  motion type (60908), whose activation listener sets its multibound (11837), against a load's `Set3D` (19729 -> 78270
  -> 77806). The list's slots went from 32 to 40.
- `Combat.cpp` `UpdateGroup` (44703): `Fighting::Held` releases its `BSReadLockGuard(apGroup->lock)`
  before returning; no lock is held when `Real` runs (restoring the `HookUpdateCombatGroup` entry
  documented above).
- `Combat.cpp` `UpdateCombat` (38565, 2026-12-18): for this game's own NPC `Fighting::Update` reads two published views
  and returns; no lock and no engine call before `Real`. For a copy it runs the search update (37273) itself and never
  reaches `Real`, so that frame stays ours. Missing from the list made the path arbiter / combat group pair above
  (`[+0x11d394e > +0x818c83 vs +0x8185a5 > +0x11d4493]`) read as `[ours]` in `host-dies-guest-still-fought`
  (`20261218-085403`), where two innkeepers fight. The stack, named from the build's PDB and IDA 1.7.104:

```
CombatUpdateJob (0x1408544E0)
  UpdateCombat (ours) -> Actor::UpdateCombat 38565 -> CombatController__UpdateBehaviorLow -> CombatBehaviorThread::Update
    CombatPath 49944 -> Actor::SetMovementPath -> ActorMover::SetGoal
      MovementPathManagerArbiter::SetGoal 90853                   arbiter lock, write (+0x11d394e)
        92193 -> 0x141244E70 -> Character__SeesTarget 37766 -> CombatGroup__HasTarget 44706   group lock, read (+0x818c83)
```

  The other side is `CombatManager__UpdateGroups` > 44703 > 41623 > 90868, as above; `UpdateGroup` was already listed.

### Main loop tasks and `bhkWorld::Step` (2026-12-17)

`WorldObjects::BetweenFrames` > `WorldRefs::Apply` > `SetFlags` (`Code/adapters/World/Edits.cpp`) calls
`TESObjectREFR::Disable` (19801, `0x1402f2d80`) in `kMainLoopTasks`. `Disable` removes the reference's 3D
(`ExtraDataList::RemoveExtraData` 12355 takes the extra-data list write lock at `+0x17fa69`, then
`bhkWorldObject::SetProperty` 77803 takes the Havok world write lock at `+0x1047ff2`). The reverse order
comes from `bhkWorld::Step` (77851, `0x14104ac30`, taking the Havok world write lock at `+0x104ad57`, then
its callbacks locking `ExtraDataList` at `+0x170bad` `ExtraDataList::SetActionRef` 12000 or `+0x17e87d`),
reported in `party-uses-door` and `guest-respawns-beside-host-at-wall`.

Proof in IDA 1.7.104 that `bhkWorld::Step` (77851) never runs beside `kMainLoopTasks`:

1. **Every caller of `bhkWorld::Step` (77851, `bhkWorld`/`bhkWorldM` vfunc 50 `+0x190`)**:
   - `UpdateExteriorWorldJob` (18870, `0x1402b79a0`): only queued by `TES::RunCellAnimationsAndPhysics`
     (13291, `0x1401a1500`) on `gJobList_TES_CellAnimations` and joined synchronously by `JobList::Finish`
     (`0x1401a1700`) before `RunCellAnimationsAndPhysics` returns.
   - `TESObjectCELL` 18889 (`0x1402b9750`): only called directly by `TES::RunCellAnimationsAndPhysics`
     (`0x1401a15e4`, interior cell) or via `Pre_UpdateManagedNodesJob` (`0x1402b7ba0`) /
     `UpdateManagedNodesJob` (`0x1402b79e0`, queued only by `GridCellArray` 15963 `0x140227750`, whose sole
     caller is `TES::RunCellAnimationsAndPhysics` at `0x1401a16d5`), both on `gJobList_TES_CellAnimations`
     and joined by `JobList::Finish`.
   - `TES::RunCellAnimationsAndPhysics` (13291): only called by `Job_Cell_animations` (39067, `0x1406e54d0`),
     `PlayerCharacter::ProcessQueuedTravel` (40438, main thread inside `Main::Update`), and `PlayerCharacter`
     40744 (`0x14075ed50`, main thread inside `ProcessQueuedTravel` and `BGSSaveLoadManager::LoadGlobalData`).
   - `bhkWorld` 77921 (`0x14104f260`): only called by `TESObjectCELL` 13676 (`0x1401b5930`), whose only
     callers are `TES` 13381 (`0x1401a7980`, called only by `BGSSaveLoadGame__FinishLoadGlobalData` and its
     neighbor on the main thread) and `BSTEventSink_PositionPlayerEvent_::Handle` (`0x1401aa380`, main thread).
   - `bhkWorld` 77936 (`0x141050440`): zero code xrefs.
2. **Frame boundary (`MainLoop::Hook` and `Main::Update` 36564, `0x140658870`)**:
   - `MainLoop::Hook` drains `s_betweenFrames()` inside `kMainLoopTasks` on the main thread before calling
     `Main::Update` (36564).
   - Inside `Main::Update`, when unpaused (`!gIsInMenuMode1 && !*(main + 22)`), `JobListManager::StartFrameJobs`
     (35408, `0x14060eaf0`, called at `0x140658b0f`) sets mode `+108 = 1` and signals wake event `+88`.
   - `JobListManager::ServingThreadProc` (35423, `0x14060f1e0`) wakes on `+88`, resets done event `+96`, runs
     and joins every one of the 7 frame job lists registered in `qword_143220A78` by `SetupJobLists` (35402,
     `0x14060d740`)—including `"Main render scene"` (`0x1420B4ED0`), which contains `Job_Cell_animations`
     (39067, entry 10)—calling `JobList::Begin`, `WaitForSingleObjectEx(list->event, INFINITE)`, and
     `JobList::Finish` on each list, and signals done event `+96` (`0x14060f377`) only after all 7 lists finish.
   - `Main::Update` waits on `WaitForJobTask(0, 1)` (`0x140659135`, signaled by `Job_JobListEnd` 39046 at the
     end of list 0 `"Main update cells"`, proving the serving thread has already reset `+96`), and then
     unconditionally calls `JobListManager::WaitFrameJobs` (35409, `0x14060eb80`, at `0x14065932f`) to wait on
     `+96` and clear mode `+108 = 0` before returning to the next frame's `MainLoop::Hook`.
   - When paused, `StartFrameJobs` is not called. In loading mode (`JobListManager::SetLoadingMode` 35407,
     `0x14060e9c0`, mode 2), `ServingThreadProc` runs `JobListManager::RunLoadingLoop` (39039, `0x1406e4c20`),
     which updates UI, renderer, music, and input polling only and never runs `Job_Cell_animations` or
     `bhkWorld::Step`.

`Frames.cpp` wraps `bhkWorld::Step` (`HavokStep : Detour<77851>`, pass-through with `IgnoreFrames`, holding no
lock of ours across `Real`) in `LockOrder::FrameStretch(kHavokStep)`. `KeptApartByFrame` keeps only
`kMainLoopTasks <-> kHavokStep` apart (not `kOurUpdate <-> kHavokStep`, not `kHavokStep <-> kHavokStep`, and
not `kElsewhere`), and `StretchOverlap` checks on every entry that `kMainLoopTasks` never runs on two threads
or beside another thread's `kHavokStep` (tripping `stretches_overlapped` and failing the run if it ever does;
a synchronous `CenterOnCell` called from `BetweenFrames` on the main thread itself—boot `coc QASmoke` or
character creation room—runs `bhkWorld::Step` on the same thread while `t_mainLoopDepth == 1`, which cannot
deadlock with itself and is distinguished from another thread whose `t_mainLoopDepth == 0`).



### History or a wait: the frame's three steps (2026-12-18)

Read in IDA 1.7.104. `Main::Update` (36564) runs a frame in three steps. Most reports pair a main-thread order with
a job's, and these steps decide whether the two can meet:

1. **Before the jobs:**
   - our main loop hook's tasks, at 36564's entry: `BetweenFrames`, the harness's boot `coc`, `MainLoopTasks`;
   - then the frame's events, at 0x14065890a (`ProcessEvents_Internal`), where a save load runs (442580 > 35600).
2. **Jobs released:** `JobListManager::StartFrameJobs` (35408, called at 0x140658b0f) sets job mode 1 and wakes
   the job threads, and only when the game is unpaused. From here, AI updates, `Job_Post_process`, the cell
   animations and `bhkWorld::Step` run on job threads. The main thread meanwhile runs, among other things,
   `Console::RunQueuedCommands` at 0x140659311.
3. **Jobs joined:** `JobListManager::WaitFrameJobs` (35409, called at 0x14065932f) waits on the jobs' event with no
   timeout before the frame ends.

A main-thread side from step 1 against a job side cannot overlap. Such a report is history, not a wait. The
checker's overlap counts confirm it ("N asks, 0 contended, 0 live"), and a real overlap is reported "live".

Only a main-thread side from step 2 can meet a job. Of those, the console is the one the harness drives, which is
why a cell change from the console runs paused (`EngineCalls::RunConsoleCommand`).

Example: `guest-joins-elsewhere`, 2026-12-18, the guest. Seven reports came from one actor's list lock against its
alias array lock:
- the AI side: 12721 (array, read) > 29619 > 11737 / 12329 (list, read), under the low-process AI update and under
  `Job_Post_process` > 56101 > 56626 > `Actor::WarpTo` 37313;
- the main side, all from step 1: the save load's `ExtraDataList::LoadGame` > 12727, and the boot `coc`'s alias
  fill 25083 > 24011 > 12046 > 12718.

Every pattern counted 3 to 62 asks, with 0 contended and 0 live.

The `[ours]` tag on one of them came from `MoveJob` (56101) passing `&Real` to `Dispatch::Move`. `MoveJob` now
follows `CheckItem`: its callback returns `std::nullopt` on a pass-through, and `Hook` calls `Real` itself. It is
listed in `IgnoreFrames` and in `LockOrderPassThroughTests`. The player's own scripted move still calls `Real`
from the callback, so a report reached that way stays `[ours]`.

### Set3D on a queued task against the Havok step's triggers (2026-12-19)

`copies_follow_owners_graphs_in_town` 20261219-173018, the host. The engine's own order, symbolized with the DLL that ran:

```
thread 444 (Job_Post_process, step 2):
  Job_Post_process 0x1406e610f > ProcessTasks 0x14065a3e1 > BSTaskPool::ProcessTaskQueue 0x140667460
  > Dispatch::Hook on 36991 (Pairs.cpp, Real(apTask) for a task other than a kill)
  > BSTaskPool_HandleTask 0x14066a77b > TESObjectREFR::Set3D 0x1402eaed9
  > ExtraDataList::RemoveExtraData: the reference's list, write (0x17fa69)
  > bhkWorldObject::SetProperty: the Havok world, write (0x1047ff2)
thread 432 (UpdateExteriorWorldJob, step 2):
  UpdateExteriorWorldJob 0x1402b79be > HavokStep (ignored) > bhkWorld::Step: the world, write (0x104ad57)
  > bhkTrapListener step 0x140407b76 > TriggerEntry 0x140406ab8 > TESObjectREFR::HasKeywordHelper
  > ExtraDataList::GetExtraData: the list, read (0x17e87d) or write (0x170bad)
```

Counts: the host 1 ask, the guest 1780, all 0 contended and 0 live. The guest reported it untagged. The host's report
read `[ours]` only through `Dispatch::Hook`, which forwards every task but a kill. It is in `IgnoreFrames` since then,
following `MoveJob` (e5f063af6). A kill still runs our dispatch callback, which calls `Real` from its own frame, so a
report reached that way stays `[ours]` (`lock_order_attribution_tests`). The status's `pass_through_hooks` counts
the measured ranges against `kMaxPassThrough` (32).

### The form table walk (2026-12-18)

`NameImageReferences` (adapters/Inventory/Drops.cpp) holds `gFormMapLock` (400517) for read while it walks `gFormMap`.
Under it, it only reads each entry's form type: no engine call, no other lock. Our `s_lock` is taken after the release.
`LookupFormByID` (14617) takes the same lock for read on every `GetById`, so the walk adds no order. It runs between
frames from `Game::ClearCopies` (after a world replacement) and from `Game::OpenHost`.


### The cell under a flyer (2026-12-18)

`PlaceKey` (adapters/Actors/Movement.cpp) names a body in a sky cell by the grid under it through
`FindCellAt` (13641), which holds `g_worldCellMapLock` (564236) for read over one hash lookup: no engine call,
no other lock under it. Its callers run on the main thread between frames, holding no engine lock. The engine
takes the same lock for read on the main thread too (`ExteriorCellLoader::QueueCellLoad`, `TESObjectREFR` 19844,
`LoadCell` 20460 through 13641), so this adds no order. A cell added to a map (20507 to 20509) takes it for write.
