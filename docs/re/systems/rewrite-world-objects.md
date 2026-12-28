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

## Explosion placement and independent hazards

[The traps read](../journal/1.7.104/agent-traps-synced.tsv) identifies the object at
BGSExplosion +0xB8, placed through CreateReferenceAtLocation (13723, 0x1401BC1C0) with
its handle kept at Explosion +0x100. At dc4d621a2, ModManagerHooks.cpp scoped the call
and HostEngine.cpp omitted its creation. A script could independently place a hazard
through [PlaceAtMe](../journal/1.7.104/agent-piece-7.tsv) (56203, 0x140A46DE0).

The active projectile path replays a launch on the other games. Each game runs its own
explosion. References.cpp reports the exact 13723 caller. A nested call has a different
return address. The callback checks the active world and the
save/load guard, pins the returned handle through 17201 and posts only a form, handle
and cause. HostObjects rechecks the allocation between frames. It remembers the handle
of an ordinary blast child so a later model load cannot introduce it as a saved object.
A replacement handle can reuse the number. A guest also records its own placements
so they cannot be adopted from the transferred save.

A temporary PHZD with a plugin HAZD base needs a creation outside the explosion.
There is no inference from model load alone. A shared hazard uses the normal birth,
pose and flags. Its spell and repeat check stay with [43987](traps.md#explosions-their-hit-poison-and-line-of-sight-read-and-measured-2026-11-23).
Before sending a late snapshot the host retires missing or deleted hazards.
GameTests "[traps][magic][objects]" covers a fire rune from either player and an
independent placement of the same base. The object cases cover ordinary blast children,
form reuse and expiry before join.

The [1.7.104 disassembly](../journal/1.7.104/rewrite-handlers.tsv) confirms the earlier
0x1407E4600 observation lies inside 43830 (0x1407E45B0). After the load guard and the null
base check, 0x1407E46B4 calls 13723 directly. The return at 0x1407E46B9 is 43830+0x109.
Skyrim reads the returned handle through RAX, stores it at +0x100 and resolves it at
0x1407E46D4. This call needs no second interception or thread-local scope.

**Live check outstanding.** Count PHZD references on both games for one rune and the
WarehouseTraps fire plate. The fake exercises the reported cause and the resulting placements.

## What comes from the transferred save

The host keeps the last placed edit per form. A saved mask covering **every** edited field allows
the row to expire at the oldest save still in transfer, including a new batch. Each guest skips
covered rows through its own file's action number. An observed change to the save mask alone can
make a row eligible or ineligible without sending a redundant value. Pruning runs at save
capture. A failed capture admits nobody and a later file includes those changes. Activation
tokens, created identities, clips with a current pose, door poses and game-only damage still need
session state. This bounds the file-backed part by work since the oldest transfer, with no fixed
limit on distinct runtime-only objects or on time between captures.

An interior's ownership and saved access flags are checked at initial attachment and on
`TESCellFullyLoadedEvent`. An attached load door requests its lock even if the near door has
no edits. 20223 can read it from the far door and the owner's unlock can also open a shop
([crime](crime.md), 12981 and 19015). Requests use the already authenticated refresh operation.
They cause neither a press nor a host history entry. Recheck an owned shop after reloading its
cell and a two-sided lock with only the outside visible.

## A placed item a script disables

SetDisabled (14646) flips 0x800 and then raises AddChange(1), so the host's change hook sees the new flag. A
soul gem's `OnActivate` ends so: `disable()` on itself, then `addItem`, with no pickup and nothing deleted. The world
record of a placed item is therefore its enabled flag alone, and an enable sends it again. A removal of ours sets
disabled and deleted (0x82B). The item's own record tells that, so a deleted item's flag is not sent.

A pickup never sets the disabled flag. 40533 (`0x14074cb1b`) and 37521 (`0x14068b539`) call SetDelete(true) before
anything else, and the tail (37522, 19805) does so again. Our own removal disables first, then deletes, in one call,
and the host reads the item only between frames. Reading a deleted item also drops its earlier row, or a joiner would
be told the flag it had before it was taken. A guest keeps no applied row of an item: it asks again at each attachment of
one with a script or an alias, and any other keeps the flag in its own game.

The cell reset (19286) clears the deleted flag of an item that respawns (`0x1402d302e`) and never the disabled one. So
an item Skyrim removed itself comes back, and one we removed (0x82B) stays disabled in that game. Read, not seen live.

## Console and NPC moves

The [console trace](console.md) identifies the console by compiler name 1 at 441582.
The runtime keeps that script only for the duration of the call. At 23329 Skyrim has already
resolved the target, and 21963 gives the table name. The harness supplies its selection first.
These are the limits of the world console path for [tools R6](../../requirements/features/tools.md).

* `player.placeatme` accepts a numeric plugin base and an optional count of 1–8: an item, an NPC, or an object
  `Placeable` allows (an activator such as the bear trap 7144D, a door, a container, furniture).
  The host uses the issuing actor's current position. It creates a loose stack or calls 13723
  for each NPC or object. The normal item, population and created-object paths publish them. This matches
  22511 for the first object: it stands exactly at the player's position. Only a second one and later use the
  handler's `Distance` and `Direction` (22104's arguments after `Count`) and the ring of eight points 100 units
  around that spot. An item made so stands inside the player and hurts them: about 8 buckets, each deleted at once, killed a
  level 1 player in Skyrim alone and 5 did with the mod. A dead player's line, an unloaded actor or an unsupported
  base gives no object, and the host logs it (`Console: refused operation`).
* `enable` and `disable` on a placed physical reference use its stable form number. Only these
  operations and the numeric placement above have a world console request. No text goes over the wire.
* Other lines run in the issuing game. On a guest, `kill`, `moveto`, `additem` on a selected
  reference and `unlock` have no console relay. A local edit of a copy can diverge until the next
  host correction. Use the host for those world edits. `player.additem`, PC stats and word
  commands act on the local player. A guest's `setstage` passes through the normal quest guard,
  which withholds shared stages and lets a private quest run locally.

Papyrus [MoveTo](summons.md) normally queues a functor through 56199 and 53955. A guest's own
script on a registered NPC copy posts its life, offsets, rotation choice and one destination.
A placed reference keeps its form. The guest maps `0x14` to its own life and another actor
copy to its registered life. The host rejects `0x14` in a placed marker field, a mixture of
both addresses and stale lifetimes. Its own player, other guest copies and local NPCs resolve
through separate native sources. The host counts refusals in `game.objects.ignored_npc_moves`.
A marker that cannot leave the guest counts with its ignored travel markers.
The host requires a free live NPC and the same sender life. It resolves the actual
handles between frames, checks the destination cell and calls 56626 with the null target
handle, as in `TESObjectREFR::MoveTo`. Movement publishes the resulting position. The guest
stack completes when the request is posted. A later refusal, a missing marker or an unloaded
destination can leave the actor in place. This does not replace player travel.

## Scripted object animations (56205, 56206)

Read in IDA on Steam 1.7.104 (2026-12-17, instance `n5o0`).

* `papyrus::ObjectReference::PlayAnimationAndWait` (56206, `0x140A473F0`) is a latent native function.
  `NativeFunctionBase::Call` (104651, `0x1414A9C10`) registers the stack as waiting (`coop_waitOnLatent`,
  104851, `0x1414B9EE0`) before calling `MarshalAndDispatch` (56605, `0x140A5A430`).
* `56605` extracts `apAnimation` and `apEventName` (`BSFixedString*`) directly from the live `BSScript::StackFrame`
  through `Stack::GetStackFrameVariable` and `BSScript::Variable::GetString` (`104285`, `0x141490600`, returning
  `&var->data.str`).
* Inside `56206`, `apAnimation` is copied into a local `BSFixedString` (`0x140A4743C`), then
  `IAnimationGraphManagerHolder::NotifyAnimationGraph` runs (`0x140A47451`). On success,
  `SkyrimScript::Internal::AnimationCallbacks::RegisterWait` (53364, `0x1409AF0D0`) registers the stack on
  `CallbackList` (53357, `0x1409AE710`).
* **Why `apAnimation` can be freed before `56206` returns:**
  1. **Synchronous immediate return (`0x140A47513`):** if `apSelf` is an `Actor`, `NotifyAnimationGraph` returns
     `false`, or `53364` fails to register the callback, `56206` calls `IVirtualMachine::ReturnFromLatent`
     (`vtable+0x158`, `104807`, `0x1414B4840`) at `0x140A4754C` and still returns `1` (`0x140A4755E`).
     `104807` calls `VirtualMachine::ProcessReturn` (`104854`, `0x1414BAE50`, `aPopFrame=1`) at `0x1414B4A1A`,
     which calls `BSScript::Stack::PopFrame` (`104481`, `0x14149E420`) at `0x1414BB014`. `PopFrame` destroys
     the frame (`StackFrame::Dtor`, `104515`, `0x1414A1BF0`, releasing its `BSFixedString` arguments) and either
     deallocates the stack page (`0x14149E5E8`, filling it with `0xDB` under heap quarantine) or zeros the frame
     (`0x14149E60C`). All six host crashes in `scythes_hurt_both`, `spike_wall_hurts_both`,
     `warehouse_traps_hurt_both`, `guest-loots-hosts-roll`, `guest-pulls-lever-furniture` and
     `ring-turns-for-client` showed `0x140A4755D` (right after `0x140A4754C`) on the stack and `strlen(0xDBDBDBDBDBDBDBDB)`.
  2. **Asynchronous callback:** once `53364` publishes the wait, an animation thread firing
     `AnimationCallbacks::Handle` (`53356`, `0x1409AE6A0`) -> `CallbackList::sub_53350` (`53350`, `0x1409ADBB0`)
     can call `ReturnFromLatent` (`0x1409ADC5E`) and pop the frame before `56206` returns.
* `papyrus::ObjectReference::PlayAnimation` (56205, `0x140A47370`) is non-latent and returns directly without
  popping the stack frame.
* `Hooks::PlayAnimation` and `Hooks::PlayAnimationAndWait` (`Code/hooks/Intercepts/Objects.cpp`) both copy the
  animation name before calling `Real` through `Coop::RunScriptAnimation` (`Code/common/ObjectAnimationCall.h`).
  Audit of all other `Detour` hooks in `Code/hooks/Intercepts/` confirmed no other hook reads a `BSScript::StackFrame`
  argument pointer after a latent `Real` (`CallNative` already copies `PlaySubGraphAnimation`'s argument before
  `original()` in `Code/adapters/Scripts/NativeCalls.cpp`).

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
* Count refresh traffic on a city entry. Each attached passage and interior asks once per
  guest on attachment. Compare request and state counts with the same group standing still.
* Run `guest_console_spawns_and_world_sync` with the compiled console and the harness target
  override. Verify a guest script moving a stable NPC to a loaded marker on both games.
