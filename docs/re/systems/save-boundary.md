# Ordinary saves in a session

[Session R3–R5](../../requirements/features/session.md) and the
[execution rules](../../design/rewrite.md#where-code-runs) apply. The
[reads](../journal/1.7.104/rewrite-save-boundary.tsv) below are from Steam 1.7.104 on 2026-12-12.
Addresses are RVAs. [Solo Journal and load checks](../../design/testing.md#solo-save-routes-on-steam-17104)
on the same runtime cover successful writes and replacement without a party.

## Which calls can move

**Read in the executable.** The claim that callers ignore the result of 35727 has an important exception.

- Journal 52923 tail-jumps to 35727 with device 2 and a null name for New Save at 0x99145B,
  or to 35533 with the selected catalogue entry at 0x9914BA. Both return to the indirect call
  in FxDelegate::Callback (82641, `FF 53 08` at 0x117AC7B, return +0x1AE). The callback ignores AL.
  At 0x6145fe and 0x614620, 35533 calls 35727, tests AL and stops on failure. On the generated-name
  path it calls DeleteSavegame at 0x614637 only on success. SKSE patches that deletion too.
  Reporting a queued save as successful here could delete the old save before its replacement exists.
- Console 22940 passes a stack name, device 2 and computed output flags at 0x3751e4. The return site
  0x3751e9 (22940 + 0xc9) overwrites AL with 1. Main 36564 calls 442673 at 0x659311, after job signals
  at 0x6590b1 and before the 35409 wait at 0x65932f. The hook
  observer jumps to the detour, preserving the return address. The hook resolves
  [ConsoleSaveReturn](../../../Code/engine/RuntimeVersion.h) once at installation and warns once if
  unavailable. Unrecognized callers stay synchronous, including 35533's own calls to 35727.
- Waiting and sleeping can call 35732, which updates the sky and tail-calls 35727 with device 3.
  The native queue is another route. Main 36564 processes it at 0x65890a before the job signals.
  Travel 13363 also calls 35772 at 0x1a693a. An entry to 35727 alone does not identify a serial update.

### Host Journal freeze on 2026-12-17

In `083819-guest-cannot-save` the last action was the host's Journal New Save, during
fixture setup. Main 36555 held Renderer::Lock (0x6565E9) while waiting for Job_UI at
0x6568F3. Job_UI thread 428 returned to 0x117AC7E through the save hook. It was blocked
at 0x665D5A taking that same lock in BufferedScreenshot (36854), called by the save header
writer (35672, 0x61ED0A) inside 35727 (0x622A95). This happens before the choice between
synchronous and asynchronous file output.

Host Journal calls are posted to the same between-frame drain as console saves. New Save
retains its null name. For overwrite the queued value owns the exact file name and file time.
Replay checks the published host lifetime and records and finds the same row in the current
list (35747, manager +0x100). If the row is missing the operation fails. Otherwise 35533
runs in full. Only its synchronous call to 35727 owns the SKSE writer and file receipt.

The queued F5 and device 3/5 requests below run through 35772 from Main or travel.
For the direct device 3 path, 35732 tail-jumps to 35727 after updating the sky. The
travel caller 40445 runs inside 40438 on Main. Party sleep and wait execute 40414/40415
from the [rest driver](rewrite-time.md) between frames. None of those paths goes through
the Journal callback. They keep their native timing.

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
[SaveWrite](../../../Code/plugin/Play/SaveGate.h) refuses a nested or competing save without waiting.

**Return policy.** A native failure or a negative SKSE `WriteRecord` result returns false to the caller.
For a pinned host or transfer record, silence also returns false. An unpinned solo save can legitimately
omit SKCP. A failed or missing callback cannot reuse a previous call's result. Returning false stops
35533's conditional deletion. It cannot undo bytes already written or guarantee atomic replacement.

Device-specific write selection starts later at 0x622b11. Devices 3, 4 and 5 submit to 35791 at
0x622d97. The later 35794 compresses at 0x62a416 and calls the file writer at 0x62a442.
A successful return from 35727 alone cannot prove either a successful SKSE record write or the
[asynchronous ESS reaching disk](save-game.md#the-files-compression-and-when-a-save-reaches-disk-2026-11-16).

### When the VM changes during a save

[CheckHostSave](../../../Code/sync/game/Save.cpp) checks the current publication,
the host's live input, unanswered questions and unfinished script work before 35727.
A manual save, console save or quicksave can ask to
[dismiss an existing guest gift](rewrite-commerce.md#a-guest-gives-valdr-a-potion).
A queued or private check leaves the picker alone. An actual join handles it at its own save point.
The first press reports that the party is not ready. A refusal before entering Skyrim
never starts a new write. At the SKSE callback the same check runs again without
requesting any action from the script system. Freezing Papyrus may have run callbacks
between the checks. Once a check fails, the rest of this write stays marked.

Ordinary pickup input waits in [GameInput](../../../Code/sync/game/GameInput.cpp)
or the guest connection until the host runs its next frame. The save callback
does not pump either queue. The [transport tests](../../../Code/tests/games/play_session_flows.cpp)
post each kind of pickup inside a write and observe one pickup after it. Separate
cases inject a pending sight question, a skill grant or a modal question. Each
interrupts the record when posted during the write. This establishes the boundary
in tests. It does not establish how often a script crosses it in live play.

**Recovery policy for the rewrite.** If the second check fails, keep the complete
party bytes pinned before entering 35727. Set the high bit on the WRLD version
(`0x80000001` for version 1). The native file may already exist. Return false to the
save caller, skip background publication and warn the host to save again, including
after a previous quiet autosave refusal. Keep this warning even with no guests
connected. A host's save can still contain returning characters and rewards they
have yet to receive. A failed record write still reports a write failure. A private join image or solo backup is discarded on failure. Its caller
reports the failed join or backup, without a warning about an ordinary save.

[SaveObservations](../../../Code/sync/join/SaveObservations.h) validates the payload
as usual. A successful load of a flagged record restores the party and warns once.
The next ordinary save starts with the normal version. The flag survives in the
original file. A guest receives its own projection. Unknown versions, duplicate
records and invalid party data remain unusable in co-op. Keeping a readable party
allows a player to continue after an unlucky autosave. The last script change or
reward can disagree with the native world. This does not restore a suspended script
or repair a failed disk write. See [the SKSE tests](../../../Code/tests/unit/join/serialization_tests.cpp)
and [the load cases](../../../Code/tests/games/record_update_flows.cpp).

At [PrepareForLoad](save-game.md) (35779), the load hook withdraws the published host
view. A refusal before that point keeps the previous party. After preparation, the
old view cannot authorize a save, even if Skyrim has yet to report the replacement.

### Choosing a solo catalogue entry

Hosting and visiting both call [PrepareIdentity](../../../Code/sync/join/SaveObservations.h)
before capturing. A nonzero character ID read from a filename may carry the previous plugin
flag. Select the entry 35749 would use on the next save before entering 35727, which can hold
a pointer to a quicksave in the old entry. Preserve both fields for ID zero. If the capture
fails, leave the player on the selected entry. Their next ordinary save would select it too.
On a successful return, restore the recorded identity only from the private stem's zero ID.
A different current character wins.

## Integration contract

- Install `WatchSaveRequests()` once before enabling the intercepts. On role or world changes and
  before each host capture, call `BeginSaves(mode, lifetime)`. Use a fresh lifetime for each replacement,
  including a new session in the same world. Close the previous view before mutations. Once the game
  is safe between frames, use `PublishSaves(game.SavingRecords())` for the host. A missing snapshot
  keeps writes closed. Each [boundary](../../../Code/sync/join/SavePublication.h) admits one publication,
  even when [Game::SavingRecords](../../../Code/sync/game/Save.cpp) reuses its cached bytes.
- `DrainSaves()` follows publication. A deferred console call owns the stack name and output flags. Replay
  uses the same [save gate](../../../Code/plugin/Play/SaveGate.cpp) and checks the host lifetime again.
  A stale replay is dropped silently. A current refusal posts its reason for the serial update. Only
  a refused direct guest load clears the fade. Each role sees the first autosave refusal per lifetime.
  `SaveRefusalCounts(reason)` reports cumulative totals and the autosave subset since plugin load,
  including quiet repeats. An interrupted ordinary save always warns. A cancelled replay
  counts as neither.
- Match Scratch inside its thread-local scope by operation and exact slot name. Pin the transfer's own
  bytes for Take and forward its Load. The SKSE saving callback reads `PinnedRecords()` and the written
  callback calls `RecordWritten(result)` on that stack. Leave the solo fallback for an unpinned save.
  No lobby access from a worker, detour or SKSE callback.
- 55490 queues a fade and 55646 sets Main +0x11. The [previous measurement](save-game.md#back-to-the-main-menu-2026-11-18)
  was about two seconds. Five seconds and one retry are policy choices. Count successful submissions,
  time each from a monotonic clock and skip retries during loading. Report Stalled once and continue
  observing the menu. Publish `GuestExit::Mode()` at Finished so both the list reader and Continue see solo.
  The save row source should read `publication.Read()->mode == SaveMode::Guest` from the same instance.

A host load can also fail inside Skyrim before preparation. The old world is still intact in
this case. [HostFrame](../../../Code/sync/game/PlaySession.cpp) requests the same guarded cleanup
as a denied direct load. [ClearRefusedLoad](../../../Code/adapters/Saves/Exit.cpp) checks that both
the Journal and Fader menus are open. After preparation, a failed load ends shared play instead.

**Still to check live.** Confirm fresh records in manual, overwrite, quick and automatic saves, measure
the cost of per-frame publication, check console attribution with other detours, and verify that 35533
keeps the previous file on a failed or missing party record. Check that a guest sees
a refusal with the Journal open. A HUD line may be covered. A second fade after a delayed first one also
needs a live check.

## Sending an ordinary save during play

On Steam 1.7.104, 35727 calls 35724 at RVA 0x6229be with the generated stem, temporary flag
and device. At 0x622521 the stem goes to the new file. The inline write calls slot 0x68 at
0x622e09. The deferred path transfers that same file into the request at +0x148 at 0x622d71.
109353 dispatches the completion event at 0x159c664 before returning. See the 1.7.104 journal.

Match the output file to the accepted host write and the WRLD bytes pinned for SKSE. The inline
write can finish first, the deferred write last. Neither a successful return nor a matching filename
is sufficient on its own. Check the identities of both files before and after reading. A worker reads
and compresses the ordinary pair. All private transfers and solo writes bypass distribution.

The library retains at most 16 images and 256 MiB of plain world data in RAM. A shared image excludes
the whole SKCP block. Other plugins retain their ordinary records. A guest advertises SHA-256 digests
as 32 binary bytes. Prefer an exact image, then the newest common image as a zstd prefix, then a full
transfer. An exact hit still needs the fresh private WRLD record. Rebuild and verify the complete
projected pair before native load. One retry without a prefix handles missing or damaged data.

On each host load the worker rereads the current pair while Skyrim loads it. An in-place edit
can keep the file identity, size, modification time and party record while changing another
plugin's bytes. [ReadOrdinaryImage](../../../Code/sync/join/Images.cpp) includes those bytes in
the world digest. The main thread compares the party bytes with the record SKSE loaded.
[Storage](../../../Code/plugin/Play/Storage.cpp) discards an older job if the new load is still
waiting for the worker. A missing, late or inconsistent read uses a fresh capture.

The guest's file and the host's later observations can differ. A reused file keeps
[its screen effects](rewrite-scenes.md#a-guest-arriving-during-an-image-modifier) from
native load completion and starts the journal comparison before the first scan.
A host load keeps explicit resets (25014) until the new journal can take input.
An empty quest touched before the initial scan is still a change. This observation
requires a reset event. An unobserved edit that leaves the same empty row as a
quest that never started cannot be distinguished by inspection.
[Projection](../../../Code/sync/game/Save.cpp) compares the host's quest-bound
inventory against the file's party record, or the host's first bag for a solo load
without a party record. Solo play can carry an older party record forward. If a
player container transfer ran during loading, or if a bound list moved afterwards,
write a fresh capture. Re-equipping the saved outfit alone does not force this. A guest
cannot recreate the missing list by changing an item count.

Background transfers use the existing reliable channel, one 32 KiB piece per 125 ms across all
recipients. The next save supersedes any unfinished background image. Joining and loading use the
foreground transfer. A skipped or interrupted background transfer only affects how many bytes the
next foreground transfer needs. Verify the two completion orders and ordinary overwrite in Skyrim
before treating the native file correlation as tested.

### Background work and upload limits

A Steam 1.7.104 host reads the completed pair and prepares the upload on a worker. A guest
hands its complete stream and an immutable candidate prefix to a worker too. The guest checks
the prefix hash, decodes the image, checks its digest and rejects any remaining party section.
Only the game loop can place a result in the library or advertise it. Replacing the world drops
the pending receipt. A second stream cannot queue another decode behind a busy one.

Storage retains the job handles through party exit. Closing a visit does not join the workers.
`Storage::Idle` delays DLL reload until both handles have finished. Destruction of the final
handle can wait for the current read or decode at process shutdown. Neither worker waits for
a frame, a message, or a callback into Skyrim.

The 256 KiB/s limit is shared. Unsent reliable fragments enter ENet 6.1.3's
`outgoingSendReliableCommands` before their first send. The real ENet tunnel test checks the
queue immediately after sending a fragmented packet and before flushing it. Acknowledgement
delay alone does not block another piece. Steam carries those datagrams as unreliable messages,
so both pending byte counts must be zero. The installed Steam DLL exports
`SteamAPI_ISteamNetworkingSockets_GetConnectionRealTimeStatus`. If it is unavailable, the
adapter logs once and disables only background upload. A guest with a busy link retains its
own offset. Other guests continue. The first save can go out without a prefix. Once a base
exists a guest who has yet to advertise any image does not force a full upload to everyone.

Two consecutive **host** saves from `20261212-084343-duo` give a better estimate than two
guest snapshots taken on opposite sides of a load. `transfers.log` shows the join snapshot
`SkyrimCoop75939b5e8dcbac1d` followed 2.9 seconds later by the ordinary save
`scb29a768deefb4ba392d9` in the same world. The newer ESS and SKSE total 2,770,518 bytes.
`ShareWorld` removes private records and expands the save to 7,812,507 bytes for comparison.
These files predate the queued-delete fix. Only the compression and reconstruction of the
bytes were tested here. They do not establish that Skyrim can load either file.

Run the optimized Linux `SaveTransferBench OLD.ess OLD.skse NEW.ess NEW.skse` with and
without `--background`. Each run verifies both decodes. Seven alternating runs gave the
following medians. The RSS column is the highest peak of the whole benchmark process,
including both inputs, both images, the compressed results and verification.

| Mode | Alone | With previous image | Encode with previous | Decode with previous | Peak RSS |
|---|---:|---:|---:|---:|---:|
| Load, zstd 9 | 1,374,044 B | 53,757 B | 37.2 ms | 3.0 ms | 63,844 KiB |
| Background, zstd 3 | 1,550,395 B | 93,101 B | 11.8 ms | 2.7 ms | 63,764 KiB |

Creating each comparison image took about 50 ms on the worker. Reusing the previous
image cut background bytes by 94% for this short interval. The level 3 upload consumes
three 32 KiB chunks. Use level 3 during play and level 9 for a foreground transfer. These captures bound neither
large modded saves nor Windows shutdown latency. The native-save scenario observes a completed
upload and requires an exact reuse without retry or additional world bytes on the next load.
