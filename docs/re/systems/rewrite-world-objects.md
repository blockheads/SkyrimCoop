# World objects on Steam 1.7.104

Read-only [journal](../journal/1.7.104/rewrite-world-objects.tsv), 2026-12-12, IDA instance `a6fr`.
These are static observations. See also [activation](activation.md) and [lockpicking](lockpicking.md).

## Where a press originates

* `ActivateHandler::ProcessButton` (42420, `1407B2660`) sets the pending byte at +18h at `1407B269C`,
  tests it at `1407B282F`, calls 40548 at `1407B2835` (`E8 46 ED F9 FF`) and clears the pending bytes
  at `1407B283A`. This was the only code reference to 40548.
* `PlayerCharacter::ActivatePickRef` (40548, `140751580`) reads the crosshair target handle at
  `140751597..14075159E` and resolves it at `1407515FE`. It also has a mounted fallback. At
  `140751670..14075168A` it prepares the count, default-processing byte zero, null object, zero flag,
  player as source and reference as target. `14075168D` (`40548+10Dh`, `E8 1E FB B9 FF`) calls
  `TESObjectREFR::ActivateRef` (19796, `1402F11B0`). The return address is `140751692`.
* Papyrus `ObjectReference.Activate` calls 19796 at `140A4472A`. The incoming references also include
  `ObjectReference.SetOpen` at `140A4940D` and `140A4943A`. Scripts can supply the very same player.
  Only the verified E8 in 40548 is patched. A different opcode or destination leaves the site alone.
  Player control checks apply there. Recursive uses, direct script calls and host replay remain native
  even when the host player is dead. Ordinary change observations still carry the resulting state.
* In `LockpickingMenu::Unlock` (51968, `14094F0C0`), `14094F0C9` reads the target (406271).
  The first-pick count can cause an early 19512 at `14094F139` **before** the unlock at `14094F168`
  (20226). The later player activation at `14094F266..14094F280` is another direct call of 19796.
  A key can similarly cause a second native call in 17922. The host checks the character, lock, level
  and object kind. It trusts the friend's game for key possession and lockpick success.

## A loaded model

In `TESObjectREFR::InitNonNPCAnimation` (19757, `1402EF180`), `1402EF235..1402EF251` tests the saved
open bit (800000h) against the default outside a save load. Both branches set `r8b = 1` at `1402EF254`
and call `SetOpenState` (14287) at `1402EF25A`. Return `1402EF25F` is 19757 + DFh. This caller poses
an existing door or lid on every 3D load. Omit its change notification while keeping the actual call
and the [end-key correction](form-state.md#a-snapped-door-2026-12-06-ida-17104) in 14297. Other
callers including script and reset paths still report their changes.

## What comes from the transferred save

The host keeps the last placed edit per form. A saved mask covering **every** edited field allows
the row to expire at the oldest save still in transfer, including a new batch. Each guest skips
covered rows through its own file's action number. The check runs at save capture, outside steady
frame work. A failed capture admits nobody and a later file includes those changes. Activation
tokens, created identities, clips with a current pose, door poses and game-only damage still need
session state. This bounds the file-backed part by work since the oldest transfer, with no fixed
limit on distinct runtime-only objects or on time between captures.

An interior's ownership and saved access flags are checked at initial attachment and on
`TESCellFullyLoadedEvent`. An attached load door requests its lock even if the near door has
no edits. 20223 can read it from the far door and the owner's unlock can also open a shop
([crime](crime.md), 12981 and 19015). Requests use the already authenticated refresh operation.
They cause neither a press nor a host history entry. Recheck an owned shop after reloading its
cell and a two-sided lock with only the outside visible.

## Live checks still needed

* Pull a lever as a guest while the host player is dead. Have a script name the player and activate two
  links, including two uses of one reference in a frame. Verify the final state and one physical press.
* A guest's host-side activator is its actor copy. Verify [stack attribution](rewrite-scripts.md)
  for `akActionRef == Game.GetPlayer()` after a wait. Check duplicate guest OnActivate delivery
  for predicted uses and harvest.
* Check a key and a lockpick on an ordinary door, a chest and a linked load door. The player alone travels.
  Confirm a pending harvest clears on reply or retirement, including a long load.
* On a late save in Whiterun, compare harness status \`game.objects.records\`, \`pending_grants\` and
  \`states_sent\` before and after entry and rejoin. The first two count the host's current world.
  The last counts successful NotifyObjectState sends per recipient since the harness opened the session.
  The \`WorldRefs::Attached\` log gives the selected count and scan time in microseconds on the first
  frame of each world. It excludes later queued work. Run the world comparison after a join
  that actually pruned placed edits. A fake save cannot verify Skyrim's serializer. Holder and
  physics histories are independent of this filter.
