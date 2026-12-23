# How items enter and change a carried stack (1.6.1170)

Checked in IDA 2026-10-30 for party items (below, "Party items").

| ID | RVA | Name | What |
|---|---|---|---|
| 56349 | 0xa36f40 | `ConcreteDelayFunctorFactory<AddItemFunctor>` | `ObjectReference.AddItem` does not add inside the native: it queues `SkyrimScript::AddItemFunctor` (a `DelayFunctor` carrying the calling stack's id at +0x0C), as `MoveTo` does |
| 56095 | 0xa28b40 | `SkyrimScript::AddItemFunctor::Run` (vfunc 1) | The add itself, later on the game thread. The calling script's context (`GuestScripts::NativeScript()`) is gone by then: tag the functor when it is queued, read the tag in the run (the `HookCastRun` pattern) |
| — | 0xa2c110 | the `ObjectReference.AddItem` native | Builds the `AddItemFunctor` and queues it with `SkyrimVM::QueuePostRenderCall` (53955), as `MoveTo` does, not `QueueDelayFunctor` (53954). Corrected 2026-10-30: the story mark was first only in the 53954 hook and never fired in Skyrim. The bookkeeping is now `Papyrus/StoryGifts` (engine-free): both queue hooks and the fake engine's script `AddItem` (post-render queue) call it. GameTests `[party-items]` went red on the old rule; UnitTests `[StoryGifts]` |
| 56355 | 0xa37110 | `ConcreteDelayFunctorFactory<RemoveItemFunctor>` | `RemoveItem` is queued the same way |
| 16145 | 0x2395e0 | `InventoryChanges` temper (ours) | `(changes, object, extraList, health)`: splits one off a counted stack (new `ExtraDataList`, count 1) and sets its health (tempering). From `SmithingMenu` 51291 → `sub_14090C850`. In place: no remove/add, so our inventory hooks do not see it |
| 16146 | 0x2398a0 | `InventoryChanges::EnchantObject` | `(object, extraList, enchantment, charge)`: the enchanter's craft, in place in the same way |
| 51415 | 0x9100d0 | `EnchantConstructMenu::RenameItem_Impl` | The enchanter's rename of the new item: a custom name (`ExtraTextDisplayData`) |
| 376348 / 376351 | 0x2008aa0 / 0x2008ab8 | `sAddItemtoInventory` / `sRemoveItemfromInventory` | `SettingT<GameSettingCollection>` (vtable, value, name): "Added" / "Removed", the HUD notice's words |

A party item's improvement (temper, enchant, rename) therefore needs hooks on 16145, 16146 and 51415, not the
inventory add/remove hooks.

Decompiled 2026-10-30 (second pass):

- 16145 and 16146 share one shape: `(InventoryChanges::list, TESBoundObject*, ExtraDataList* source, ...)`. A
  source counted above 1 is split (its count - 1, a copy of its extra data with count 1); no source makes a new
  list. Then `SetHealth` (16145, the float in xmm3) or `ExtraDataList::SetEnchantment(list, enchantment, charge, 0,
  -2)` (16146), and the list is added to the object's `InventoryEntryData` (made if missing). 16146 returns the list.
- 51415 `(menu, InventoryEntryData*, ExtraDataList*, const char* name)`: sets the name only when the list has no
  `ExtraTextDisplayData` name yet. A `[P] ` copy keeps its tagged name through enchanting, so it stays the party's.

Removing (2026-10-30): `InventoryChanges::RemoveItem` (16059) takes from a stack with extra data only when given that
stack's own `ExtraDataList`. A list rebuilt from our entry, with the same data types (harness `stack_extras`: custom
name 153, health 37), removed nothing on a fresh session. `TESObjectREFR::FindCarriedStack` finds the carried list.

Worn on add (2026-11-01, S7): `TESObjectREFR::AddOrRemoveItem` puts a worn entry on with the engine's equip (38894).
With `abForceEquip` set (Papyrus `EquipItem`'s `abPreventRemoval`) the player can neither take the item off nor
replace it from the inventory menu, while console `equipitem` still replaces it. Every join dresses the player this
way (`JoinBridge` → `SetActorInventory`), so after joining, a guest's menu equips of body armor and boots did nothing
(the playtest's Hide Armor and Hide Boots over the kept Clothes and Boots). It now equips normally.
`guest-swaps-armor-after-join` shows it.

A fresh roll (2026-11-01, S5): a container's leveled entries rolled by `InitInventoryIfRequired` (16038) hold each
item in its own extra data list with `ExtraLeveledItem` (0x2E; gold also `ExtraCount`), while the changes' entry
for the item counts 0: the item counts through the base container's leveled list. `InventoryChanges::GetItemCount`
(16108, `GetContainerCount`) gives the true count; `TESObjectREFR::GetInventory`, which subtracts each list from the
entry's count, reads such an item as none. After a save and load the items read as usual (a playtest guest could
loot the same chest then). `HostEngine::TransferContainer` counts a plain request with 16108 and removes through the
matching list (`RemoveItem` 16059 takes from a list only when given it). `GetInventory` itself still reads a fresh
roll as empty.

What 16059's target (`apMoveToRef`) does, read 2026-11-19: the removed count goes to it (`AddObjectToContainer`,
vfunc 0x5A) with the list, and only with a target do the reasons mark the list: `kSteal` (1), not gold, stamps
`ExtraOwnership` with the source's owner (an actor's original leveled form, else its base; else the reference's owner): that stamp is
what makes the item stolen. `kStoreInTeammate` (5) from the player stamps the player; `kSelling` (2) raises the
unique-id event. No crime is reported in 16059 (the alarm is `StealAlarm`'s, crime.md). Without a target the count
only drops. So a guest's container theft stamped the host's copy of the guest, whose items the guest's part overwrites,
and the grant carried no owner: the guest's own player held the item unstolen.

Since 2026-11-19 `HostEngine::TransferContainer` gives 16059 no target: a take only leaves the container, a put only
arrives in it (`AddOrRemoveItem`), and the player's own game changes its player. A theft's grant names the owner
(`Inventory::Entry::ExtraOwner`, `TESObjectREFR::GetItemsOwner`: an actor's original leveled form, else its base,
else `TESObjectREFR::GetOwner` 20194 with its door, zone and cell fallbacks), and the looter's game sets it on the item
(`ExtraDataList::SetOwner`, 11609).

A leveled actor's NPC is a temporary form each game makes, but its theft's owner is not: `ExtraDataList::GetLeveledNPC`
(11810) reads `ExtraLeveledCreature`'s first field, the original form the actor was placed from (`LvlBanditBoss`
`3DF17`), a form every game has. Measured: the guest's sweetroll pickpocketed from a placed bandit chief was owned by
`3DF17` (`guest-pickpockets-leveled-npc-stolen`). Only an owner that is itself a created form (none seen) is not sent.


## A roll's taken item (2026-11-20, IDA 1.7.104, measured)

`guest-loots-hosts-roll` failed 2 of 3: the guest's Take All of a chest the host had freshly rolled moved the gold
and none of the items ("take 1 of <item>: 1 there, 0 moved"). Measured with `inventory_entry` before and after: the
item's entry went from 1 to 0 and its roll list stayed, now with `ExtraCount` (types 46, 36), while the count read 1.

- `InventoryChanges::RemoveItem` (16059), given a roll's list (`ExtraLeveledItem`, checked by 0x140164830), lowers the
  entry by the count asked, keeps the list with a count set, and moves a copy (to the target, or freed with none).
- At its end an entry left at 0 is freed, except on a non-actor whose list was a roll's: a chest keeps the 0 entry
  and the list, which marks the leveled index rolled.
- `InventoryChanges::GetItemCount` (16108 → `TESBoundObject::GetCountDelta` 16214) is the base count plus the entry's,
  but reads an entry at 0 over no base count as **one**. So the taken item still counted: `TransferContainer` saw
  nothing taken (the guest got nothing), and the host's row said "holds 1", putting it back in the guest's chest.
- Inferred, not measured: after the cell unloads and loads, the roll's lists are gone and the 0 entry is freed, so the
  take reads right. That would be why the run on the first run's leftovers passed (its take was logged "1 moved").

`TESObjectREFR::GetContainerCount` now counts as CommonLibSSE-NG's `GetInventory` does (what the menus show): the base
count unless the entry is a roll's, plus the entry's, with no special case (`hooks/ContainerCount.h`, UnitTests
"A roll's item taken from a chest counts none, not one"). `guest-loots-hosts-roll` 3 of 3, 3 different fresh chests.
GameTests "A guest takes a fresh roll's item: it gets it and the chest is empty on every game": the fake's chest keeps
a roll's entry at 0 and counts through the same `ContainerCount` (control: with 16214's rule it never gets the item).

# 1.7.104: an actor's items as its owner's part (2026-11-19)

Read in IDA for one-simulator.md piece 3 (names and comments in the database, journal
`docs/re/journal/1.7.104/agent-piece-3-items.tsv`); measured on the duo with the harness readout `inventory_entry`.

## Removing (read)

`InventoryChanges::RemoveItem` (16059). Given a list, it takes from that list. Given none (past `LABEL_286`,
0x14022ebe0), it takes the loose count first: base container count + entry delta, minus every list's count (the
non-stackable ones summed there, the stackable ones by `InventoryEntryData::CountStackableListsPruned` 0x14022AF40).
What that does not cover it takes from the entry's lists in list order (`LABEL_408`, 0x14022f24d); on the player its
worn lists are skipped while the unworn ones cover the rest. Corrected 2026-12-04 (read in IDA, and measured: the
console's `player.removeitem` took the player's only stack, a `[Q] Bucket`); this section said a plain removal never
takes a listed stack. `SetCarriedStacks` (Bridges/ContainerItems) removes through a plain list when the loose count
runs out.

### A removal given no list, as sent (2026-12-04)

The console's `removeitem` of a base item reaches `TESObjectREFR::RemoveItem` (19689, which passes its list
unchanged to 16059) with no list (measured: `party-item-removed-by-script`, an unworn `[Q]` stack). Papyrus differs
(journal of 2026-11-23): a reference item goes from the functor (56098) to 16061, not this path; a base item goes
through 56647, which can pass a worn stack's list first (then 19689 has a list, sent as that stack). Our hook given
no list also returns to the engine at once when the holder has no inventory changes (16039), as 19689 does. Our hook used to send it as a plain `-n`, so a `[Q]` stack it took
never reached `HostPartyItems` as the party's: every other player and copy kept its mirror (the cleanup leftovers of
`party-quest-item-*`, `alias-item-guest-drops`, `alias-key-taken-guest`, and the same for a quest's script taking a
quest item). Now `HookRemoveInventoryItem` given no list reads the holder's stacks of the item before and after the
engine's removal and sends the difference (`ItemChanges::Diff`, as tempering does), each change named as the stack it
took. Tests: GameTests "A script takes the party's item from a player: nobody carries it" (the fake's `LosesItem`
takes loose first, then the lists: `FakeEngine::RemovesUnlisted`); duo `party-item-removed-by-script`.

## A base container's leveled lists (measured)

A bandit (`3DE8D`) lists three leveled lists in its base container (`37C1B`, `4F78D`, `8FFFB`, count 1 each).
`inventory_entry` on the owner: no changes entry, count 1 (16108 counts the base entry). Our
`TESObjectREFR::GetInventory` lists base entries as they are, leveled lists included, so the spawn's inventory carried
the three forms as items; the copy's `SetActorInventory` (Papyrus `RemoveAllItems`, then adds) left the base entry and
added a changes entry: count 2 on the copy. `GetContainerItems` (the harness's `container_items`) skips a base leveled
list, so it listed the copy's (a changes entry) but not the owner's: "0 (host) vs 2 (guest)". This was "A looted corpse
keeps items on the guest": the loot itself was fine. The items part leaves leveled lists out (`ReadItems`).

## Worn items on a 3D load (read)

```text
Update3DModel_Impl 39395 -> TESNPC::InitWornOn3D 24725 (npc, actor, biped, force)
  no 3D yet or force:
    TESNPC::ShouldResetWornOn3D 24384   saving loading: false only with change 0x8000020 recorded
                                         else: living (IsDead, vfunc 0x99, false) -> true; dead: no change 0x400
    or byte npc+0x242 / form 7 with nothing worn (ShouldRunDefaultWornVisitor)
  -> TESNPC::ResetWornToOutfit 418622
       InventoryChanges::UnequipAllWorn 16100   each worn list off in the changes (16067): no unequip hook
         16067: a list with ExtraCannotWear (0x3D) on a living actor is skipped: it stays worn
       the hands cleared (ActorProcess 39811-39813)
       the base's outfit (npc+0x218): InitOutfitItems if missing, AddWornOutfit
       kPlayerTeammate (boolBits +0xE8, 1 << 26): per biped slot the best armor carried (BestArmorForSlot)
       a4 and living: the best weapons carried (16088), a bow's or crossbow's ammo with it
```

`ExtraCannotWear` is the lock an equip with `forceEquip` puts on the worn list: `EquipNow` (38001) passes
`EquipData+0x21` to `Actor::AddWornItem` (38004), whose list marking sets it (`ExtraDataList::SetCannotWear`); the
console's and Papyrus's `EquipItem` set it for `abPreventRemoval`. A copy's equips (`SkyrimBridge::ActorEquipItem`)
force, so 418622 leaves what we put on a copy worn; it takes off only what the copy's own engine put on.

418622's other callers: `Actor::ResetInventory` (copies skip it, `HookResetInventory`), `Actor::InitLoadGame`,
`SetLevel`. Our hook on 418622 raises `WornResetEvent` after it: a copy wears its part again, an owner reads its items
again.

Measured on a copy with the harness's `reset_worn` (418622 called as 24725 calls it, its worn set read as it returns):

- Aela's copy lost the torch its owner wore (not in her outfit), and its hands were emptied (`state.hands` [0, 0]
  against its owner's torch and bow) while the bow's worn flag stayed. The process's hands are cleared by 418622's
  `ActorProcess` calls (39811-39813, read only as calls). So a copy's repair also checks that each hand holds the
  weapon or torch its owner wears there (`EquipmentRepair::HandsOf`; both hands for a two-hander, hand-slots.md).
- Lydia's copy kept an iron helmet her outfit lacks, and her sword: both were equipped on the copy by its repair,
  forced, so locked (above). Aela's torch was lost all the same; why a forced light comes off is not read.
- A player copy's round trip to another cell (Riverwood inn and back) kept its worn set: no strip logged.

## A copy moved to its owner's cell (measured)

`CharacterService` moving a copy to where its owner is ("not where its owner is: moved there") dropped its left hand's
spell (`copy-holds-spell-after-trip`, as copy-hand-spells.md found), and no 3D load event reached the copy's part
afterwards. The move now raises `WornResetEvent` itself, and a part that finds its copy without 3D applies once the 3D
is in (`InventoryService::m_waiting3D`); a worn set or hand that does not settle is applied again every 0.25 s for up
to 5 s (a hand spell needs the copy's process, copy-hand-spells.md).

## Queued equips (read)

`ActorEquipManager::EquipObject` (38894) -> 38929 (our `EquipHook`). With `EquipData+0x20` (`bQueueEquip`) set,
`Character::QueueOrEquipNow` (37684) queues armor, weapons, ammo, lights and spells on the middle process
(`AIProcess::QueueEquipItem`, `itemstoEquipUnequip` +0x188) unless a menu is open, a save is loading or the process is
above high; else `Character::EquipNow` (38001). `ActorEquipManager::EquipEntryQueued` (0x1406DC220: `PickUpObject`,
`DropObject`, `StartCombat`, AI packages) always queues. `AIProcess::ApplyQueuedEquips` (0x140720D90, from
`Job_Non_render_safe_AI`) drains the list through the public `EquipObject`/`UnequipObject` with `abQueueEquip` 0, so
every queued equip passes our hook again when it lands: the owner reads its items then, no timer needed.

## A worn item removed from an actor with no process: the list freed twice (2026-11-22)

Read in IDA on 1.7.104; the free and the stale use measured on the duo (`guest-ivarstead-fine-mouse-sweep`, heap
history and quarantine on, 2 of 2). Searched `reference/plugins` (EngineFixes, po3-Tweaks, PapyrusExtender): none
patches 16059, 19694 or 16067 (searched by their IDs).

```text
InventoryChanges::RemoveItem 16059, a stack that is worn (stackList = its ExtraDataList, 32 bytes)
  listDiesWithWorn = the list has 1 extra, or 2 and (a count above 1, or 0x140164840's extra, or
                     type 142 ExtraOutfitItem (0x8E): 0x14022f469, 0x1402301a7)
  owner has an AIProcess   ActorEquipManager::UnequipObject 38901
                             returns EquipData+0x24: "the list is gone" (38920 <- 38002 <- 38005 <- 16067 == 0)
  owner has none           19694: vfunc 0xA1 UnequipItem (Actor 37975), then ALWAYS returns 1
                             16059 reads 1 as "the list survived"
  survived and not listDiesWithWorn  ->  stackList kept, passed to a nested RemoveItem (0x1402304ce)
    its entry (0x14022dca8): a list with no extras is destroyed and freed

InventoryChanges::UnequipWornList 16067 (under 37975 and 38901): un-worn, the list is freed (0x140232895) when
  nothing is left on it, or when it merges into an equal list of the same entry
```

So for an owner with no process, a worn list with two or more extras that 16067 frees is used again by 16059, and
freed a second time: the 32-byte free list then hands one block to two objects. An actor has no process while
disabled (19801 frees it).

- **Measured:** the guest, as the host loaded a save: `CharacterService::OnDisconnected` -> `EnableActor` on a held
  copy we had disabled (`19E08`) -> `Enable` 19800 -> `ResetInventory` 37322 -> 19802 -> 16038 -> 19690 -> 37797 ->
  `RemoveItem` 19689 -> 16059 -> (nested) 16059 -> `ExtraDataList` extras count 12336 on the list. The list was freed
  by 16067+0x56a (from `Actor::UnequipItem` 37975) on the same thread, 0 ms before. With the quarantine the read
  hangs on the list's lock (`0xDBDBDBDB`); the list had been made by `AddWornItem` 16066 under our equip
  (`InventoryService::ApplyWorn`) 44 s earlier.
- **Read:** at 92960 and 91958 (`MovementMessagePathFailed` and `MovementMessageActivateDoor` constructors, 32
  bytes) the faulting `this` is what `MemoryManager::Allocate(32)` returned (90880), a vtable's address: a free
  block's link overwritten, so those crashes are the heap's victims, not stale pointers of their own.
  **Inferred:** that the six crashes of 2026-11-22 (bugs.md's "A guest crash through a pointer that holds a vtable",
  now removed) were all this worn list. What is measured: one free and a stale read under the quarantine, and one
  crash of the same shape from this path with the hook off (below), with no second free recorded.
- **Measured, then read:** the list held three extras, `[142 outfit item, 22 worn, 61 cannot wear]`, beside an
  unworn `[142]` list of the same item (copy `19E08`, item `1BE1A`; a log line at 37975, 3 of 3 runs hung). 16059
  counts three and expects it to survive. The unequip strips `ExtraCannotWear` first (38920 at `0x1406de0ca`,
  `ExtraDataList__SetCannotWear` off), 16067 takes the worn extra, and the `[142]` left merges into its twin: freed.
  The copy's `ExtraCannotWear` is ours: our equip of a copy's worn set forces it (16066's `forceEquip`).
- **Not run:** a plain game. The path has no code of ours, but needs a disabled actor, a worn stack marked cannot
  wear (a script's `EquipItem` with `abPreventRemoval`) with an equal unworn twin, and an inventory reset; the
  vanilla stand-in has no heap tools to show it.
- **Measured 2026-11-22, the hook off** (`held_copy_shown_again_frees_no_list_twice`, heap history on, 1 of 1): the
  guest crashed 2 s after the disconnect in `NiObject`'s constructor (70199) writing `[rcx+8]`, rcx a vtable's
  address: the vtable crashes' shape, from this path alone. No `DOUBLE FREE` was counted. Inferred: the freed block
  was allocated again between the unequip and the nested call (the unequip's events and messages allocate), so the
  second free took a live object's block from under its owner (both frees go through 36098, the sized delete behind
  the thunk `0x1415A743C`, and 68117). With the quarantine the block is not reused and the read hangs instead.
- **Read:** an actor's enable is the way in. `Enable` 19800 (at `0x1402f293d`) calls `ResetInventory` (vfunc 0x8A,
  37322 -> 19802 -> 16038 -> `RemoveOutfitItems` 19690) before it makes the new AIProcess, so every worn outfit item
  of an actor being enabled goes through the no-process branch: a held copy shown again, in a session or at its end.
- **Read:** 19694 has a second caller in 16059 (`0x14022f49b`), where its 1 means "unequipped, go on"; a 0 there
  skips the removal. So its answer is left alone.

**The fix** (`engine/FreedWornList.h`, `TESObjectREFR.cpp`): `HookUnequipForRemove` (19694) looks, after the engine's
call, whether the item's entry still holds the list, and remembers one that is gone (per thread) until the
`RemoveItem` it ran in returns; `HookRemoveFromInventory` (16059) passes no list in its place to each nested call
(16059 makes up to two with the same list: `0x14022f51d`, `0x1402305e0`). Tests: UnitTests
`[freed-worn-list]`; GameTests "A held copy wearing its outfit beside a twin is shown again: no worn list is freed
twice" (the fake's `EnableActor` counts the second free); the duo: `held_copy_shown_again_frees_no_list_twice` (it
boots the games with the heap history itself, then the host disables and enables Wilhelm, which the guest's own
reference follows).

- `ObjectReference.Delete` 56154 frees nothing itself: `SetDelete`, `Set3D(null)` (inline under the reference's
  lock 12358, or task 24 through 36943), then a `DeleteFunctor` after the frame's render -> `GarbageCollector::Add`
  36459 -> `Job_Garbage` (36479). No free of it showed in either run.

## UnequipAll's walk follows a node its unequip freed (2026-11-27)

Read in IDA on 1.7.104; the free and the stale read measured on the duo (the six mount scenarios, heap history and
quarantine on, the guest). Searched `reference/plugins` for 38899 and 16096: EngineFixes names 38899 for its null
process fix only; nothing patches the walk.

```text
ActorEquipManager::UnequipAll 38899
  InventoryChanges::VisitWornItems 16096 with UnequipAllVisitor
    for each node of the changes' entry list (BSSimpleList<InventoryEntryData*>)
      next = node->next                       taken BEFORE the visit (0x14023734b)
      a worn list: visitor -> UnequipObject 38901 -> 38934 -> 38920 -> 38002 -> 38005
        -> InventoryChanges::UnequipWornList 16067
             the list loses its worn extra; an empty list is freed
             an entry left with no list and count delta 0 (a base container's item) leaves the entry list
               the head:  the next node's item and link are copied in, the NEXT node is freed (0x1402329a3, 16180)
               elsewhere: its own node is unlinked and freed (the walk is past it)
      node = next                              the freed node when the head's entry left
```

So unequipping everything on an actor whose first changes entry is a worn base-container item, with a second entry
after it, reads a freed 16-byte node; not quarantined, that block is the busiest size there is (our equips' own
`AddWornItem` 16066 nodes), and the walk goes on through whatever took it, unequipping what it finds there.

- **Measured** (crash `07-02-09`, travel move applied): the guest stopped on `0xDBDB...` at 16096+0x45 under
  `SkyrimBridge::ActorResetEquipment` (`InventoryService::ApplyWorn`, "Equipment reconcile 1348C: reset worn set",
  Faendal's copy as its 3D loaded, 11 s after the party arrived at Riverwood's cell 9732). The node was allocated by `AddWornItem` 16066 under our equip of that copy
  10 s before and freed by 16067 (from 38934) 17 ms before, on the same thread, inside the same `UnequipAll`.
- **Read:** the reconcile resets a copy whose hands hold less than its worn set: Faendal's copy did on every Riverwood
  arrival in both crash logs of 2026-11-27 (7 s and 9 s before the crashes).
- **Inferred, not measured:** that the two crashes of 2026-11-27 (a `Character` whose vtable read as a heap pointer and
  then as a `Character` again, and a copy's base `TESNPC` with a null vtable) are this walk's victims: a walk through a
  reused node can free blocks that are not its own, and a block freed twice is handed to two objects, the shape of
  [the worn list freed twice](#a-worn-item-removed-from-an-actor-with-no-process-the-list-freed-twice-2026-11-22).

**The fix** (`hooks/WornStacks.h`, `EquipManager::UnequipAll`): the worn stacks are read first, and each is found
again by address in a fresh walk before `UnequipObject` 38901 takes it (the visitor's slots and counts: 23607/23608,
an ammo entry's delta); 38899 then runs with nothing worn for its walk, for the hands' spells. UnitTests
`[worn-stacks]` model 16067's head removal: the engine's walk reads the freed node, ours does not.

**The engine's own callers (2026-11-28).** That fix covered our calls only. 38899 has two engine callers that went
straight to the walk: the console's `UnequipAll` (22352, `player.unequipall`) and Papyrus `Actor.UnequipAll`. The
guest crashed in `guest_keeps_own_state_on_reload`'s cleanup, its console `player.unequipall` after the party reload
and rejoin: `0xDBDB...` at 16096+0x45 under 22352 -> 38899, the same freed next node. Nothing frees the player's worn
list across the reload. Measured (heap history, 2026-11-28, 1 of 1): the 16-byte node and its 24-byte entry were made
by `RemoveItem` 16059 under our join apply (`SetActorInventory` -> `SetInventory` -> `RemoveAllItems`), 2.5 s before;
they were freed by 16067 -> 16180 under `UnequipAllVisitor` (38942) inside the walk, 9 ms before the read. So our
apply leaves a worn base-container entry with no count delta at the list's head, and the walk's first unequip takes it. The runner's "still queued after 10s" was the game dead before it answered; the
console wait now checks for a crash log. So 38899 itself is hooked (`UnequipAllHook`): the worn stacks go one at a
time through `UnequipObject` 38901 as `UnequipAllVisitor` (38942) calls it (the visitor's slots and counts, play
sound, no overrides of ours), then the real 38899 runs with nothing worn, for the hands' spells.
`EquipManager::UnequipAll` only adds our equip override around it. EngineFixes' null-process fix patches calls
inside 38899 (+0x6C, +0x9C), not its entry, so the two hooks do not meet.

## An alias-held item leaving a container (2026-11-23, IDA 1.7.104, read)

The Golden Claw (playtest 2026-11-22, item 15). MS13's `GoldenClaw` alias (11) creates `MS13GoldenClaw` (39647) **in**
Arvel's inventory (ESM: `ALCO 39647`, `ALCA 0x80000001`, the quest-object flag): the alias holds a created reference
(`FF000D80` in the duo's save, harness `quest`) that lives in Arvel's inventory. Measured (`stack_extras`): its list
holds the alias (136) and the reference's handle (28), and no unique id. So the reference's handle (16149's event
+0x10) is this item's path to its script; the unique id's, below, is read but not what these items use. Its script (`MS13GoldenClawScript`) sets stage 40 on
`OnContainerChanged` when the new container is `Game.GetPlayer()`. 189 Skyrim.esm aliases are made this way (131
quest objects), MQ103's Dragonstone in the barrow's boss among them.

```text
an inventory item's VM handle = (uid << 32) | container FormID | 1<<48     SkyrimVM__InventoryItemHandle 0x1409BA460
RemoveItem 16059 with a target (apMoveToRef)
  -> InventoryChanges__AddListFrom 16053 (0x14022C310, read): the list moves whole (alias with it)
     a list holding a unique id (extra 0x9F) gets one in the new container (SetUniqueID 16147 ->
       TESUniqueIDChangeEvent; VM sink 54003 remaps the handle); a list without one keeps none
     SendContainerChangedEvent 16149 {old, new = target, item, count, ref, uid}
       VM sink 53966: OnContainerChanged to the item's reference (event +0x10) and to its uid's handle -> the alias's script
RemoveItem 16059 with no target
  -> InventoryChanges__SendRemovedToNowhereEvents 16065 (0x1402310F0, read)
     TESContainerChangedEvent {old, new = 0, ref, uid = 0}: the script hears new = None
     only if the list holds a uid: it is cleared -> TESUniqueIDChangeEvent {.., 0, 0}: sink 54003 unbinds that handle
     the list (and its alias instance) is freed
```

So `HostEngine::TransferContainer` (no target since 2026-11-19, above) ended an alias-held item's quest role when a
guest took it: its script heard the claw leave for no container (the event's new container is 0), and the guest kept a
plain claw as its own loot. The claw's list holds no unique id (measured), so 54003's unbinding is not shown for it: only
the empty destination is. Measured 2026-11-23 (`golden-claw-guest` (now `golden-claw-party-tag`), from `LateOutsideHelgen`): "a list found", MS13
stayed at 30 on both games. The host's own take moves the list to its player (the target path) and runs as vanilla.

The fix (`HostEngine::MoveAliasStack`): a guest's take of a stack whose list holds `ExtraAliasInstanceArray` (0x88)
gives 16059 a target, the host's player, where the party holds it (`shared-items.md`). Measured: MS13 reached 40 on
both games, the claw moved to `14`. An intermediate version sent a non-quest-object alias item (Arvel's journal) to the
taker's copy instead; the journal's rows and the copy measurements of that day are from it, and the shared-items plan
replaced it. Arvel's web package ghosts him
(`PF_MS13ArvelWebForcegreetPack` `setGhost()`): the scenario clears it before the kill. A kill move was not tried.

## A quest object's party tag (2026-11-27, IDA 1.7.104, read and measured)

The Golden Claw (measured) and the Dragonstone (inferred: MQ103's alias creates it the same way, above) showed no
`[P]` on their holder (the host's player, which every route gives a
quest object to: `MoveAliasStack`, `TakeQuestObject`, its own pickup), while the other players' copies read
"[P] Golden Claw".

```text
StandardItemData::GetName 51803 (0x14093FD20, read): its InventoryEntryData (+0x8)
  -> InventoryEntryData::GetName 16018 (0x140229670, read)
  the stack's first list: its ExtraTextDisplayData (0x99) -> ExtraTextDisplayData::GetDisplayName 12768
  none (and temper 1.0) -> TESForm's name
ExtraDataList::HasQuestObjectAlias 12052 (0x140172D30, read)
  the aliases of the list's reference (handle 0x1C) unless deleted, else the list's own 0x88
```

Measured (`stack_extras`, `golden-claw-party-tag`): the holder's claw list holds 136 and 28, no 153; that the menu
then shows the form's name is read from 16018, not seen (`item_stacks` reads the custom name we set). `TagStackInPlace`
skipped a quest object's list, and `InventoryService` asked no rename for a quest item. Now the host's arrival tags it
in place, and a quest object held from the save is tagged when the party's items arrive (`NotifyPartyItems`). An alias
list takes the tag only unnamed or named as the tag's own name (`PartyItems::TagsAliasStack`), never one tagged
already. `SetCustomName` refuses a list whose name an alias's display name gives: that one keeps it, and nothing else
is tagged in its place. It is never replaced, as a plain stack is: a new list would lose the alias.

## What the story hears and counts of a player's items (2026-11-23, IDA 1.7.104, read)

For the party's one pack (the story hears, counts and takes the party's items as the player's): where the engine's
quest scripts and conditions meet a player's inventory, and what a guest's copy on the host does there.

```text
a copy's items change on the host (InventoryService::ApplyItems -> SetCarriedStacks / SetContainerCount)
  engine add (19708 -> 19688) / remove (16059): TESContainerChangedEvent 16149 is sent (ScopedInventoryOverride
  silences only our hooks)
  VM sink 53966: OnItemAdded / OnItemRemoved to the container's handle (its filter checked), then RelayEvent 54033
    -> each quest alias holding that reference (TESObjectREFR__HasAliases 19655 / VisitAliases 19656), each
       effect on an actor
  a copy is in no alias: a player alias (it holds 0x14) never hears a guest's items

counts the story asks
  condition GetItemCount 21435 (dialogue, objectives, packages): the subject's InventoryChanges::GetItemCount 16108
  Papyrus GetItemCount 56173 -> 0x140A56FA0: 16108 for an item or each form list entry; a reference: 1 when it
    lies in this container; a keyword: GetItemCountByKeyword 0x140239750
  16108's other callers are the engine's own (ammo, worn marks, lockpicks through PlayerCharacter::GetItemCount)
```

A copy's alias stack (a guest's take of a non-quest-object alias item, `MoveAliasStack`) reads as plain to
`SetCarriedStacks` (its `ReadStack` sees no extra data of ours): kept while the owner's count matches, removed to
nowhere (its alias with it) when the owner's items part holds fewer. Measured 2026-11-23 by the list's extras: the
journal on the guest's copy holds 136 and 28. A quest's fill id proves nothing here: it read `FF000D81` after the
stack was gone too.

A guest's drop (measured the same day): the host made a new journal (`FF000A43`), and the copy's own went to nowhere.
`Actor::DropObject` (37520) removes with `kDropping`, the item's own list and a place; `HostEngine::DropAliasItem`
does that on the copy, and `FF000D81` itself lies in the world again (our creation watch sees it: announcing it too
sent create, delete, create). A later pickup goes into the taker's copy (`TakeAliasItem`,
`Actor::PickUpObject` 37521), its list 136 and 28 again.

A drop's place (read): with no reference to bring back, `InventoryChanges__PlaceDropped` 16062 `0x140230E10` makes one at
the position given, always in the dropper's parent cell and worldspace.

A quest item can come back as the same reference (measured 2026-12-20, `alias-item-guest-drops` 074100). On the host the
bucket was `FF00082D`, handle `10FF29`, on the floor, picked up, and again after `DropAlias`. The guest's had a new
handle each time, and its form number again. So a drop out of a bag ends the name its reference had before
(`sync/inventory/DropTypes.h`). Before that, the host refused its own second drop and the item lay in its world alone.

A script's removal: papyrus RemoveItem 56218 queues `RemoveItemFunctor`, run at `0x140A418E0` (vtable slot 1; 56095
is the AddItem functor's). A base item goes through 56647, which clamps an actor's count with
`GetItemCountImpl` `0x140A56FA0`: the party's count must hook only the Papyrus entry 56173, never that body.

## Party items (decided 2026-12-02)

A party item is one that belongs to the save's world, not to a character. Only an item a quest alias holds ("A player's
drop a quest takes", below, the one exception) is the party's: the host's player holds the real stack (aliases and all) and
every other player and copy a mirror named
`[Q] <name>`. A key or the story's gift (a quest's script's `AddItem` / `EquipItem`) is copied: every other player
gets its own plain copy (`NotifyItemGift`; a key only if it has none). Everything else is its finder's own; gold has
its own path. A player who joins later gets no earlier gift.

```text
an item arrives on a player (PartyItems::KindOf, decided on the host)
  a quest alias holds it (not only a drop's quest), or a quest object -> Party: real stack on 0x14, [Q] mirrors
  a key (KEYM) or StoryGiven                                         -> Copy: NotifyItemGift to every game
                                                                        but the finder's, chat "found ... for the party"
  otherwise                                                          -> Own
each game, OnNotifyItemGift: its own player gets it silently (key: only if none), worn if the story dressed the
  finder; its items part carries it to its copies
```

### A guest's sale of a party item (2026-12-04, IDA 1.7.104, read)

`BarterMenu__ItemSelect` (50951, 0x1409014E0, ours; registered by 50947) sells through the player's `RemoveItem`
(vfunc +0x2B0, 19689) with reason 2, the stack's own list, and as target the merchant's vendor chest (its faction
+0x168, the faction's +0xD0) when it has one, else the merchant; then the merchant's gold moves through 13771
(0x1401C2590; a purchase moves the item through it too). Our hook on 19689 puts that target in the event
(`InventoryChangeEvent::MovedWith`), and a guest names an actor target in its request (`MovedWithActor`). The host's player holds the real stack, so a guest's sale used to only lower the party's
count: no merchant on the host held the sword to buy back (`party-item-sold-guest`).

```text
guest: BarterMenu__ItemSelect -> 19689(player, "[Q] Iron Sword", reason 2, list, target)
  -> InventoryChangesRequest { -1, MovedWithActor = the merchant's session id (or a vendor chest's id) }
host: HostPartyItems::Change -> PutWhereMoved (a host's NPC or a world object, not a player)
  -> HostEngine::TransferContainer's party put: the host's player's real stack moved there, alias and all
  -> NotifyPartyItem: every player's mirror gone; the merchant's copy follows by its reconcile
```

- Only an actor target is put: a world container (a vendor chest) reports its own change (`GuestWorldState`,
  `ContainerChangeRequest`, the mirror stack with it), and a put as well would leave two there.
- Not for a host script moving a guest copy's mirror (the host's engine moved it already), nor to a player (a give:
  the count only).
- The put moves one list at a time until nothing more moves; what the merchant did not take (gone, unloaded) stays
  the party's, and the seller's mirror comes back with the count.

GameTests "A guest sells the party's item to a merchant", HostAuthorityTests "A guest sells the party's item".

### A guest buying back a party item (2026-12-05, IDA 1.7.104, read)

A purchase (13771, 0x1401C2590) walks barter's stock entry for the item; for each list it reads the list's original
holder (the merchant, or its vendor chest) and calls that holder's `RemoveItem` (+0x2B0, 0x1401c2814) with reason 2,
the list, and the player as target. 16059 moving to a target calls the target's `AddObjectToContainer` (+0x2D0) with
the owner as its from-reference (0x14022f1a0; `a1[1]` stored at 0x14022f18b). Our add hooks (37525 and 19688) pass
that to the event (`InventoryChangeEvent::MovedWith`), and a guest names an actor source in its arrival
(`MovedWithActor`).

```text
guest: 13771 -> merchant copy's 19689(item, reason 2, list, target player) -> player's 37525(..., from = the copy)
  -> InventoryChangesRequest { +1 "[Q] Iron Sword", MovedWithActor = the merchant's session id }
host: HostPartyItems::Change -> TookWhereMoved (a host's NPC, not a player)
  -> HostEngine::TransferContainer's take: an alias's stack moves to the host's player (MoveAliasStack), else it
     only leaves the merchant and the host's player gets one (AddPartyItem)
```

Without it the merchant copy's removal was ignored (a copy's items are its owner's) and the host only added one to
its player, the sold sword staying on its merchant: two. GameTests "A guest sells the party's item", section "the
seller buys it back"; HostAuthorityTests "A guest buys the party's item back"; duo `party-item-bought-back-guest`.

## A player's drop a quest takes (2026-12-06, IDA 1.7.104, read; Skyrim.esm and the DLCs, scanned)

An alias on an item makes it the party's, with one exception: a player's own drop that a quest started by the drop
takes. Such an alias is filled from the story event (`fillType` 3) of a quest whose event is `REMP`
(Remove-From-Player); the item stays whoever's it was (`PartyItems::AliasBrings`). A quest object always is the
party's, and a party item dropped keeps its own quest's alias beside the drop quest's, so it stays the party's.

```text
BGSBaseAlias::fillType (+0x20, word), as BGSRefAlias::Load 24013 sets it (read; matches CommonLibSSE-NG FILL_TYPE)
  0 conditions   1 forced (ALFR, or no fill and no conditions: a script's ForceRefTo)   2 from a location alias
  3 from the story event (ALFE)   4 created (ALCO)   5 external   6 unique actor   7 near alias
TESQuest +0xE0: the start event as CommonLibSSE-NG's QuestEvent index, -1 none (read live: WIRemoveItem02 holds 8,
  kPlayerRemoveItem; TESQuest::Load 0x1403CE9D0 reads ENAM's code there, converted after)
ExtraDataList::AliasHold: the stack's ExtraAliasInstanceArray walked under its lock: Party if any alias makes it so
```

Seen 2026-12-05 (`guest-theft-bounty-message`, 2 of 13): the host's drop beside a bystander started `WIRemoveItem02`
(`18965`; story manager node `18967`, gated by `WIEventChance` 30, `WINextRemoveItem` and `WIEventsEnabled`; its
`Bystander` needs a voice in `WIRemoveItem02VoiceTypes`, Orgnar's), whose `Item` alias took the dropped reference; the
guest's pickup made a plain iron dagger the party's. Now it is the guest's own: the host deletes the reference as any
loot's (`HostItems::Grant`), its alias with it.

Seen 2026-12-06 (duo): left lying, Orgnar picks the dagger up and the quest's script hands it to the host's player
about 12 s after the drop, the alias still on its stack; as a script's add it was the story's gift, and the guest got
a copy. A stack only a drop's quest holds is no gift (`ExtraDataList::HeldOnlyByDropQuest` at the add hooks).

Scanned (2,274 quests, 14,514 reference aliases): the vanilla quests started by `REMP` are `WIRemoveItem01` to `05`;
01, 02, 03 and 05 take the drop in an `Item` alias.

Flows: `dropped-item-guest-takes`, `dropped-item-handed-back`. They load the baseline save first: a drop quest that ran
waits 288 game hours (its node's reset).

## A guest's items heard by the player's aliases (2026-12-02, IDA 1.7.104, read)

A collect quest counts with a script on a player alias: `AddInventoryEventFilter(form)` and `OnItemAdded` /
`OnItemRemoved`. Those reach only aliases holding the reference that changed (RelayEvent 54033, above), so a guest's
pickup was never heard. The host now raises the event for a guest's own item change on each of its player's aliases
whose filter names the item, run for that guest (`GuestScripts::ScopedCause`: the queued call's stack is tagged with
the guest (104943 / 104848, `papyrus-guest-scripts.md`) and our `Game.GetPlayer` hook (55618) returns the guest's character,
which carries the guest's items).

```text
the host's game applies a guest's character's items part to its copy (InventoryService::ApplyItems, the count changed)
  -> HostEngine::HearItemChange(copy, item, change) -> ItemEvents::RaiseOnPlayerAliases
       0x14's ExtraAliasInstanceArray (its read lock, as 12720 walks it): each instance's alias at +0x08
       handle = IObjectHandlePolicy::GetHandleForObject(140 BGSRefAlias, alias)        as 54030
       MatchesFilter 54076 ({-, no item, no ref, vm}, handle) true -> no filter: skipped
       MatchesFilter 54076 ({-, item, no ref, vm}, handle) false   -> not watched: skipped
       IVirtualMachine::SendEvent (104800, slot 0x24)(handle, "OnItemAdded"/"OnItemRemoved",
         ContainerEventArguments{vtable 217189, item, count, no ref, no container, vm})
```

Read in IDA (1.7.104):

- `MatchesFilter` 54076 reads only the filter's item (+0x08), reference (+0x10) and `SkyrimVM*` (+0x18), never its
  vtable. It looks the handle up in the VM's map (lock `SkyrimVM+0x8950`, map `+0x8958`; CommonLibSSE-NG says 0x8960 /
  0x8968). With no entry it returns true: an alias with no filter hears every item. With an entry it asks
  `InventoryEventFilterLists::Matches` 54072, which returns false for no item and no reference. So the two calls
  above tell "no filter" from "filter without this item" without our code reading the map's offsets.
- Filters: added by 53950, removed by 53951 (the entry erased once empty) and 53952 (all), dropped for the quest's and
  its aliases' handles when the quest stops (53706 -> 53953; 53706 as the quest start/stop sink is inferred from its
  event type and fields), loaded by 54056. Not read: the save side, and whether
  `Clear` / `ForceRefTo` on an alias touches its filter.
- `ContainerEventArguments::operator()` 54238 (vtable 217189 slot 1) packs `akBaseItem`, `aiItemCount`,
  `akItemReference`, `akSourceContainer`. `SendEvent` calls each bound script's slot 0x27 with them before it returns,
  so arguments on the caller's stack are safe (the engine's own are).
- 1.6.1170: the IDs resolve through the Address Library (54076 at 0x1409D0A20, 217189 at 0x141912C50); not read in
  its IDA database. Our code reads no `SkyrimVM` offset for this.

Measured 2026-12-02 on Ingun's `FreeformRiften04` (`FFR04PlayerScript` filters Nightshade, Deathbell, Nirnroot; from
stage 20 it sets `FFR04NightshadeCount` (0xFE699) to `Game.GetPlayer().GetItemCount`): the guest's pickup set the
host's global to the guest's count (scenario `guest-items-reach-quest-count`): the handler's `GetItemCount` (Papyrus
56173 -> 16108, read) counted the copy. Measured on a build that raised the event at the guest's request, ~30 ms before
the copy held the items; it is now raised once the copy holds them (GameTests `[item-events]` checks the count the
handler reads). The global is the quest's one: the last player to pick up sets it. A guest who leaves raises
no event (its copy's removal is no item change): the count stays the guest's until the next watched pickup or removal
recounts (accepted 2026-12-02).

Unfiltered scripts (about 12 vanilla, `TGRNTPlayer`, `MS12bPlayerScript`...) hear no guest's items: forwarding every
item to them would run their handlers for things they never asked about. A script that counts through a stored
`PlayerRef` property or its alias's reference instead of `Game.GetPlayer()` still counts the host's player.

## A script's EquipItem (2026-11-23, IDA 1.7.104, read)

Found by Alternate Start's start choices, which dress the player with `Player.EquipItem(ClothesFine...)` from the
quest `ARTHLALRumorsOfWarQuest`'s stage fragments (its Papyrus sources, in the mod's BSA), as vanilla MQ101 does with
the prisoner clothes and DA15 with Pelagius's fine clothes.

| ID | Name | What |
|---|---|---|
| 54661 | `papyrus::Actor::EquipItem` | `(vm, stackId, actor, item, abPreventRemoval, abSilent)`. Not queued: unlike `AddItem` (56349) it runs in the native. An item the actor holds (16133 builds its entry) is equipped, or only marked cannot-wear when already worn. One it lacks is added with 16053 (count 1, no extra list), then equipped by `ActorEquipManager` (38894); the player gets "X equipped." unless `abSilent` |
| 16133 | `InventoryChanges__MakeEntryFor` | `(changes, object, ...)`: a fresh entry of the changes' stacks merged with the base container's count; null when neither holds it. The caller frees it |
| 16053 | `InventoryChanges__AddListFrom` | the add itself: never through `AddObjectToContainer` (19708) or `Actor`'s add, so our add hooks never see it |

Two branches matter (read): an actor with no inventory changes yet (16039 finds none) skips 16133 and the add and goes
straight to the equip, so our count reads the changes without creating them (not 16040, which would send the native
down the add branch). And the equip is queued (`bQueueEquip` 1 at `0x140A0016F`; queued equips: "Queued equips"),
so the arrival is reported unworn and the worn state reaches copies through the equip when it lands.

So an item a script equips into being raised no `InventoryChangeEvent`: the story's clothes stayed the host's own,
never a party item. Our hook on 54661 compares the actor's count before and after the native and reports an added
item (`ScriptEquips::Arrival`): the story's when the native's caller is a quest's script (`GuestScripts::StoryCalling`,
the caller frame's handle as for `AddItem`), and then worn by the story (`InventoryChangesRequest::Wear`,
`NotifyPartyItem::Wear`): every game's player puts its party copy on (`InventoryService::WearPartyItem`): that
stack's own list through 38894 with `abForceEquip` off (`IFormBridge::ActorWearStack`), as the script's default
`abPreventRemoval`, so no `ExtraCannotWear` keeps the player in it ("Worn on add").
Measured on the duo with USSEP and Alternate Start (`quest-dresses-every-player`): before, the host wore 86991,
86993 and CEE84 and the guest's own player none of them.

## What a join's inventory apply leaves on the player (2026-12-02, IDA 1.7.104, read)

A joining guest's `Actor::SetActorInventory` empties the loaded save's player with the Papyrus native
`RemoveAllItems`, then adds the record's items. The native drops its third argument:

```text
papyrus::ObjectReference::RemoveAllItems 56215 (0x140A480D0, read)
  -> InventoryChanges::RemoveAllItems 441567 (ref, akTransferTo, 0, abKeepOwnership, 0)
     abRemoveQuestItems is never passed
  pass 1: 441568 InventoryChanges__RemoveAllItems_BaseContainer, the base container's items
          (a list with ExtraLeveledItem 0x2E skipped: 11701)
  pass 2: 441570 InventoryChanges__RemoveAllItems_Changes, the changes' entries
          the player's quest object (InventoryEntryData::IsQuestObject 16005) is skipped unless the target takes it
          the target takes it (16014 InventoryEntryData__TargetTakesQuestObject, 0x1402292F0, read): the target's own
          ExtraAliasInstanceArray (0x88, found by 12045 ExtraDataList__GetAliasInstanceArray) has a quest-object
          alias (flag 4) of the same quest as the stack's
```

So a guest's player keeps the host's save's quest objects through the apply (read, not measured), whatever
the record holds; `InventoryService::OnNotifyPartyItems` tags them in place. A record's own quest items never
matter there: a record holds none (`PartyItems::OwnItem`, save-game.md "Characters: as built"). The apply's adds run under
`ScopedInventoryOverride`, which our hook on `Actor::AddObjectToContainer` (37525, `ReportAdd`) skips, so no item the
record brings is an arrival (read in our code).

Since 2026-12-02 the apply (`JoinBridge::ApplyItems`) no longer calls `RemoveAllItems` (read in our code, the engine
calls named as read before):

```text
each stack of the save's player
  own (PartyItems::OwnItem)   -> removed by its own list: InventoryChanges::RemoveItem 16059
                                 (TESObjectREFR::AddOrRemoveItem; a named stack it cannot find is
                                 kept and logged, never another stack of that base)
  the world's, worn           -> ActorEquipManager::UnequipObject 38901, its hand's slot
each own stack of the record  -> added (37525)
each world stack it wore      -> ActorEquipManager::EquipObject 38894 on that same named stack, in
                                 its hand (PlayerRecord::Worn::Left); a plain stack of that base is not it
```

So a record carries no key: a key found with another host stays with that world. Checked in GameTests
(`join_flows.cpp`, "carries that host's party items"), not measured on the duo.

## Gold: income shared, a spend its spender's (2026-12-02, IDA 1.7.104, read)

This section describes the December 2 model. For current tests, a console grant changes only the
recipient's purse. [Story rewards](../../requirements/party/the-partys.md) reach every player,
and [party payments](../../requirements/party/party-payment.md) split story charges among them.

Under the original model, gold any player gains, every player gains; a spend (training, a purchase, a
fine, a hire fee) comes only out of the spender's gold. Each player's gold is its own Gold001 (0xF), kept in its
character (the host's save's record for a guest), and its copies carry it as any other item of its items part.

The training payment, read in IDA (1.7.104, journal `agent-shared-purse-income-only`):

| ID | Name (ours where no community name) | What |
|---|---|---|
| 52667 | `TrainingMenu::Train` | Checks `Actor::GetGoldAmount` (37527) of the player against `TrainingMenu::GetCost`, then pays the trainer with 37511 and raises the skill |
| 37511 | `TESObjectREFR::PayGoldToContainer` | `(this, paidTo, gold)`: this's `InventoryChanges` into 16117. Our `HookPayGold` (CrimeBridge) swaps the payer for a guest's fine |
| 16117 | `InventoryChanges::PayGold` | Finds the Gold001 entry (`TESForm::IsGold`, the container's first, else the changes' list), shows the HUD notice for the player (51636), then `InventoryChanges::RemoveItem` (16059) with reason 4 and `paidTo` as the move-to reference |
| 51636 | `ShowItemChangeMessage` | `(item, count, added, sound, name)`: "Gold (40) removed"; what `UiService::OnPartyGold` asks of the HUD for a change no engine showed here |

So training's payment is a negative gold change on the payer at our 16059 hook (`SendRemoval`); read here for 52667
only. The other paths are our existing hooks' coverage, not read again for gold (inferred from their code): removals
through `TESObjectREFR::RemoveItem` (19689, which reports and keeps its nested 16059 quiet), adds through 19708 and
37525, a pickup through 37521, a direct add through 19688. A guest's container take or put of gold is asked of the
host (`HostItems::OnContainerTransfer`), which builds the change from the transfer's result. Each becomes an
`InventoryChangeEvent` → `InventoryChangesRequest` to the host. Measured in Skyrim 2026-12-02: training, Brenuin's
coin, Hulda's rent and a guest's fine take only the payer's gold; a chest take and a host script's reward on the
guest's copy reach both players (the scenarios below). The host's rule
(`HostPartyItems::Change`, the gold branch) only tells the games that do not have it yet, with `NotifyPartyGold`
(`Added`), which each applies silently to its own player and shows on its HUD:

1. A player's own gain (its game sent it): every other game gains it.
2. A player's own spend: nobody else; its copies follow its items part.
3. A host script's gain on a guest's copy (a quest reward, a container take the host moved): every game, the guest's
   own included (only the host's copy of that guest has it yet).
4. A host script's spend on a guest's copy (Brenuin's coin, a room's rent, a guest's fine through 37511's swapped
   payer): that guest's game only.

A silent add raises no event, so the receiver touches its player: its items part takes the new gold to its copies.
A guest's own change is also applied at once to the host's copy of it (`HostItemsGame::AddCopyGold`): the host's
engine judges a fine (40641 against the copy's count, `CrimeBridge::Judge`) or a line's gold condition on that copy,
which must not wait for the items part.
A joining guest keeps its own gold (its record's); nothing is sent for gold at a join. Before 2026-12-02 the host's
player's gold was one purse that every player and copy carried (`progress.md`, item 17).
GameTests `[purse]`, HostAuthorityTests `[Purse]`; Skyrim `income-shared-spend-own`, `dialogue-picker-trains`,
`dialogue-options-are-the-hosts`, `dialogue-pick-says-the-hosts-line`, `guest-pays-party-fine`, `chest-take-all`.

## A host's emptied chest on a guest's untouched one (2026-12-06, IDA 1.7.104, read; measured on the duo)

`TESObjectREFR::RemoveItem` (19689, read) gets the reference's inventory changes through 16039, which makes none, and
returns at once without them: nothing is removed and nothing recorded. A container reference has changes only once
something made them: 16040 (`MakeInventoryChanges`, read: an empty list, nothing rolled or added), an add, or
`InitInventoryIfRequired` (16038, read), which makes them only for leveled base entries or an actor. So a chest
untouched since the game loaded ignores every removal (19689's path). The console's `removeallitems` on the host's
untouched chest also changed nothing (measured once; its own entry point not read).

Measured: the guest restarted, joined and loaded QASmoke; the cell's state carried the host's empty test-room chest
`C2CE8` (taken by `guest-container-theft-is-stolen`). The guest logged a removal of each item, and its chest still
held them all (`names-in-every-case`'s end comparison). `SetContainerCount` now makes the changes (16040) before it
removes.

## A worn item that stays worn through a removal (2026-12-11, IDA 1.7.104, read)

- `ActorEquipManager` 38934's only caller is `UnequipObject` 38901, which ignores what it returns and answers
  `EquipData`+0x24. `InventoryChanges::RemoveItem` (16059), given a worn extra list on an actor with a process,
  unequips through 38901 (`0x140230287`) and then compares the entry's worn lists with those before (`0x140230359`,
  `0x1402303A0`): unchanged, it removes nothing and returns.
- `InventoryChanges::RemoveAllItems` (441567) walks the base container's items (441568) by asking for the head of an
  entry's extra lists again and again through 441569, which with more than one list in the entry hands the head back
  with no count test. A worn head list that stays worn, with another list behind it, is asked for without end. The
  changes pass (441570, 441571) counts down and ends. So a refused unequip makes 16059 a no-op, and only that one
  walk endless.

## Adds and removes that skip the usual entry points (2026-12-11, IDA 1.7.104, read)

- The alchemy menu's craft (51354, from 51377) gives the made potion or poison (`BGSCreatedObjectManager`) to the
  player straight through `TESObjectREFR::AddToInventoryChanges` 19688 (`0x14091FC7A`), not through
  `Actor::AddObjectToContainer` 37525. 19688's callers: 37525, 51354, `0x1401EE5B0` and `0x14023BEE0` (not read).
- `Actor::TrapSoul` (38818): a gem the soul fills exactly, with a filled form of its own (`TESSoulGem`+0x100), is
  swapped on the inventory changes themselves: the filled form added (16053) and the empty gem removed with
  `InventoryChanges::RemoveItem` 16059, neither through 37525 or `TESObjectREFR::RemoveItem` 19689. Any other gem
  keeps its entry and gets the soul written on it.

## Equipping an item the actor does not carry (2026-12-11, IDA 1.7.104, read)

`ActorEquipManager::EquipObject` (38894) does not ask whether the actor carries the item: it fills `EquipData` and
calls 38929. 38929 puts an item that has an equip slot into the process's hands (`ActorProcess::AddEquippedObject`)
when the actor has a process, then `Character::MarkEquippedWorn` (38001) counts the item
(`InventoryChanges::GetItemCount`, `0x1406B2711`) and returns at 0: nothing is marked worn (no `AddWornItem` 16066)
and no equip event is sent. So armour not carried is not put on; what a hand item not carried shows was not read
further.

## An add's count and its list (2026-12-11, IDA 1.7.104, read)

- `TESObjectREFR::AddToInventoryChanges` 19688 (the add under `Actor::AddObjectToContainer` 37525) calls
  `InventoryChanges::AddListFrom` 16053 with the list as given. With no entry for the object yet, the entry takes the
  whole count (`0x14022C6C5`) and the list goes in as it is: 16053 never writes `ExtraCount` on it, and a list with
  none counts 1 (`ExtraDataList::GetCount` 11704). So an add of two with such a list is one item with the list's data
  and one plain. When the entry already holds a list with the same data, the whole count goes onto that list's
  `ExtraCount` and the given list is not kept (`0x14022C970`); otherwise the list is put at the head of the entry's
  lists as it is.
- A pickup's add, `InventoryChanges::AddList` 16052 (from the reference, through 19687), differs: a new entry's
  copied list gets `SetCount` when the count is over 1 (`0x14022C04E`).
- `PlayerCharacter::PickUpObject` 40533 never tests the reference's deleted or disabled flag: it adds the item
  (19687, 16052), then marks the reference deleted (vfunc 0x23, `0x14074CB1B`) and removes it (`0x14074CB21`). A
  second call on the same reference adds its item again.
- The equip workers read their actor with no null test. 38929 reads `Actor`+0xCC for an item with an equip slot
  (`0x1406DE9C1`; 38928 and 38930 the same, the unequips 38933 to 38935 read the race at `+0x1F8` instead), and all
  six (38928 to 38930, 38933 to 38935) end with a call (38557) that reads the process (`+0xF8`) whatever the item
  (`0x1406DEC6C`): a null actor always faults.

## Base-container removals to nowhere skip `TESContainerChangedEvent` (2026-12-17, IDA 1.7.104, read)

`InventoryChanges::RemoveItem` (16059, `0x14022DA70`) looks up the item's `InventoryEntryData` in `ExtraContainerChanges::Data`
(`0x14022DB41`) and sets `v20 = 0` (`0x14022DB79`). When an item lives only in the reference's base `TESContainer` (no changes
entry yet, `v19 == nullptr` at `0x14022DDF4` — e.g. `Player` `00000007`'s starting 140 gold `0000000F` or iron dagger
`0001397E` in `Skyrim.esm`), or when the loop frees `v302` before falling into the base-container remainder (`0x1402300DD`),
removal enters `LABEL_623` (`0x1402300FC`) with `v20 == nullptr`.

- `kDropping` (`a6 == 3`, `0x140230699`) calls `InventoryChanges__SendRemovedToNowhereEvents` (16065, `0x140230727`).
- A move to a target (`a8 != nullptr`, `0x140230833`) calls `AddObjectToContainer` (`0x140230940`), which fires
  `SendContainerChangedEvent` (16149).
- Any other removal with no target (`a6 != 3 && !a8`, such as console `player.removeitem`, Papyrus `RemoveItem(item, n)`
  without a destination, or `RemoveAllItems` 441568 with no target) tests `if (!v20) goto LABEL_742` at `0x14023094F`,
  skips `SendRemovedToNowhereEvents` (`0x14023099b`), creates/updates the negative `InventoryEntryData` (`-count`) at
  `0x1402307F2`..`0x1402309CB`, and returns with no `TESContainerChangedEvent`.

Because `ContainerEvents` never hears those removals, `Hooks::RemoveFromChanges` (16059, `Code/hooks/Intercepts/Holders.cpp`)
captures the owner and item form IDs before `Real` whenever `!apTo && aCount > 0` and notifies `ItemInput` after `Real`
returns so the player's bag and watched holders re-read the base item.
