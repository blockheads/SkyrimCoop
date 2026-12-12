# Ordinary saves in a session

[Session R3–R5](../../requirements/features/session.md) and the
[execution rules](../../design/rewrite.md#where-code-runs) apply. The
[reads](../journal/1.7.104/rewrite-save-boundary.tsv) below are from Steam 1.7.104 on 2026-12-12.
Addresses are RVAs. No new live measurements.

## Which calls can move

**Read in the executable.** The claim that callers ignore the result of 35727 has an important exception.

- Journal 52923 calls 35727 with device 2 for a new save and calls 35533 for an overwrite.
  At 0x6145fe and 0x614620, 35533 calls 35727, tests AL and stops on failure. On the generated-name
  path it calls DeleteSavegame at 0x614637 only on success. SKSE patches that deletion too.
  Reporting a queued save as successful here could delete the old save before its replacement exists.
- Console 22940 passes a stack name, device 2 and computed output flags at 0x3751e4. The return site
  0x3751e9 (22940 + 0xc9) overwrites AL with 1. Main 36564 calls 442673 at 0x659311, after job signals
  at 0x6590b1 and before the 35409 wait at 0x65932f. Defer only this caller on the host. The hook
  observer jumps to the detour, preserving the return address. An unrecognized caller stays synchronous.
- Waiting and sleeping can call 35732, which updates the sky and tail-calls 35727 with device 3.
  The native queue is another route. Main 36564 processes it at 0x65890a before the job signals.
  Travel 13363 also calls 35772 at 0x1a693a. An entry to 35727 alone does not identify a serial update.

## Queued requests

**Read.** 35769 takes the manager in RCX and the event in EDX. It puts high-bit requests on the
manager's queue at +0x3b8. 35772 dispatches the following events. A delayed request goes to a temporary
queue at 0x625d31 and back to the manager at 0x626322 without calling 35769 again.

| Event | Native action |
|---|---|
| `0xF0000040` | RequestAutosave (55491). Update sky, then 35727 device 3 at 0x6262b5 |
| `0xF0000080` | RequestSave (55493). Device 5 at 0x6262b5 |
| `0xF0000800` | Wait two passes, call device 5 at 0x626189, post UI message and reset delay |
| `0xF0000200` | F5 (52251). Show the HUD line, wait two passes, call device 4 at 0x626218, post UI message and reset delay |
| `0xD0000400` | Quickload (52251). Bypasses 35728 |
| `0xD0000100` | Main Menu Continue. 52117 calls 52898 at 0x959106. 52898 queues this event at 0x99029c |

The [intercepts](../../../Code/hooks/Intercepts/SaveRequests.cpp) can refuse these requests before
queueing. They check every actual save again. Leave the list scan, open-file and completion events alone.
Moving the final device 3/4/5 call would separate it from the caller's sky, queue and UI work.

## VM and SKSE reentry

**Read in the executable and matching SKSE 2.3.1 source.** 35727 freezes the VM at 0x622a28.
54015 calls 53956 to set the byte at VM +0x690 and can run 53926 at 0x9e1a3b while draining.
The global saving flag is set later at 0x622a89. Keep the frozen guard in
[Frames.cpp](../../../Code/hooks/Intercepts/Frames.cpp). A save can reenter the VM before that flag
is available. Never run the lobby or take another game snapshot in this call.

SKSE's `Hooks_SaveLoad.cpp` patches 0x622aa3 inside 35727. It sets the name, sends the save message
and calls 35599. Global data 1001 goes through 35638 (0x61b8fa), 54017 and 54041.
`Hooks_Papyrus.cpp` patches 0x9e4af0 in 54041. Its handler calls `Serialization::HandleSaveGlobalData`,
which directly invokes the registered writers. A successful path therefore reads the co-save records
on the saving stack. SKSE uses a single current file. The per-call record pin covers that stack.
A second co-op write cannot enter the stream while the first is running.

Device-specific write selection starts later at 0x622b11. Devices 3, 4 and 5 submit to 35791 at
0x622d97. The later 35794 compresses at 0x62a416 and calls the file writer at 0x62a442.
A successful return from 35727 alone cannot prove either a successful SKSE record write or the
[asynchronous ESS reaching disk](save-game.md#the-files-compression-and-when-a-save-reaches-disk-2026-11-16).

## Integration contract

- Keep one [SavePublication](../../../Code/sync/join/SavePublication.h) with the plugin's storage.
  The serial owner calls `Begin(mode, lifetime)` on role and world changes and before each host capture.
  Use a fresh lifetime on every replacement, including a new session with the same world number.
  Begin closes the previous snapshot. A late `Publish(boundary, bytes)` cannot overwrite a newer one.
- Invalidate before mutations that could make the view stale. At the end of the between-frame work
  publish the host's current records before draining console saves and returning to 36564.
  The serial connection belongs beside [Game::CaptureSave](../../../Code/sync/game/Save.cpp), where
  the private `Host::Snapshot` is accessible. Check the host is playing, the world is active, inventory
  is accounted for and native changes are settled. Skip publication if the native game is busy or the
  VM frozen. Use `host.Snapshot({World(), HostOutput(m_live->session).NewAction()})` and publish
  `WriteRecords(records)` only for a `ValidSave`. Calling `Game::Save()` would start another transfer.
  Never fall back to records from the last load on the host.
- Install `SetSaveRequestCallbacks` once. `permission` pins one `Read()` and calls
  [DecideSaveRequest](../../../Code/sync/join/rules/SaveRequests.cpp) with the optional replay lifetime.
  Map Manual to Save and the remaining call and action values by name using explicit switches.
  Return the pinned lifetime and records. The other callbacks post owned values with that lifetime.
  Drain once between frames. Use `RunDeferredSave` for the console. Drop Cancelled silently, and
  report Refused or Failed only to the same host. For current refusals run `ExplainRefusal` serially,
  remember the first guest autosave notice per session and call `Native::ClearRefusedLoad` for clearFade.
- Match Scratch only inside the thread-local transfer scope, by operation and exact borrowed slot name.
  Return Write with that transfer's own bytes for Take and Forward for Load. The SKSE saving callback
  reads `Hooks::SavingRecords()`. Keep the solo path for an unpinned call. In the written callback
  count only the transfer's own pin toward `s_written`. The transfer no longer needs to swap the
  ordinary snapshot. No lobby access from a worker, detour or SKSE callback.
- 55490 queues a fade and 55646 sets Main +0x11. The [previous measurement](save-game.md#back-to-the-main-menu-2026-11-18)
  was about two seconds. Five seconds and one retry are policy choices. Count successful submissions,
  time each from a monotonic clock and skip retries during loading. Report Stalled once and continue
  observing the menu. Publish `GuestExit::Mode()` at Finished so both the list reader and Continue see solo.
  The save row source should read `publication.Read()->mode == SaveMode::Guest` from the same instance.

**Still to check live.** Confirm fresh records in manual, overwrite, quick and automatic saves, measure
the cost of per-frame publication, check console attribution with other detours and check that a guest sees
a refusal with the Journal open. A HUD line may be covered. A second fade after a delayed first one also
needs a live check.
