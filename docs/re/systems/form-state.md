# A form's save data in a running game (FormState)

Engine side of `Code/hooks/FormState.cpp`, world-state sync step 3 (`docs/design/world-state-sync.md`).
IDA 1.6.1170, 2026-10-20; layouts from CommonLibSSE-NG (`BGSSaveFormBuffer.h`, `BGSLoadFormBuffer.h`,
`BGSLoadGameBuffer.h`, `BGSLoadFormData.h`) and checked against the engine's own builders.

## The engine already does this live

A reference's changes are saved into a buffer when its cell unloads and loaded back when the cell
attaches, with no save involved. `FormState` follows those two routines:

| ID | Routine | Steps |
|---|---|---|
| 35570 | `BGSSaveLoadGame::StoreChangesOnUnload` | save buffer ctor (36035); `SetHeader` (36037) with the form id, change flags, form type and the current version (35740); `form->CheckSaveGame` (vfunc 0x0D); `SaveRefLocation` (35715); `form->SaveGame` (0x0E); keep the bytes; dtor (36044) |
| 35569 | `BGSSaveLoadGame::LoadStoredChanges` | set this thread's loading bit (19378, TLS +0x670 bit 0); fill the load buffer; form flag `0x200000`; `LoadRefLocation` (35716); `form->LoadGame` (0x0F); queue the form's `BGSLoadFormData` for 35567; restore the bit |
| 35567 | `BGSSaveLoadGame::InitAndFinishLoadedForms` | per queued form: `InitLoadGame` (0x10), then `FinishLoadGame` (0x11) unless deleted (form flag `0x20`), clearing `0x200000`. Only the header is read: the data pointer is null |

`FormState::Load` runs `InitLoadGame` and `FinishLoadGame` itself, at once, instead of queueing.
`FormState::Save` skips `CheckSaveGame`: it is the save's policy (copies are kept out of saves), not ours.

## The buffers

| `BGSSaveFormBuffer` (0x30) | | `BGSLoadFormBuffer` (0x50) | |
|---|---|---|---|
| 00 | vtable (set by 36035) | 00 | vtable: 35993 sets `BGSLoadGameBuffer`'s, the builder then `BGSLoadFormBuffer`'s (187480) |
| 08 | data, game heap | 08 | data, read with no bounds check (`LoadDataEndian`, 36005) |
| 10 | capacity | 10 | the data's scrap heap when the engine allocated it |
| 14 | position = size written | 18 / 20 / 24 | capacity / size / position |
| 18 | header: numeric id (3), flags (4, at 0x1B), type (0x1F), version (0x20) | 28 | `BGSLoadFormData` (35984): form id, size, uncompressed size, form (0x38), change flags (0x40), old flags (0x44), flags (0x48), info (0x4A), version (0x4B) |
| 28 | form | | |

- The version is the change form format: **78** in this build (35740 returns it). `LoadGame` reads it
  through vfunc 1 (`GetVersion`, 35990, returns +0x4B). Both games run one build, so it is not sent.
- `Reserve` (36056) grows the data on the game heap and **frees the old buffer with it**: a buffer must
  start empty, never point at our memory. The destructor (36044) frees it.

## Form ids inside the data

Saves write a form reference as a 3-byte index into the save's form id array (`WriteFormID` 36048, 36047;
`ReadFormID` 36000). Upstream's hooks (`engine/SaveLoad.cpp`) replace them, while `ScopedSaveLoadOverride`
is held, with network ids: the mod and base id (`FormIds.h`; a created form's as `kCreatedModId`), as two var
ints. So the bytes mean the same on any game with the same mods.

- `ReadFormID` returns true for a reference whose form is gone (a nonzero index that resolves to 0). Upstream's
  hook returned true always; it returns the engine's meaning now.
- Before a player base loads, `PortableForm::InspectBase` lists its references with the type each slot must
  hold, and `FormState::Load` refuses a form of another type. The head data's hair color is a `BGSColorForm`,
  type 133 (0x85, `ConcreteFormFactory<BGSColorForm,133>` at `0x14031b3c0`); 13 is EYES. Until 2026-12-17 it
  said 13, so every character with head data failed at join. Types are only checked, never saved.

Not covered yet:

- **The reference location header** (`SaveRefLocation`/`LoadRefLocation`, by `TESObjectREFR::GetLocationKind`,
  35708): written for moved (`0x6`), cell-changed or promoted (`0x2000008`) and created (`0xFF`) references.
  It holds cells and worldspaces as save-local indices (`worldspaceFormIDMap`), which the hooks do not
  replace. `FormState` does not write or read it, so a moved reference's position does not travel.
- **Created forms (`0xFF`)**: each game numbers its own. A reference to one needs the id map of step 4.

An exterior cell can be a created form. If the grid lookup and 20460 find no cell,
`PlayerCharacter::PlaceInExterior` (40745) calls 13710 at `0x14075F831`. It constructs a
`TESObjectCELL` (18876 → 14593), sets the grid and adds it to the worldspace.
Read in IDA on Steam 1.7.104, 2026-12-11 and 2026-12-12.

### Reuse of created form numbers

**The next allocation can reuse a released number.** The 2026-12-11 read followed the forward scan in
13740 but missed the write to the same counter in 13739. Neither a wrap nor a load is required.

**Measured on Steam 1.7.104.** In `20261212-050048-duo/npc-fast-leave.log` at `5a0ad0c64`, the guest left
at frame 50 with player copy `FF000815` (4278192149). The first null lookup came at frame 52. At frame 478
the lookup returned a form whose own ID was `FF000815`, with deleted and disabled both clear. There was
no save or reload in between. At that revision `TestHarness::Poll` latched the first miss and
`RegisteredForms` queried the number again without checking the type or original handle. Frame 478 was
the last sample in the timeout report. We do not know when the number first reappeared.

**Read in IDA on 2026-12-12** ([1.7.104 journal](../journal/1.7.104/rewrite-formids.tsv)).

- **Allocation.** With a data handler, `loadingFiles` (+0xDA8) clear and TLS byte +0x5DB clear, the
  `TESForm` constructor (14593) calls `TESDataHandler::GetNextID` (13740) at `0x1401E3169`.
  It stores the result at +0x14. For a nonzero number, 14688 inserts the key into `gFormMap`
  or replaces the pointer on a match. `TESForm::GetById` (14617) looks up the full key under
  the read lock. It checks neither type nor flags.
- **Forward scan.** Plugin initialization (13753) sets `TESDataHandler::nextID` (+0xD50) to
  `0xFF000800` at `0x1401BEE46`. 13740 advances it past numbers present in the form table or
  the save change map (`IsFormIDInUse` 35593 → 35502). When the incremented low 24 bits reach
  `0x3FFFFF`, the next candidate wraps to `0x800` under the same high byte.
- **Rewind.** 13739 writes the released ID back to +0xD50 at `0x1401BDA21` if
  `0xFF000800 <= oldID < nextID` (unsigned) and `dontRemoveIDs` (+0xDA9) is clear. The data handler
  initializes that byte to zero (13688). Load routine 35600 sets it at `0x140618C92` and clears it
  at `0x1406190A5`. The rewind uses no free list. The next scan still checks both maps.
- **The player copy.** `ActorCopies::Create` first makes a private `TESNPC` base via `CreateBase`
  (factory 43, slot 1 → 24648 → 24657 → 17674 → 14593). The `Character` gets its own number
  (40245 → 37174 → 19501 → 14593). `CreateReferenceAtLocation` (13723) takes that existing actor
  at `0x1401BC268`, skips the construction at `0x1401BC732` and returns a handle. The binding records
  the actor's form ID. The report omits the base's number.
- **Removal.** `ObjectReference.Delete` (56154) marks the actor deleted (37564 → 19565 → 14636).
  Both the process list (41294) and post-render functor (56116) can send a nonpersistent, fileless
  copy to `GarbageCollector::Add` (36459). For a registered form (flag `0x4000` clear at +0x10), 36459
  calls 14627 at `0x14064DCC7` **before** releasing the handle. Unless another pointer owns the key,
  14627 erases it via 14710, removes a change record with no stored buffer via 35583 and passes the
  old ID in EDX to 13739 at `0x1401E5EB2`. A retained change record still blocks allocation.
  After releasing the handle, 36459 calls `SetFormID(0, true)` at `0x14064DE0D`. Character vtable
  207886 slot 0x38 (+0x1C0) points to 14666. It tries the erase and rewind again (`0x1401E6C6C`,
  `0x1401E6C8F`) before zeroing +0x14. The allocation can outlive the registration.
- **Unregistered forms.** The `FF` prefix (13783) and flag `0x4000` are separate. For example,
  24720 can construct a fallback NPC and call `SetTemporary` (14642) at `0x1403C1F40`. This calls
  14627 and sets `0x4000` while leaving +0x14 intact. The copy's `MarkPermanentlyDeleted` sets only bit 7 at +0x18.
- **Created items.** At count zero, 36171 sends potions and poisons to 36460 (immediate destruction
  or queued for 36479). Enchantment release 36169 calls the deleting destructor directly at
  `0x14063F4AB`. Both destructors (10864 and 11202) reach 11280 → 17655 → 14594 → 14627.
  Both paths can therefore rewind the counter.

**Inference.** A rewind to `FF000815` followed by allocation through 13740 fits the observations.
Another route is explicit assignment. For example, cell loading (18882 → 35572 → 35909) can recreate
a reference from a stored change buffer and supply its old ID to slot 0x38 (35718 at `0x140621AB5`).
14666 registers a nonzero replacement through 14688 without asking 13740 for that number.

**Unknown.** The run did not trace the counter, the insertion or any stored buffer for this ID.
The later form's type, address and handle are unknown. The report cannot tell which path ran or
establish that the original actor returned.

**Deleted or only unloaded.** Both leave a created reference with no registered form. Read in IDA (1.7.104, 2026-12-22):

- Deleted: `TESObjectREFR::SetDelete` (19565) erases its row from the change map (35583) unless the row holds a buffer.
- Unloaded: 35570 stores its changes in the row's buffer, and its cell brings it back from there.
- `IsFormIDInUse` (35593) asks for the row. No form and no row means it is gone for good (`DropCollected`).
- While Skyrim loads a save or clears its data for the main menu, 35570 stores nothing, so every drop can look deleted.
  The host does not look then: a load is `HostStep::Wait`, and 36601 opens the main menu inside the reset, so
  `LeftForMenu` disconnects before the next look.
- The deleted flag alone can be missed. `ObjectReference.Delete` (56154) sets it from a script, and its functor (56116)
  collects the reference after the same frame's rendering. The console's `MarkForDelete` (22510) queues the reference
  for 21919 the same way. The host looks once a frame.

**Identity.** Track a creation within its world and retire its mapping on removal. For a reference,
resolve the original local handle (17201) and verify the registration before acting. A matching number
and type cannot establish continuity. Keep an item's shared identity independent of its local number.

## Upstream's version, fixed

`TESNPC::Serialize`/`Deserialize` (the copies' appearance) were the only user, with guessed layouts:

- the load buffer was built with the base class's vtable (35993 alone), so `GetVersion` returned the save
  system's current version (+0x344) instead of the buffer's; the "loadFlag" `0x40` it set was the unread
  version byte;
- the save went into a 32 KB stack buffer, which `Reserve` would have freed with the game heap past 32 KB;
  the network id writer wrote past the capacity instead of growing it;
- no header, no loading bit, no `InitLoadGame`/`FinishLoadGame`.

They now go through `FormState`.

## Tests

- `form-state-round-trips`: the client's character base (`0x7`) and the host's copy of it save the same
  bytes (59 for `Factions | Face | Race`, `0x2000840`): the appearance went through `FormState` both ways.
  Then a host door's lock (REFR `LockExtra`, `0x1000`) is saved, the door unlocked, the bytes loaded: it is
  locked at the same level again and saves the same bytes. Control: the same bytes loaded with no change
  flags leave it unlocked.
- A load goes around the lock-change hook: the other game's door does not follow (what a client applying the
  host's data needs).

## Change records

What the change funnel (`AddChangeFlags`) does and does not see of a reference, found with the world desync check
(`world-changes-reach-guest`, `docs/design/world-state-sync.md` step 7). IDA 1.6.1170, 2026-10-21.

- **A loaded reference's move is recorded once.** `SetPosition` (19790), `SetAngle` (19786) and
  `SetRotationX/Y/Z` (19787-19789) call `AddChange(2)` only while bit `0x10` of the loaded state's word at +0x28
  is clear, then set it: a save reads the position itself. Later moves never reach the funnel.
- **A state back to its default removes its flag.** `FinishLoadGame` (19531) and the open state's code call
  `RemoveChange` (14609, vfunc 0x0B, `TESActorBase`'s override tail-calls it) when a door is closed again. It
  checks the same loading bits as `AddChange` (TLS +0x670 bit 0, the manager's +0x340 bit 0).
- **`BGSSaveLoadGame::GetChange` (35577)** `(manager, form, mask)`: whether the form's record holds any of mask,
  under the record map's read lock.
- **Loading save data records nothing** (the loading bit): a guest marks the flags itself after `FormState::Load`,
  or its cell unloading (`StoreChangesOnUnload`, 35570) drops the change.
- **`TESObjectREFR::FinishLoadGame` (19531)** after a load: the extra data's finish (12097, for flags in
  `0xA6021C40`, among them the alias array 12728, which reads the quests' locks), the open state against its
  default (`0x800000`, 0x400000), a navmesh obstacle for doors, then 3D attach or the disabled 3D's removal
  (`0x820` form flags).
- **Moving a non-actor, three ways.** `MoveTo_Impl` (56626) disables it, sets position and angle, its 3D and
  collision, `MoveRefToNewSpace`, and enables it: on a placeable water (QASmoke's `40248BF`) that crashed the
  cell animations job (`bhkPlaceableWater::IsActive`, 32101). `SetPositionOnAxis` (22053, `(ref, 'X'..'Z',
  value)`) sets the position, the 3D's local translation, `BSFadeNode::UpdateCollisionObject` (78383) and
  `NiAVObject::Update` (70251). `SetRotation` (22054, `(ref, axis, degrees)`) the same for the angle but without
  the update: the 3D's world transform stays until something updates it (the console's `setangle` looks unturned
  until then). Papyrus' `SetPosition` and `SetAngle` reach 22053 and 22054 through the task pool.
- **`BGSOpenCloseForm::SetOpenState` (14287)** `(ref, open, snap)`: plays `Open`/`Close` (a `NiControllerManager`
  sequence, else the graph event), the open state's flags, and with snap the navmesh obstacle. Closing a door
  mid-swing (0.1 s after opening) left the host's own record open: its cell reloaded with the door open.
  In `PlayAnimation_Impl` (14297, `0x1401da760`), calling `SetOpenState(true, true)` activates `Close` at `t=0.0`
  (on `RuinsWoodDoor01.nif` / `200CAAC`, `Object07` / `Ruins_WoodenDoor02` `Z = ±1.5594 rad`) rather than playing
  `Open` to `t=0.6667` (`±1.5708 rad`), leaving a `0.0114 rad` leaf-pose mismatch against a live open. Cell loads
  (`ReferenceStates::ApplyOpen`) therefore keep `snap=false` (verified 1.7.104 `0x1401d9eb0` / `0x1401da760`).
  Our hook now ends every snap at the played end; see "A snapped door" below.

## A snapped door (2026-12-06, IDA 1.7.104)

Every game loading a cell with a door left open showed it 0.0114 rad short of where the game that opened it shows it,
so a guest joining after the host opened `200CAAC` differed from the host (`guest-picks-character-at-join`,
`guest-swaps-armor-after-join`; measured: the host's leaf world turn `(1, 0, 0, ...)` against the guest's
`(1, -0.01, ...)`). Read:

- **`TESObjectREFR::InitNonNPCAnimation` (19757)**, at a non-actor's 3D load: an open/close form gets
  `SetOpenState(ref, open, snap=true)` every time. So any load of a door that is open, the guest's join load among
  them, poses it by snap.
- **`PlayAnimation_Impl` (14297) `(ref, manager, to, from, snap)`**. Played: deactivate `from`, activate `to` from its
  start; the manager runs it to its end key. Snapped: deactivate `to`, activate `from` with offset −FLT_MAX, update
  the 3D once, deactivate `from`; then `sub_19513(ref, to's name)` (not read) and `BSFadeNode::UpdateCollisionObject` (78383).
  The pose is `from` at its begin key. For an open, `to` is `Open` and `from` is `Close` (`SetOpenState`).
- **`NiControllerSequence::Update` (72460)**: an offset of −FLT_MAX becomes −time (it starts now); the local time is
  time + offset. **`ComputeScaledTime` (72474)**: times the frequency, wrapped into [begin, end] for a loop (cycle
  type 0) and clamped to it otherwise.
- `BGSOpenCloseForm::OpenOrClose` (14284), an activation, also snaps when the reference's cell is not attached.

So the snapped pose is `Close`'s first key, which on `RuinsWoodDoor01` misses `Open`'s last key: an asset gap. Vanilla
shows it too (a door opened, then its cell reloaded, turns 0.65 degrees). Our hook (`OpenSequence`,
`WorldRefs::Finish`) lets the snap run, then activates `to` with an offset of its end key over its frequency, updates
the 3D at time 0, deactivates it and updates the collision: the clamp leaves it at `to`'s end key, where a played Open
or Close rests. So a guest that joins sees the door where the host that opened it does.

A cell's load undoes it. Measured on 2026-12-28 (`20261228-140819`, the leaf logged around every snap): the load's own
snap ends at `Open`'s last key in both games, and then the door stands at `Close`'s first key again. The host came back to
QASmoke 0.65 degrees short, and the guest, whose join snapped the door again with the host's state, was right. Not found:
the step that poses it, which passes neither 14287 nor 14297 (19539 and 19757 pose a model's first sequence at its first
key that way). Nobody sees it: the end comparison lets a drawn part turn 5 degrees.

## A copy's base and its owner's spell list (2026-12-06, IDA 1.7.104)

`form-state-round-trips` compares every section the guest's base records, and failed late in a long run on the spell
list (0x10): the host's copy's base held one shout more (`CF790`, Howl of Terror) than the guest's own base. The flow
before it was `client-beast-form-stays-client` (measured: the guest's werewolf round trip leaves the copy's base
stale).

- **`Actor::AddShout` (38718)** and **`RemoveShout` (38719)** change the actor's base `TESSpellList` (+0xA0), not the
  reference, and record `0x10` on the base (`AddChange`, vfunc 0x50). A player's shouts are on `TESNPC 7`.
- **`TESSpellList::LoadGame` (14942)** replaces all three arrays (spells, leveled spells, shouts; each a count, 0
  frees it): a load sets the list whole.
- A copy's base took its owner's base only at a race switch (`TESSwitchRaceCompleteEvent`) or the race menu closing.
  `PlayerWerewolfChangeScript.psc` calls `SetRace` before `AddShout` (the howl) and `RemoveShout` after the
  `SetRace` back (script order; its lines 127/206 and 402/410 as the PR #224 review cites them, not re-read here).
  Measured: the host's copy base held one spell-list entry fewer than the guest's own after the transform.

Now the change funnel's `0x10` on the player's base (`PlayerEvents`) sends its base like a race switch does.
- **Unlocked references with a lock level (`SetLockState`, 2026-12-02).** `Cmd_Unlock` (`0x140358e15`) and
  `LockpickingMenu::Unlock` (51968) call `Lock::SetLock(false)` and `AddLockChange` (19512), keeping `ExtraLock`
  with its lock level (e.g. `{locked: false, level: 25}`). A joining or restarting guest starts with no `ExtraLock`
  (`GetLock() == nullptr`) and previously skipped `CreateLock()` whenever `aLocked == false`. `LockRow::NeedsExtraLock`
  (`aLocked || aLevel != 0`) ensures `SetLockState` creates `ExtraLock` and marks `CHANGE_OBJECT_EXTRA_LOCK`.
- **`TESCellFullyLoadedEvent` {cell}** (`ScriptEventSourceHolder+0x210`) is sent once per cell load, interior or
  exterior, by `sub_1402C3830` (19146, `SendFullyLoadedEvent`): when the cell's loaded data (+0x130) counts no
  references still loading (+0x16C, +0x170), it sends the event unless +0x17C says it was sent. The VM's sink
  (53964) walks the cell's references under the cell's lock (+0x120) for `OnCellLoad`.
- **`kStillLoading` (`TESForm` flags +0x10, `0x200000`) clears before the reference's 3D loads** (2026-10-28,
  disassembly). A cell's load (`TESObjectCELL` 18882) clears it per reference once `LoadStoredChanges` (35569) has
  nothing pending; a deferred change load (35717) clears it, then hands the reference to its cell (19032) and on;
  placing (13723, 22532, 56204) sets and clears it in one call. So `TESObjectLoadedEvent` comes after it: a spawn
  waiting for it wakes on that event (`CharacterService::OnReferenceLoaded`), no per-frame check.
  `TESCellFullyLoadedEvent` is sent by `TESObjectCELL::SendFullyLoadedEvent` (19146, reached indirectly).
- **A cell's references stay in memory after it unloads**, `pcb` too (2026-10-21, QASmoke and the Sleeping Giant
  Inn): `TESForm::GetById` finds them, and a change applied while unloaded is there when the cell loads again.
- **Opening a door with lock data re-sets its lock** (the console's `SetOpenState`): an `AddLockChange` and a
  `TESLockChangedEvent` with the lock unchanged.
- **A placed leveled item picks its base once** (`TESObjectREFR::PickLeveledBase`, 20232, our name): for a
  reference with `ExtraLeveledItemBase` (0x90, `XLIB`), rolls the list at `GetCalcLevel` (`TESLeveledList` 14752),
  and with a pick: vfunc 0x84 (`SetObjectReference` 19785: the base at +0x40 and its destructible flag), records
  `0x80`, then `sub_19671`. Called from the cell's reference loads (`sub_1402C9990`, `sub_1402CC7F0`, both under
  `TESObjectCELL` 19084). The pick is per game: two games show different books.
  Rechecked on Steam 1.7.104 in IDA on 2026-12-11. At `0x140301770` the lookup (`0x140166f90`) reads
  extra type 144 and its pointer at +16. The pick calls virtual 0x84 at `0x140301804` and marks 0x80 at
  `0x140301815`. A different book on a plain reference gives no such evidence of a leveled roll.
  **It picks again when called again** (IDA 2026-12-20, journaled): no test of `0x80` or the current base. Its two
  callers are the first file load of the cell in the process (`19111`, cell flag `0x10`, then `19084` with no detach
  time), before any reference attaches, and a due cell reset (functor `19286`) on the game that loads the cell.
  `19084` returns at once during a save load (`BGSSaveLoadGame` +0x340 bit 2), so a joiner keeps the image's picks.
  The `0x80` mark goes through vfunc +0x50, `TESForm::AddChange` 14607. Coop: the host's pick travels as
  `NotifyPlacedRoll`, and a guest's own later pick (a reset the host's world has not had) re-applies the host's last.
  **Empty leveled rolls and `TESObjectLoadedEvent` (2026-12-21, `guest-loots-hosts-roll` 20261221-185915):** when
  `TESLeveledList` 14752 returns empty (`v7[0] == 0` at `0x1403017f6` in 20232 — e.g. `E95CB`/`E95CD` in Soljund's
  Sinkhole use `XLIB 0x65A8A LItemPoisonAll`, whose 1/3 branch `0x65A7F LItemPoisonDrainAllSkills` has 7 empty leaf
  lists `0x65A73..0x65A7B` in `Skyrim.esm`), 20232 leaves the placeholder (`DummyPotion 0x6A07E`) and never marks
  `0x80`. And `TESObjectREFR::sub_19731` (`0x1402ebb20`, `0x1402ebbe0`) sends `TESObjectLoadedEvent` (`+0x840`) only
  when `(ref->flags & 0x400000) || (base->flags & 0x400000) || ExtraAliasInstanceArray (136)` — never for an unscripted,
  unaliased placed item. A waiting `NotifyPlacedRoll` (or unloaded `RemoveReference` / placement) therefore wakes on
  `TESCellFullyLoadedEvent` (19146, interior or exterior, `Inventory::CellLoaded` -> `AfterCellLoad`).


## Animation, activating children, created references (2026-10-21)

- Animation `0x10000000` is recorded on nearly every loaded object with a graph, by each game itself (a cell's
  attach 19130, `Set3D` removes it, `PlayGamebryoAnimation`, `FinishLoadGame`): the flag is no desync, the graph's
  state is. It goes with a cell's state as the graphs' save data (`kGraph`).
- Activating children `0x4000000`: `TESObjectCELL` 19428 puts a reference on `LoadedCellData+0xF0`
  (`activatingRefs`) while its activate-parent children run (`InitChildActivates`, `FinishLoadGame`, the cell's
  load) and records the flag; 19032 and `Revert` remove it. Transient, the host's: not sent.
- A created reference a script deletes (`Delete()`) is often freed without the funnel recording anything (it is
  never saved): the host sweeps the ones it sent each update. The [next allocation](#reuse-of-created-form-numbers)
  can take its number.
- Form flag `0x400` (persistent) also changes at run time: `BGSDynamicPersistenceManager` promotes a reference while
  a script or quest holds it (15330) and demotes it after; `0x40000` is a look-at target's bookkeeping (19584),
  recording the form flags `0x1`. Both are each game's own.
- A quest's fill of a reference not in memory reads it from its plugin: `QueuedPromoteQuestTask` (25212) →
  `QueuedPromoteReferencesTask` (15319) → 15328 → 15360 (seek the cell or worldspace grid cell's records, load the
  one) → `PromoteReference` 15330 for the quest. A guest calls 15328 directly with the host's reference and parent.

### A stale alias on a loaded reference (2026-11-28)

A reference read back with its stored changes (a save's load, or 15328's pass `InitAndFinishLoadedForms` 35567 at
run time) is finished by `TESObjectREFR::FinishLoadGame` 19531 → `ExtraDataList::FinishLoadGame` 12097 →
`ExtraAliasInstanceArray::FinishLoadGame` 12728. That walks the stored aliases under the array's lock and, for each
whose quest's fill (25066) is not this reference, calls `ClearRefAlias` 24012 → 19653 → `ExtraDataList::
RemoveAliasInstance` 12047, then steps back one. 12047 removes the entry (12719) and, when the array is empty and no
save is loading (`BGSSaveLoadGame +0x340` bit 1), frees the array (`RemoveByType` 136). In a save's load the empty
array stays, so the walk is safe. At run time the walk goes on reading the freed array's count (+0x20) and data
(+0x10), then unlocks +0x28 in freed memory: an engine use after free. Without the quarantine's poison the count
usually still reads 0 and the walk ends.

How a guest meets it: `quest-fill-loads-on-guest` forces `10A7C2` (Embershard Mine) into CR03's alias 5 on the
host, the guest reads it from the plugin, CR03 stops. Later a fill read from the plugin on the guest (15328) runs the
pass over a reference whose stored changes still name an alias its quest no longer holds, the only one (crash
2026-11-28-03-51-50: `10A7C2`, CR03 Animal Pelt Collection, as the guest joined).

On Steam 1.7.104 the intercepts in `hooks/Intercepts/References.cpp` forward 12728 and 12047 to
`adapters/World/LoadedAliases.cpp`. The adapter calls 12719 immediately on the walked array.
Only the outermost walk of that array may release it. Once 12728 returns, the adapter takes the list
lock and rechecks array identity, emptiness and the save-loading bit before removing type 136.
Other arrays keep the original 12047 path, even during a nested load.
Lock diagnostics skip the two forwarding intercepts only. The adapter itself stays visible because
it takes a list lock during a walk and performs the deferred deletion. Check each report against
the engine's array-to-list order in 12728 and list-to-array order in 12047.

The 1.7.104 read was rechecked on 2026-12-12 at 0x1401884a0 and 0x140172a00. The GameTests
case `Loading a new quest target clears the last stale alias after the reader returns` loads an
unattached guest reference. The separate `stale-alias-reference-loads` scenario uses real CR03
and the harness's `quest_force_alias` and `demote_reference` commands.

### Display names on guest copies (1.7.104)

The [Stables investigation](../journal/1.7.104/agent-horse-mount-guest.tsv) records the reads of 12768
(RVA `0x189740`) and 12775 on lines 6–7 and the cache rules on lines 22–23 and 40–41. With unchanged temper,
12768 reads nonempty cached text at `+0x10` first. A stores-text alias fill can run 25111 and clear that cache
through 12769, even for a different named slot. A custom name has no message from which to regenerate it.

`ActorCopies::KeepName` skips 12769 only for a custom name (instance -2, no message or quest) whose extra-data
address and pooled text match a copy write in the published view. Both addresses are identity tokens. A worker
compares them with the live hook argument without dereferencing either saved address or retaining a pool reference.
A different reference, a later rename, an alias message and a withdrawn view all leave Skyrim's clear intact.

For a quest message inherited with the save, `ReplaceAliasText` preserves the quest, message and instance.
The incoming `BSFixedString` acquires one pool reference (69161). Swapping pointers under the extra-list write
lock transfers that reference to the cache. The temporary releases the displaced reference (69192) after unlocking,
or its own reference if no swap occurred. Its C++ destructor does not release it. On retirement the adapter empties
a still-matching overlay so 12775 can generate the local message again.

## Updating a copy's appearance (2026-10-27)

A look change uses `FormState::Load` on the copy's existing temporary TESNPC base. Weight is separate, as at spawn;
its runtime race follows the new base, then its 3D and FaceGen tints are rebuilt. This runs through `MainLoopTasks`
between frames, with retries while a save/load holds FormState. The actor and base form ids remain unchanged.

GameTests models the main-loop restriction and deferred loads. Skyrim's RaceMenu/vampire scenario compares the
same actor's base sections and painted tints; Beast Form checks the different graph and return to human. Findings
and validation: [small-bugs.md](../../design/small-bugs.md).

## The run behind the leveled item test

`guest-loots-hosts-roll` 20261220-064127: each game rolled reference 64FEC itself (`PickLeveledBase` 20232). The host had
PotionStaminaLesser, the guest PotionHealthLesser.
