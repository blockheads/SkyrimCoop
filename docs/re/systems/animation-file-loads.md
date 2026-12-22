# Animation file loads

How an actor's clip files get loaded, and why the lock a queued load names must outlive the load. Read in
IDA on 1.7.104, 2026-11-17, for the guest's freeze in the 2026-11-16 playtest.

## The queue

`AnimationFileManagerSingleton` (the pointer at 401579) loads clip files for whoever asks:

| Step | ID | What |
|---|---|---|
| Queue a load | 63969 / 63968 | Allocates an entry (0x68): `+0x38` the set's kind, `+0x48`/`+0x50` the callback and its argument, `+0x58` **the requester's lock**, `+0x60` live. Pushes `{priority, entry}` on the pending heap (64045) under the manager's lock (`+0x0C`). Returns the entry: the requester's handle. |
| The queue | | `+0x68` pending (a BSTArray kept as a max-heap by priority, size `+0x78`), `+0x80` the load under way, `+0x88` the finished loads (size `+0x98`). Typed in `engine/AnimationFileManager.h`. |
| Its job | 63980 | `Job_Animation_files`' update, every frame in the job list. It ends in 63997. |
| Callbacks | 63997 | First pass: **takes every finished live entry's `+0x58` lock** (`BSSpinLock::Lock`), with no manager lock held. Then the manager's lock, each live entry's callback, then it unlocks the locks of the entries **still live**, and drops the finished list. |
| Cancel | 63971 → 63986 | Under the manager's lock: drops the load under way, takes the entry off the pending heap (64014), or clears a finished entry's live byte so 63997 skips it. It compares pointers only, so a stale handle is harmless. |

Callers (`coop_LoadEventClips` 43621 and its variants 43622, 43624) pass their own lock. The engine's own owners
cancel before that lock goes:

- `MovementControllerNPC`'s destructor (41692) takes its selector's lock, cancels its load (`+0x1A8`), then frees itself.
- `AIProcess`'s action load (`AnimationSets +0x60`) is cancelled by 39258 when an actor leaves high or middle-high
  (`Actor::MoveToMiddleHigh`). The instant interaction's (`+0x80`) is cancelled by 39798 (`MoveToLow`, `MoveToMiddleLow`).
- Duo, 2026-11-17: an engine load (kind 2) and our action load (kind 3, kept at `+0x60`) queued under a copy's process
  lock were both gone the moment the copy was deleted.

## The freeze it explains

If a load is still queued when its lock's memory is freed, 63997 later takes a lock in freed memory. Freed memory
that still reads `{0, 0}` is taken, written and left. Memory that was reused reads as held by another thread, so
63997 spins forever. The frame waits for that job (`Main::Update` 36555 waits on job event 2), and the game freezes
with no crash.

The guest's freeze of 2026-11-16 (Josh's game, `logs/tp_client.log` of `SkyrimCoop-player-2026-11-17-1910-2fe.zip`):

1. The host's temporary NPCs were removed, and the guest deleted their copies at 21:38:56.002.
2. The next frame never ended. The watchdog's stacks: the main thread in 36555's `WaitForJobTask(0, 2)`, and one job
   thread in `BSSpinLock::Lock` called from 63997 (`0x140be9853`, an entry's lock).

Before the fix, the copies' movement idle sets (`ActionClips`, kind 47, which have no process slot) were loaded with
the copy's `MiddleProcess::animationLock` (`+0x1E8`). The handle was thrown away, so nothing cancelled the load when
the copy was deleted.

## What we do

A cancel does not make the lock safe to free (Codex's review of PR #71). 63997's first pass may already have read the
entry's lock pointer, or taken the lock, before the cancel clears `+0x60`. It still takes the lock, then skips the
unlock because the entry is no longer live. Freeing the lock after the cancel is a use after free; keeping it leaves it
held forever. The engine's own cancels share this window. We stay out of it by never cancelling.

An equip by console line cancelled one this way (63971, from `player.equipitem`) while a job ran the load, and the game
hung. Console lines now run between frames ([console.md](console.md#lines-run-between-frames)). An equip in an item menu
goes through the actor's process and was never exposed (`inventory-changes.md`, "Queued equips").

`HeldClipLoads` (`sync/animation/HeldClipLoads.h`) holds a copy's movement sets:

- **Its own lock**, which outlives the copy.
- **Each queued load's callback reference.** The queue keeps only the pointer (63968 writes it to `+0x40` without
  taking a reference), so it is released at the holder's next request, not inside the engine's call.
- **No cancel.** A newer load leaves the older one queued, and only the newest load's set is kept (each load is
  numbered).
- **A gone copy's holder** is freed at a later request, once none of its loads is queued. Its last load's callback ran
  under its lock, and the sweep takes that lock after 63997's unlock, so the job no longer points at it.

`GameTests`: "A copy deleted while its movement idle's clips load leaves no load on its lock" (the fake's loads check
their lock, `FakeLoadLock`). `UnitTests`: `[held-clip-loads]`.

Duo: `copy_deleted_while_clips_load`. The harness's `clip_loads` holds the guest's 63980, so the copy's turn load
stays queued while the copy is deleted. It then lists each queued load with the actor whose process lock it holds.
Whether a freed lock hangs depends on reuse, so the scenario checks that no live load names a gone actor's lock.

### The freeze itself, with the heap quarantine (duo, 2026-11-17)

The quarantine (`SKYRIMCOOP_HEAP_QUARANTINE`, verb `heap_quarantine` before `duo_start`) fills freed blocks with
`0xDB`, so a lock in freed memory always reads as held. The same steps (`hold_clip_loads`,
`copy_goes_while_turn_loads`, release the hold):

- **Before the fix:** the guest froze. The watchdog's stacks are the playtest's: the main thread at `+0x6568f8`, a job
  thread in `BSSpinLock::Lock` (`+0x1b4e0a`) from 63997 (`+0xbe9858`).
- **With the first fix** (a cancel before release): three copies deleted with their turn load queued, no stall; the
  queued load named no actor's lock. That build still had the cancel race above, which the duo's hold cannot reach
  (the job is stopped while the copy goes); the no-cancel version is checked by the GameTests flow (a second copy's
  request while the gone one's load is queued) and a threaded probe of 63997's order under ASan.
- **With the no-cancel fix,** quarantine on: the scenario passes, and two copies deleted while each had a turn load
  queued (two loads left, neither cancelled) were released with no stall; the guest's main loop ran on.

## A request under a graph's lock (2026-11-22)

Read in IDA on 1.7.104; the deadlock measured on the duo (`guest-ivarstead-jail-mouse`, the hang watchdog's stacks).

```text
63997 (Job_Animation_files, 63980)        takes every finished load's caller lock (+0x58: a process's animationLock)
                                          then the manager's lock (+0xC), and runs every callback holding both
  a callback: Actor::OnItemEquipped 37373 -> 37974 -> SetGraphVariableInt 32886 -> 32932: the graph manager's lock

63358 BSAnimationGraphManager::Update     holds the graph manager's lock (+0xA0) through the graph's update
  our HookUpdate -> GraphStreams::Replay -> ActionClips::Request
    the process's animationLock, then 43621 -> 63968: the manager's lock (+0xC)
```

Both of our orders cross 63997's: the graph lock before the animation lock, and before the manager's. The two jobs
run at once (measured: `RunOneActorAnimationUpdateJob` 41453 threads beside 63980's). The engine's own callers of
43621 are 39625 (the action's), 39291 (an instant interaction's) and 41694 (a movement idle's) (read). Whether any
of them can run under 63358 is not established: their callers were not walked up to a graph update, so the engine
may hold the same inversion.

- **Measured:** thread 436 in 63358 for copy `A8C9C` waited in `ActionClips::Request` for the animation lock;
  thread 440 in 63997 held it and waited in 32932 for the graph lock, owner 436 (`waits for spin lock 0x27add630:
  owner thread 436`). Our equipment reconcile had equipped the copy just before (the equip's clip load is the
  callback). Four more animation threads waited in 63968 for the manager's lock.
- **The fix** (`sync/animation/DeferredClips.h`): the stream's request is queued for the frame's start
  (`MainLoopTasks`), where no job runs; the replay already waits on the load's flag, which now exists before the
  load does. A request whose actor is no longer a copy at the drain (released as the session ended) is dropped:
  the action's load would cancel that actor's own (39258). Tests: GameTests "A copy deleted while its movement idle's clips load leaves no load on its lock" (the
  fake counts requests made inside a graph update: `ClipRequestsUnderGraphLock`).
- The lock-order checker sees none of this: it tracks `BSReadWriteLock`, and these are `BSSpinLock`s.


## An owner's held sets and its graph manager's death (2026-11-27)

Read in IDA on 1.7.104. An owner's game keeps each actor's loaded clip sets (43621, 43622, 43624) by its
`BSAnimationGraphManager`'s address (`ActorClipSets`), which the next sync point names to the copies. The address is
only as good as the manager's life:

```text
last BSTSmartPointer release (refcount +0x8 hits 0)
  -> vtable 232742 slot 0: 63411 scalar deleting dtor
       63355 BSAnimationGraphManager's complete destructor
       SizedDelete(this, 0xB8): the block can hold the next manager
32881 IAnimationGraphManagerHolder::LoadAnimationGraphs, 32882: a stack manager for LoadGraphStates, then 63355
```

Every manager's death passes 63355, so its hook forgets the address's entry (`GraphStreamHooks`). Before, the table
only grew and was wiped past 4096 entries: a new actor at a freed manager's block inherited the old one's sets, and the
wipe dropped every live one's. Found by reading, not seen in a run. `GameTests`: "A new NPC at a gone one's graph
manager's address holds none of its clip sets" (the fake's managers reuse freed addresses); `UnitTests`: `[clip-sets]`.

## An instant set's callback replaced while its load is queued (2026-11-28)

Read in IDA on 1.7.104; the crash recreated on the duo. The guest crashed in the file job calling a load's callback
(63997+0xC1 `call [rax+0x08]`, `RDX` 4: an instant-set load) on 2026-11-17, 2026-11-27 and on the duo.

```text
63998 the load's entry: +0x40 the callback, copied, no reference taken; its release (0x140BEBC80) leaves it too
39731 the slot's assign: +1 on the new callback, -1 on the old, deleted at 0 (vtable 0)
      so the slot (middle +0x230) is the callback's only owner while its load is queued
63997 later: calls +0x40's Loaded, then reads nothing of it
```

The engine never replaces that slot while its load can call back: 39291 loads an instant interaction's clips only
when the slot is empty, its callback (`InstantInteractionCallback::Loaded` 39689) leaves the slot and `+0x80` set, and
39798 cancels the load (`+0x80`, 63971) before it releases the slot. The action set's slot is the same, and our
request cancels its load first (39258).

`ActionClips::Request`'s instant set (a copy replaying its owner's `...Enter`/`...Start` idle) assigned a new callback
over the old one with no cancel, so a copy asking for a second idle's clips while the first's were still queued
freed the callback the first load names. The guest's log of 2026-11-27: copy `1348C` asked for `IdleWoodPickUpEnter`
(07:18:38.7, the entry's allocation) and `IdleWoodPutDownEnter` (07:18:52.0); the first load reported 2.5 s later.
On the duo (2026-11-28) the hold on 63980 made it certain: Riverwood's copies asked for many instant sets while the
loads were held, and the guest crashed at 63997 the moment they were released.

A second path frees it with one request: 39798 (an interaction's end, which copies reach too: `SetSitSleepState`,
`StopInteractingQuick`, the process moves) releases a kept set (`+0x88`, size `+0x98`) **instead of** cancelling the
queued load (`+0x80`), then releases the slot. The engine never has both, since 39291 loads only after 39798 released
the last set; our requests kept the last idle's set while the next one's load was queued. Measured on the duo with
the first half of the fix only: copies `1348A` and `1348C` (Hod and Faendal at the mill and woodpile) each had one
instant load queued whose callback their slot no longer held.

**The fix:** one instant load at a time per copy, as 39291 does, and the last interaction's set released before a new
load is queued, as 39798 releases it before 39291 can load again (so 39798 then cancels the load). A request while ours is under way (the slot holds our
`ClipsLoaded` and `+0x80` is set, which its `Loaded` clears) waits in that callback (`NextClipLoad`, under the
process's animationLock, which 63997 holds around the call); the newest one is made between frames after the load
reports, and one it replaced is dropped (its flag set). A slot holding the engine's own callback with a load set is
refused, as 39291 refuses. No cancel, so no lock is left held (above).

Tests: GameTests "A copy's second instant idle while its first's clips load leaves the first's callback live" and "A
copy's interaction ending while its next idle's clips load leaves no load on a freed callback" (the fake's instant slot
frees its callback on reassign and at `EndInstantInteraction`, 39798's rule; a load reaching a freed one counts
`ClipCallbacksFreed`);
UnitTests `[next-clip-load]`; GameTests "A copy's second instant idle while its first's clips load leaves the first's
callback live" and the interaction's end beside it (animation_replay_flows.cpp).

## Reusing an orphaned pending file request (2026-12-17)

Read in IDA on 1.7.104; observed on the duo (`guest-guard-arrest-fine`, runs `105813` and `115114`).
When a refreshed sync point replaces an unplayed point that already queued a clip load for the same
slot and event (`1A67B` `NPC_TurnToWalkLeft180`, `37057` `NPC_TurnToWalkLeft90`, `3706A` `NPC_TurnLeft90`),
dropping the old ticket caused `ClipQueue` to discard the completed load and start an identical second read.

`43621` fetches the actor's graph manager, resolves the event to its file list (`+0x7DA203`), and passes that
list plus slot, priority, callback and lock to `63968` → `63969`. Neither graph stream cursor nor timestamp
enters the request. Binding is separate: `40055` (`+0x72A309`) swaps the completed clip handles into
`MiddleProcess +0x1B8` (stride `0x20` per slot), which Skyrim can later replace.

**The fix** (`Code/sync/animation/ClipQueue.cpp`): when the active request's ticket has expired and the
waiting ticket names the exact same `ActorKey` (registration, model and graph) and `ClipSet` (slot and event),
`ClipQueue::Slot::Finish` hands the in-flight reader to the waiting ticket without cancelling or starting a
second read. The bind still checks `CanBind`, and no completed result is cached or transferred across a
replacement graph.

Tests: GameTests "A newer point on the same graph can use its pending clip reader" and "A matching clip name
cannot transfer a reader across replacement graphs" (`clip_lifetime_flows.cpp`).

## One new load per update (2026-12-20)

Read in the 1.7.104 executable, not journaled yet (IDA was closed). `63980` holds the manager's lock (`+0x0C`) and:

1. moves the load under way (`+0x80`) to the finished list if its files are ready (RVA `0xBE9B10`),
2. moves every pending load whose files are ready to the finished list (`0xBEA760`),
3. if nothing is under way, pops one pending load (`0xBEBA00`) and opens its files (`0xBE9E90`),
4. runs the finished callbacks (`63997`).

So a crowd's different clip sets take at least one update each, and those sharing files finish together. An action
(`39625`) and a movement idle (`41694`) queue at priority 1 or 2, an instant interaction (`39291`) at 5.

`dialogue-mouse-picks-fine`, run `043319`: 24 arriving copies each needed one set. They finished one to three per
frame with frames 45 ms apart. Nine were shown after their second, up to 911 ms of it spent waiting for files.

**What we do:** a hidden copy that has asked for a fresh point does not queue the old point's action clips
(`AwaitsFreshPoint`). A turn or a walk is over by then, so its files only lengthen the line. An interaction's idle is
still queued at once, because the fresh point usually needs the same files and takes over that reader.

### Catching up after a long hold (measured 2026-12-21)

`copy_deleted_while_clips_load`'s town round holds the guest's 63980 for 45 s in Riverwood, then releases it. Each
copy's graph then replays its backlog, stopping at each set it needs, and those sets go through the line one new load
an update. Local diagnostic `clips-evidence` (run `20261221-004043`, the end comparison polled every 0.3 s after the
release): Alvor's and Faendal's poses agreed by +0.3 s, Sigrid's prop came back at +4.8 s and Hod sat at +5.1 s. From
+5.4 s to +25 s no difference lasted. The failing end comparisons of `231017` and `231217` had run 0.2 s after the
release, while copies were still catching up. The round now waits up to 15 s for the copies to agree, and fails if
one never does.

## An event without files gets no request (2026-12-20)

Read in the 1.7.104 executable, not journaled yet. `43621` passes the event's file list to `63968`, which returns null at
once when the list is empty (its size at `+0x18`, RVA `0xBE746F`). The callback never runs. For such an action `39625`
drops its callback and performs at once (`0x70357D`).

The owner's stream records the load before that answer, so its sync point can name an event without files. A copy took
the missing request for a refused one, dropped the point and asked for another, which named the same event.
`dialogue-mouse-picks-fine`, run `065819` with a probe: `19E02`'s action was `IdleBarCounterWipe`. All four points were
dropped, and it got its pose 5.4 s after it was shown, when its action changed.

**The fix:** `QueueClips` answers zero for "no files", and the ticket counts as bound. Refused stays empty.
Test: GameTests "An action without animation files does not hold a copy's pose" (`clip_lifetime_flows.cpp`).

## A walk to furniture that crosses a cell lost the idle's files (2026-12-18)

**Read** (IDA, 1.7.104). An NPC that walks to furniture loads the enter idle's files when it sets off, not when it
arrives: the sit procedure (29148) ends the last interaction (39798), then loads the next set (43622, slot 4).
39798 releases whatever instant set the process keeps. `MoveTo_Impl` (56626) of an actor always runs
`StopInteractingQuick(actor, 1)` (38697), which always reaches 39798. `ActorCopies::Place` uses `MoveTo` when the owner's
actor is in another cell.

**Measured** (duo, `save-load-gate`, the copy `1348B`; the owner played no clip without its file):

```
16:38.059  the copy binds IdleChairCHILDFrontEnter, 7 files (slot 4)
16:39.713  our MoveTo -> 38697 -> 39798: released, and the owner's load is already played
16:46.737  IdleChairCHILDFrontEnter: Chair_CHILD_FrontEnterVar has no file, time 0.0133, over
16:46.753  the next clip; the first one's file arrives now
```

Alvor's forge showed the same skip on three runs: the copy already in `BlacksmithForgeHammer` while its owner played
`BlacksmithForgePull`. That his set was lost this way is inferred; he did not go to the forge in the five probe runs.

**The fix:** `HolderOf` (`sync/animation/rules/Replay.h`) says who keeps a copy's set. An action's (slot 3) stays with the
process. An instant set (4) is ours, like a movement idle's (47): kept until the next set of its slot or the copy's end.
So no engine path that ends an interaction can take it.

Tests: GameTests "A copy that walks into another cell still has its furniture idle's files there"; UnitTests
"Only an action's clips stay with the process: its interaction's end would release an instant set".
