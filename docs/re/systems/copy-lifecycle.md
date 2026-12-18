# What happens to an actor going away, and to its copy

Read in IDA on 1.7.104 unless it says measured (the duo, 2026-11-06). Searched `reference/plugins` and the web: no mod or
write-up covers a speaker losing its process. Closest: SkyrimSoulsRE's `AutoCloseManager` closes a menu whose target is
disabled or marked for deletion. `UpdateInDialogue`'s signature is CommonLib's (`Actor.h`, `DialogueResponse*, bool`).

## Releasing a spawned copy

Both games in `20261212-043407-duo` faulted at `SkyrimSE.exe+0x7964f2` immediately after
a disconnect. The stacks agree from task processing down to the fault. Read in IDA on Steam
1.7.104 on 2026-12-12 and recorded in `rewrite-handlers.tsv`.

1. Virtual actor disable (37267) asks 36978 to enqueue task 80. The task holds a reference.
2. The task handler (36991) later calls the reference disable (19801). At `+0x2f30e3` and
   `+0x2f30eb` it releases the movement controller (37794) and requests a new unloaded one
   (37796 → 38065). The constructor (41691) looks the actor up by form ID. It stores a null
   owner when that lookup fails.
3. Switching to the unloaded set (41702) dereferences that owner unconditionally at the fault.
   A reference keeping the allocation alive cannot guarantee that the form lookup still works.

**Where the lookup goes away.** The actor's SetDelete (37564) calls 19565 and 14636 to set
the deleted flag. The call to 35583 deals with save changes. The form is still registered.
At `+0x690e73` the actor enters the temporary change list (41343). The actor override returns
the result of this call. Check the actual flags for success.

On the next process-list review, 41294 sends a deleted, nonpersistent fileless reference to
36459 at `+0x77b0ea`. This releases the handle, then calls virtual slot `+0x1c0` with
`(0, true)` at `+0x64de0d`. The actor inherits 14666. For a normal registered form it erases
the old ID from `gFormMap` through 14710 at `+0x1e6c6c` before setting its ID to zero.
Task 80 can therefore retain the allocation while 41691's lookup through 14617 fails.

**Do not disable before deleting.** A synchronous 19801 avoided the crash on the two
initial live checks but left the actor registered. The disabled branch of 41294 at
`+0x77ae56` comes first. It takes the actor off the process list and bypasses collection.
In `20261212-045113-duo` the guest left at frame 51. The deleted and disabled player copy
still resolved at frame 484. Direct SetDelete alone passed the next quick leave
(`045724-duo`). It omits the model teardown and the second collection path in the engine's native.

**Use ObjectReference.Delete (56154) on our temporary actors.** This is the native the old
bridge called. The port calls its typed address with the live VM and stack 0. This works without
intercepting VM native registration. It marks deletion through the same 37564 at `+0xa453a2`,
then drops the model via 12358 or task 24 (36943). It sets temporary-reference flags through
14664. Unless persistent it queues a DeleteFunctor at `+0xa45484` for after rendering. Its
56116 resolves the handle again and calls 36459 if the reference still exists and is not persistent.
This handles an already disabled actor without changing the disabled flag. Never enqueue task 80
for deletion. Adopted placed actors stay registered. A quest alias can make a temporary actor
persistent. Both paths skip collection in that case. Check alias ownership on release when the
quest adapter lands and inspect the retirement report for a surviving form.

The Papyrus declaration has no value result. The native returns the scheduling result in AL
(`+0xa45489`, `+0xa454b3`). It returns 1 at `+0xa454ef` after reporting immediate completion to
the VM with the supplied stack ID. A player refusal first logs with that same ID at `+0xa454d6`.
A deferred failure passes the stored ID to the VM in 56116. The old wrapper also used 0.
The adapter checks the deleted flag, independently of the scheduling result.

The disable slot (`+0x448`) on an ordinary reference resolves to 19801 itself. The loose
object in `PlacedItems` has no actor task 80. A model rebuild also uses 19801 synchronously,
then enables the same reference without deleting it. These reads cover the disable we issue.
The fast-leave check also exercises a departure while a new model may still be loading.
It cannot establish the lifetime of every engine job.

## When a deletion stops blocking saves

Steam 1.7.104, static read. A pending [DeleteFunctor](deletion-queue.md) can name a
copy absent from the save. Publish the guard before calling 56154. At `+0xA45484`
it calls QueuePostRenderCall (53955), returning to `+0xA45489`. Only that caller and
the scoped deletion's handle identify the job. Record its address before forwarding
because a worker can receive it as soon as the VM publishes it.

54069 calls TryPop at `+0x9E7EFD`, releases the queue lock, then calls the functor
at `+0x9E7F4C`. Its requeue check at `+0x9E7F71` uses slot 3. For DeleteFunctor that
slot is 53417, which returns false. Both DeleteFunctor (type 5) and
NonLatentDeleteFunctor (type 9, 56284) use 56116. Capture the handle before 56116
passes it by address to 12331 at `+0xA42DD4`. A failed lookup can zero it at
`+0x17EC9A`. After 56116 returns, acknowledge only the same job address and
handle. The VM keeps its reference through that call. This proves
the queued work finished even if the actor became persistent and escaped collection.
Only the frame thread retires the guard. No callback walks or locks the VM queues.

56154 returns the queue's boolean at `+0xA454B6`. A failed submission leaves no
job to wait for. A persistent actor takes the success branch at `+0xA45416`
without submitting anything. If a job was observed, always wait for it even if
the actor subsequently became persistent. A missing callback on an ordinary
successful delete still requires the weak handle to stop naming that actor.
This fallback also covers a queue discarded during load. No timeout bypasses it.

56116 forwards to the VM before acknowledging the job. The lock tracker skips the
forwarding frame so a lock acquired inside Skyrim's original call keeps its native
attribution. The completion callback only compares published values. Close menus
and resume play if the VM is paused. Timing still needs a live check.

The oldest outstanding deletion warns once after five seconds on a settled frame.
Harness status reports `session.pending_deletions` and `session.save_refusals.cleaning_up`.

## A skipped player copy can survive a host load

Measured on Steam 1.7.104 in `20261212-081828-duo`. The host's temporary guest actor
`FF00083F` and its private base `FF00083C` were both absent from the ESS change forms
(`scripts/re/save_diff.py`). After the host reloaded, the actor still had handle
`0010FFFD`, the same private base and in-game flags `FFFF`. It had moved, was still
rendered, and appeared as a local actor beside the new guest copy. Eight seconds later
the old handle was still registered. The change flags went from `70000022` to
`80000001`. The observation does not isolate which flag affected the load.

Read on the same build, recorded in `rewrite-handlers.tsv`. The engine's
`RevertFormsNotInSave` (35566) walks a change map. For a temporary form it found,
`+0x615840` calls ClearForm (35588). Its reference cases at `+0x617E3E` go to
35590, which removes the reference from its cell if present and tails to the garbage
collector. This is no guarantee for every fileless actor in the process lists.

Withdraw the movement, overlap and graph views at preparation. Once a replacement
world is usable, resolve a spawned actor through its original handle and require the
same address, form, base and spawn marker before calling the existing delete path.
Never delete a placed reference. A confirmed reload retires the old identities before
the same frame's NPC scan. Otherwise that scan could report a survivor as a new NPC.
If a replacement is interrupted, detach now and keep weak identities until the first
settled world or main menu. The plugin drains them even after the harness has destroyed
its play session. Retry failed deletes at half-second intervals for up to eight attempts,
without holding up play. File readers retain their storage until completion.

### Which flag controls the save

Steam 1.7.104, IDA reads in `rewrite-handlers.tsv`. In `TESObjectREFR::CheckSaveGame`
(19527, `+0x2E0ADC..+0x2E0AF5`) the high bit of the byte at `+0x18` forces a false
result. Set only `0x0080` just after constructing the spawn. Other in-game flags can
change during reset and deletion. The mask alone is never proof of ownership.
CommonLib names bit 7 `kRefPermanentlyDeleted`. The earlier `FFFF` also set
`kWantsDelete`, `kForcedPersistent`, `kNoFavorAllowed`, `kIsSkyObject` and
`kRefOriginalPersistent` (bits 0, 1, 4, 5 and 6). They are independent of 19527's test.

On a false result from virtual slot `0x0D`, the save writer (35599 at `+0x6187A7`)
and StoreChangesOnUnload (35570 at `+0x6165EC`) remove the entry through 35510. That
can take it out of 35566's walk. A change can be added again later. Keep this flag
separate from `+0x10 & 0x4000`. That bit bypasses change admission (35576) and
unregistration (14627). Using it to suppress saves would risk stale form pointers.

The ordinary player copy's private NPC base can outlive its actor. At destruction
19502 clears the reference. The temporary-base destructor path in 19504 at
`+0x2DDD9B` requires IsLeveled (20229), which an ordinary factory-created player
base does not satisfy. No later collection of that base is established. Leave it
to Skyrim while queued head readers may still use it (see `leveled-copy-base.md`).
These use the temporary `FFxxxxxx` form range. The harness population query reports how
many observed private bases still resolve to the same address. This is a lower bound
across samples. In the [two guarded loads](../../design/testing.md#session-checks-at-final-integration)
on `5ce4e29ec`, each game reported one such base before saving, two after the
first load and three after the second. The original actors' handles were gone.
This run does not establish a bound or whether the bases are collected later.

The two host saves in `20261212-201928-duo/transfer-check` each had 98 created
`REFR` and six `ACHR` change forms. Neither had a created NPC base. In order,
the private base and actor IDs were `FF000834` and `FF000837`, then `FF000837` and
`FF000DD5`. Neither form had its own change record in the corresponding save. The
reuse of the first actor's ID for a base matters when comparing successive worlds.

A search in [decompressed change payloads](../../../scripts/re/save_diff.py) found
the three bytes for the current actor's created RefID twice each in the `ACHR` records
for `00013485`, `00013486` and `FF00083B`. The first actor's pattern was absent in the
second save. The fields have not been decoded. This observation is separate from the
[VM queue](deletion-queue.md) and does not prove a stale reference survives loading.

## How an actor loses its process or its form

```
Disable (19801)
  leaves the process list (RemoveFromLevelList 41291)
  has a package: EndInterruptPackage (37474)
    IsTalkingToPC (39347): EndDialogue (35294), which clears the conversation (35274)
  frees the AIProcess inline: currentProcess (+0xF8) = null

marked deleted, each frame in ProcessLists::UpdateTempChangeList (41294)
  no source file and not persistent (a temporary reference): GarbageCollector::Add
    process and handle go together
  a source file, or persistent (a plugin's reference): MoveToLow + ReleaseProcess (37563)
    the handle stays valid, and NOTHING ends its conversation

UpdateProcessLevel (37501)
  below high, not persistent, its cell not loaded: asks to be freed; UpdateTempChangeList collects it
```

`ReleaseProcess` (37563) and `Disable` write a null to `currentProcess`; a scan for other writers was not read to the end.

- **Measured:** a temporary or a disabled speaker ends its conversation cleanly (guest talking to placed Vilkas, the
  host's `disable`: menu closes, no crash).
- **Measured:** a placed speaker marked deleted with no disable faults: within 30 ms on the guest (its own
  `markfordelete`), and on the host at once too (`placed-speaker-deleted-mid-conversation`, the guest talking):
  `AIProcess::GetLipData` (39373, `mov rdx,[rcx+0x10]`; crash tools print 39372+0x40) from `UpdateInDialogue`
  (37541+0x89) from `MenuTopicManager::Update` (35289+0xA8). The 2026-10-29 crash had this stack, on Lydia's copy
  flagged deleted; guests stopped deleting placed references on 2026-10-30. That her copy was a placed one is inferred.
- **Read:** the engine's own "no process" exit in `UpdateInDialogue` (37541+0x79A) does not help: after `EndDialogue` it
  reads the null process again (37541+0x812). Only the caller could check, and 35289 does not.

Our answer: `HookUpdateInDialogue` skips the update while online and the speaker has no process;
`DialogueBridge::ClearOrphaned` treats that speaker as gone, so `DialogueService` clears it and closes the menu.

Out of a session the hook changes nothing, so solo play should still fault the same way: read, not run. It is the
engine's own path with no code of ours in it, and it needs a script to delete a placed NPC mid-conversation.

## A fighter that goes (read 2026-11-29)

Read in IDA on 1.7.104 unless it says otherwise. An actor disabled or a summon expiring mid-fight leaves the host with
no AI state saying the fight ended (inferred: nothing in these paths sends one, and none comes after the removal).
What the host hears is its 3D or handle going:

```
TESObjectREFR::Disable (19801)   Set3D(null) first (+0xC9), then RemoveFromLevelList (41291, +0x25E):
                                 handle out of allProcesses[level] (ProcessLists +0x90 + 8*level;
                                 41287: 0 high, 1 middle high, 2 middle low, 3 low)
SummonCreatureEffect::Finish     high process (37965 == 0): QueueKill unless dead (vfunc 0x99), then the
  (34991)                        fade out (39456); deleted at the fade's end, no fixed frame
                                 no process or below high: SetDelete (vfunc 0x118), Set3D(null)
                                 (task queue, or vfunc 0x360)
```

Once the NiNode or handle is gone, the host's `RunActorDiscovery` raises `ActorRemovedEvent`,
`RemoveCharacterRequest` reaches `HostCharacters::RemoveCharacter`, and `HostAuthority::ActorRemoved` forgets it in
`HostRecords` and `HostDeath` (`Forget`). `RemoveCharacter` erases the character first, so `StandingPlayerFights`
already skipped it (`OwnerOf` 0), but nothing made `HostDeath` reconsider: until 2026-11-29 the cached combat flag
stayed on and the recovery timer never started, so a downed player waited for good (seen with `unstage` in
`drag_rounds`). Whether the engine ends the actor's combat state on disable was not read.

## A reference's place when it is not loaded

- **Measured:** a persistent reference outdoors out of the loaded cells has no parent cell, only a worldspace and a
  position (Olava `1A699`, Skulvar `1A69C`: `cell` 0, `worldspace` 60 or 107119). `ReadWhereabouts` read that as "no
  whereabouts", and the guest's copy stayed where it stood with no owner (`held-copy-goes-with-owner`, the entry's message).
- **Read (2026-12-11, IDA 1.7.104):** where that comes from. A cell's destructor clears its references (18877, 19410),
  and the functor for each (19468, `0x1402DC620`) gives a persistent reference in an exterior cell that is not itself
  persistent (18903, the cell's flag `0x400`) `SetParentCell(null)` (19818) and leaves it alive; a non-persistent one,
  or any in an interior, gets null and goes to `GarbageCollector::Add`. `GetWorldSpace` (19816) of a reference with no
  parent cell asks `GetSaveParentCell` (19817), which for a persistent one returns its `ExtraPersistentCell`, and
  answers that cell's worldspace. A cell's unload alone (19113, 19230) leaves persistent references in it, still
  parented; when an unloaded exterior cell is destroyed was not read.
- **Measured:** a plugin's non-persistent reference that follows to a cell the guest has not loaded stops existing:
  `TESForm::GetById` finds nothing (guard `D8C56`, sent to cell `9A26`; the host's stayed, with 3D). That it was
  `UpdateProcessLevel` that freed it is inferred from the read above; nothing traced the call. The plugin brings the
  reference back when its cell next loads.
- **Measured:** the host's discovery does drop a moved guard (`Actor discovery: D8C56 removed`, a second after the
  move). The map's guess that it stayed "loaded" on the host was wrong: the host's game decides what is loaded, and
  discovery needed no change.

## A held copy: where the engine loads, frees or enables it (read 2026-11-07)

Read in IDA on 1.7.104, no mod covers it (searched `reference/plugins`: none hides a reference from its own game).
Three kinds of point, and the disabled flag (form flag `0x800`) decides each:

```
loads its 3D
  TESObjectREFR::Load3D (19727, vfunc 0x6A; Actor::Load3D 37177 calls it first)
    first test: deleted (0x20) or disabled (0x800) -> null. Cell attach, Enable and MoveTo all load through it

frees it
  ProcessLists::UpdateTempChangeList (41294), each frame
    disabled: RemoveFromLevelList + ReleaseProcess (37563); the form stays
    else UpdateProcessLevel (37501): not persistent, below high, its cell not loaded -> GarbageCollector::Add
      (also when a fade-out ends on a non-persistent one)
  TESObjectREFR::Enable (19800): an actor enabled in a cell not loaded goes through 37501 too
  a cell's unload: TESDataHandler::UnloadCell 13721 -> TESObjectCELL 19113: TakeReferencesToFree (19235) takes what
    PickReferencesToFree (19230) picks, every reference but a persistent one or one whose file is not an ESM (a
    Skyrim.esm guard is picked); each gets StoreChangesOnUnload, then GarbageCollector::Add, disabled or not

enables it again
  TESObjectREFR::Enable (19800): returns unless disabled; SetDisabled(0), a new AIProcess, Load3D if loaded,
    then its enable children (20270). Callers: Papyrus Enable (EnableFunctor 56110), the main thread's queued
    enables (21919), an actor's reset (37292: in-game flag 8), an ash pile, ClearDestruction, the children loop.
    MoveTo_Impl (56626) disables and enables a non-actor for the move, never an actor
  TESForm::SetDisabled (14646) raw: InitItemImpl and InitLoadGame (a reference made from its file or a save) and
    the enable-parent sync 20271 they run, which sets each child's flag with no Enable
```

So a held copy is kept persistent for the rest of the session, as one more owner of the reference (below, "A held copy
and a quest alias"), our hold ending with the session, and hidden by disabling it: no 3D, and no per-frame free either. What can show it
again is an enable: `HookEnable` (19800) returns for a form id in `HiddenCopies`, and `HookSetDisabled` (14646) keeps its flag set
(it returns true, the flag's state). Our own `SkyrimBridge::SetActorHidden` adds the id before the disable and removes
it before the enable. Out of a session nothing is hidden, so neither hook changes anything.

- **Not established (2026-11-07, the duo):** with `Cast<Actor>` and `Actor::GetExtension` in the `SetDisabled` hook,
  two boots of a fresh worktree's prefix failed to host; with no hooks, the `Enable` hook alone, or `SetDisabled`
  passing straight through, later boots hosted. Those first boots may as well have been the fresh prefix's
  Anniversary box (progress.md, 2026-11-07, PR #34). `SetDisabled` also runs from `InitItemImpl` and `InitLoadGame` on
  forms being loaded, so the hooks read only `formID` (+0x14) and look it up either way.

- **Read:** every caller above (19800, 14646, 20271, 19230, 19235, 19113). **Run:** a console `enable` of the guest's
  hidden Olava stays refused (`held-copy-goes-with-owner`, 19800). **Inferred, not observed:** which of these would
  have enabled a held copy in play (the host's enabled row in a cell answer, an enable parent's first load through
  20271, a guest's own script); no scenario drives 20271, which runs only as a parent is made from its file or a
  save. Refused there, 20271 still gives the actor child a process; 41294 releases it again (disabled). The fake
  models both funnels (`EnableActor`, `EnableParentLoads`), GameTests `[copies]`.
- **Measured before (2026-11-06):** a placed guard's non-persistent reference that followed to a cell the guest had not
  loaded was gone (`GetById` null), and the host's next spawn of it found nothing to take.
- **Measured (2026-11-07):** disabled alone, the guard was gone all the same once the party travelled on (the harness's
  `actor_place` on the guest: none), so the cell's unload frees disabled references too (19113, read after). And a
  spawn that showed it and gave its flag back in one frame, its new cell still loading on the guest, lost it to 37501
  (`gone where its owner is not: dropped`): it stays persistent until the session ends. Persistent, the two passes
  of `leveled-placed-npc-is-hosts` in one session both find it.

## A held copy and a quest alias (read 2026-12-05)

`copy-unloads-with-stored-package` failed 2 of 2 (and once in the timed run of 2026-12-03): the guest's copy that a
quest alias had promoted, held once the party left, was never collected after the alias let it go. Read in IDA 1.7.104,
comments in the database:

```
PromoteReference 15330 (manager, ref, owner)    the owner into ExtraPromotedRef, persistent (19597) if not
DemoteReference 15331 (manager, ref, owner, now)
  owner out of ExtraPromotedRef (ExtraDataList::RemovePromotedOwner 12059: true when none is left, and also when the
  reference has no ExtraPromotedRef at all); the last one:
    kRefOriginalPersistent (19596, form flag 0x40, persistent in its plugin) -> stays
    else two branches, then 19597(ref, 0): persistence cleared, whoever set it
         its cell missing or detached (+0x60 cell +0x44 == 0): StoreChangesOnUnload 35570 (+0x17E), then collected
         kWantsDelete (+0x18 bit 0) and no 3D: collected without the save, its cell attached or not
         collected: out of its cell (19032), GarbageCollector::Add 36459
  returns true only when it cleared persistence
GarbageCollector::Add 36459: StopCombat (vfunc 0xE5), off the process lists, its handle freed, queued; the form
  goes when its last reference count does
```

The held copy was kept with the flag alone (19597, `SetActorPersistent`): the manager counted only the alias, so its
let-go cleared our persistence and unloaded the copy under its hold. Measured on the duo (2026-12-05): after the
demote the copy was out of its cell's attachment, disabled, and still in memory 10 s later (`form` found it), while the
host's own wolf, promoted and demoted the same way, was gone at once; a guest copy with no stored package stayed the
same, so the package pair plays no part. What still held the guest's copy in memory was not read.

So a held copy is kept as one more owner (`IActorIdentity::KeepActor`: 15330 with the reference as its own owner, a
form no quest or script is expected to promote with: inferred, no caller audit) and let go with the session (15331, `now`), the engine then unloading it as
any unowned reference whose cell is detached. The hold counts only when the reference carries
ExtraPromotedRef afterwards (type 0x8C, read in 12059): 15330 refuses some references, and letting go of a hold never
taken would clear another's persistence (12059 answers true with no owners). GameTests "A held copy a quest alias lets go stays kept for the
session" (the fake: owners, and the last let-go's unload); the scenario checks the copy still held and persistent.
Mounts (`MountService::KeepMount`) and players' copies still set the flag alone (not seen to meet an alias).

## What a copy does (`CharacterService::OnRemoveCharacter`)

```
temporary reference          deleted
a game's reference           FollowOwner: kept and hidden on a guest (CopyHeldEvent, GuestCopies), then
                             where the owner's went; kept and disabled, not hidden, when the owner's was
                             disabled or deleted
dropped on an arrival        held, kept and hidden on a guest (DropCopies)
next spawn                   moved where its owner is, then shown, a copy (still kept)
session end                  a hidden one shown, a kept one's own persistence back
```

Hidden is for guests only: the host's own reference that a guest's mount was is the host's to own again.
`OnNotifyDismount` places a horse through `FollowOwner` too, its owner still there, so it is not hidden.

**A rider's copy gets off by its clip alone** (read in IDA, measured on the duo 2026-11-10). On its owner's game
`Actor::Dismount` (37906) builds the dismount package and sets `GETTING_ON_OFF_MOUNT` on rider and mount (37462, with
a deferred kill each). A copy runs neither: it plays its owner's `HorseExit` action, its sit state wants to stand (4),
and its clip's own exit event (`ChairFurnitureExitHandler` 42835) sets sit state 0 through
`AIProcess::SetSitSleepState`, which ends the mount interaction. Getting on ends at `PairedStopHandler` (42868: sit
state 2 to 3) with `MountDismountEndHandler` (42881) clearing the flag. Anything that replaces the copy's graph state
before the exit event (a graph stream sync point) leaves it riding: `ReplayState::CopyOwnBody`.

Tests: GameTests `[copies]` (the three flows at the end of `copy_flows.cpp`) and "A quest deletes a placed NPC a guest
talks to" (`dialogue_races.cpp`); UnitTests `SpeakerUpdate::Skipped`; the two scenarios named above and
`leveled-placed-npc-is-hosts`. The fake cannot fault: the dialogue hook itself is proven only by the scenario.

## An NPC copy's face is its own game's (2026-12-17)

`DecideBuild` asks an NPC's copy for its appearance only when `ChooseNpc` has a base pick or a name: that is all
`Choose` can change. It used to compare the whole face, and a copy whose face differed waited at that step for
good, so its owner's package and condition never arrived (`golden-claw-party-tag`, `elder-scroll-vision-reaches-party`).

Why the same base held different face values on the two games (fox `829B3`: the host read every slider as `FLT_MAX`,
the guest a player's sliders): every base without a face of its own points `faceMorphs` (`TESNPC` +0x258) at one
shared block, `TESNPC_DefaultFaceMorphs` (369711, 0x5C bytes: 19 sliders at `FLT_MAX`, 4 presets).
`TESNPC::InitializeData` (24659) sets it, so a new copy's base points there too, and our `SetAppearance` wrote a
player's sliders through it: into every such base on that game. `TESNPC::SaveGame` (24777) saves morphs only for
a base whose block is its own, so a player's copy also saved no face. A copy's base now gets its own block.
