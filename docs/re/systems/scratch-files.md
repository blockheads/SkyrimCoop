# Guest transfer saves on Steam 1.7.104

Read 2026-12-12 in [IDA](../journal/1.7.104/scratch-files.tsv) and SKSE 2.3.1
(`skse64/Serialization.cpp`). Addresses below are RVAs. See [save-game](save-game.md) for the file header,
load stages and character catalogue.

## Can the host save?

35734 (`0x6231f0`) takes the manager in RCX, tests its byte at +0x130 and checks player state, VATS,
synchronized animation and camera state. A null player still reaches the read at `0x62325f`. Check that the
world, VM and singletons are ready first. At `0x6232c4` it calls 82077, which compares the UI stack size
(+0x120) with the allow-saving count (+0x16c) under the UI lock at `0x11697a3`. The result of 35734 is in AL.
Save_Impl checks 82077 again at `0x622917`.

`Native::Scratch` calls `ENGINE_SIGNATURE(35734, bool(BGSSaveLoadManager*));` directly. A standalone UI check would use `bool(const UI*)` for 82077. One call to 35734 covers both.

## Taking a pair

Run between frames, outside the VM job. In 35727, a supplied name skips 35749 at `0x622985`. The call to
35724 at `0x6229be` sets up the file. The VM freezes at `0x622a28`, the SKSE save hook runs at `0x622aa3`
and device 2 writes inline at `0x622e09`. Check both files even on the success path at `0x622edd`.

109284 adds `.ess` and 109357 can add `.tmp` at `0x159cb67` in a 0x104-byte buffer. On write completion
35773 strips the temporary suffix at `0x6264be`, rotates `.bak` chains at `0x626500`–`0x626594` and renames
the temporary file at `0x6265ae`. SKSE's `SetSaveName` chooses the sibling `.skse`. `HandleSaveGlobalData`
deletes its old file before creating one with a five-dword header starting with `SKSE`. Require a fresh local
stem across all extensions. Keep the complete bytes of both files, including other plugins' data.

35773 can add the new save to the list at `0x626686`. After cleanup, 35746 frees entries and clears the
built flag at `0x6239aa`. If the save changed the host's current pair, 35751 restores the original ID and
modded flag together and updates the display selection at `0x62459f` and `0x6245aa`.

## Requesting a load

35728 takes the basename, device -1, output stats 0 and check-for-mods true for this request. It calls the
utility at vtable +0xb8 at `0x622fcd` and returns 1 unconditionally at `0x622fd4`. Keep the files through
the matching load callbacks. A player-load detour must let the coordinator's own request through. After a
terminal result call `Clear()` between frames. Retry failed removals. On pre-revert refusal also call
`ClearFade()` to force-hide the Fader and Journal menus.

The scratch name encodes no character ID. A guest can keep zero. If the host uses this path to restore
a checkpoint, the coordinator must reselect the checkpoint's ID after successful load with
`SetCurrentCharacter(id)`, which obtains the live game's modded flag from 441528.

## Recovery before Continue

On the first idle main menu, `Scratch::RecoverLoads` asks `PrivateFiles` to check the private receipts.
A receipt records the volume, file index, size and creation and last-write times of both files. Its
exclusive handle stays open throughout the transfer. Recovery never matches on the name alone.
Opening a different file, a reparse point or a file with another hard link cannot authorize deletion.
Live cleanup checks the same recorded stamps. A missing or changed receipt can leave an orphan.

On input, close the separate `.skse` and `.ess.tmp` writers, record both identities and flush the
receipt before publishing `.ess`. [MoveFileExW](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-movefileexw)
runs in that same directory without the replacement flag. Check the identity again before Skyrim
receives the name. On restart the same record covers either side of the rename.

On output, 35773 publishes the file inside Skyrim. Record its final identity and the SKSE file's
as soon as a successful synchronous save returns, before reading either payload. The game can
still quit between its own rename and the receipt reaching disk. Preserve files without proof,
including saves from versions that wrote no receipt. An ordinary player save can have a matching
name, even with the same party data.

Windows `UnitTests "[private-files]"` uses actual files in a disposable directory. It checks the
two sides of publication, a failed receipt, a live owner, an interrupted capture, replacement,
a second hard link and unrelated files. It does not force Skyrim to crash or prove the engine's
rename timing. The latter comes from 35773 above.
