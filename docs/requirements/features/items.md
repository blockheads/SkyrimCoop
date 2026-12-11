# Items

What is in whose inventory and in which container on every game: looting, dropping and picking up, trading, crafting,
gold, and what of it is one player's or the party's.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **What every container, body, merchant and NPC holds,** item for item, whoever changed it; where Skyrim rolls what
  is there (leveled loot), the host's roll.
- **Loose items in the world:** one dropped is one item on every game; picked up, it is gone from all.
- **An item moves once** ([once](../general/once.md)): taken, stored, dropped, given, sold, bought or stolen, it
  leaves one holder and arrives at one other, none made or lost on the way. An item made or used up (forged,
  brewed, a potion drunk, an arrow shot) is so once, in its maker's or user's own inventory.
- **What an item is:** tempered, enchanted, charged, poisoned, named, stolen.
- **Of two players reaching for one item, one gets it** and the other nothing
  ([own game first](../general/own-game-first.md) R4).

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. Any number of players use one container at a time.** Nothing is locked. A list held open follows what the
  others take and put; a press on something gone takes nothing.
- **R2. An item stays what it is, wherever it goes.** Its next holder, the chest, the floor and the merchant have
  it as it was. An item a player made is the same item in anyone's hands.

Checked by: the same on every game `GameTests "[container-transfer]"`, `"[items-part]"`, `"[loose]"`,
`"[drops]"`, `HostAuthorityTests "[Items]"`, on the duo `chest-take-all`, `guest-loots-hosts-roll`,
`placed-leveled-items-are-hosts`, `host-drop-reaches-guest`, `guest-drop-reaches-host`, `world-changes-reach-guest`;
one of two gets it `GameTests "[container-transfer]"` (the last-item flows); R1 `GameTests "[item-menu]"`, on the duo
`host-chest-list-follows-changes`, `guest-chest-list-follows-changes`, `guest-loot-menu-follows-corpse`,
`guest-barter-follows-merchant-stock`; R2 `GameTests "[potions]"`, `UnitTests "[ItemChanges]"`, on the duo
`guest-container-take-keeps-extra-data`, `guest-container-theft-is-stolen`. Nothing checks a merchant's gold, two
players reaching for one item on the duo, or tempering and enchanting at a station on the duo (R2).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. From `docs/re/systems/inventory-changes.md` unless another file is named.

- **E1. Each game rolls its own loot.** `InitInventoryIfRequired` 16038 (from `InitItemImpl` 19507 for every
  reference set up at load) rolls a container's or actor's leveled entries once (`InitLeveledItems` 16129), at the
  owner's level, raising no container event. *Read 2026-10-21 (IDA, 1.6.1170, `guest-world-events.md`; the call
  from 19507 stated in `activation.md`, not said how). Measured: one merchant chest's 27 items, most counts
  differing between two games.* A placed leveled item picks its base once as
  its cell loads (20232). *Read (`form-state.md`, date not recorded); two games showed different books.*
- **E2. Stolen is an owner written on the stack as it moves.** `InventoryChanges::RemoveItem` 16059, moving a count
  to a target for the reason steal, stamps `ExtraOwnership` with the source's owner on the list that arrives, never
  on gold; with no target the count only drops, and no crime is reported there. *Read 2026-11-19 (IDA, 1.7.104).
  Measured (`guest-container-theft-is-stolen`).*
- **E3. Tempering and enchanting change a stack where it lies.** 16145 and `InventoryChanges::EnchantObject` 16146
  split one off a counted stack and set its health or enchantment; the enchanter's rename (51415) sets a custom
  name. Nothing is removed or added. *Read 2026-10-30 (IDA, 1.6.1170).*
- **E4. A quest's item tells its quest where it went.** A list moved to a target container goes whole, its alias
  with it, and its script hears the new container (16053, `SendContainerChangedEvent` 16149); removed with no
  target, the script hears no container and the list and its alias are freed (16065). *Read 2026-11-23 (IDA,
  1.7.104). Measured the same day: the Golden Claw taken to nowhere left its quest at stage 30; moved to the
  player, stage 40.*
- **E5. Item events reach only what holds the reference that changed, and a count is of one inventory.**
  `OnItemAdded` and `OnItemRemoved` go to the container and to each quest alias holding that reference (53966,
  `RelayEvent` 54033); the condition `GetItemCount` 21435 and the script's 56173 count the inventory they are asked
  of (16108). *Read 2026-11-23 and 2026-12-02 (IDA, 1.7.104). Measured 2026-12-02 (`guest-items-reach-quest-count`).*
- **E6. A player's drop can start a quest that takes the item.** The story event for an item leaving the player
  starts `WIRemoveItem01` to `05`, four of which fill an alias with the dropped reference. *Read 2026-12-06 (IDA,
  1.7.104; Skyrim.esm and the DLCs scanned). Measured 2026-12-05 (2 of 13 drops beside a bystander started
  `WIRemoveItem02`) and 2026-12-06 (its bystander picked the item up and its script handed it back).*
- **E7. A dropped item is a new reference, made in the dropper's cell.** `Actor::DropObject` 37520 removes the
  stack for the reason drop, and `PlaceDropped` 16062 makes the reference at the place given, in the dropper's
  parent cell and worldspace. *Read 2026-11-23 (IDA, 1.7.104).*
- **E8. An item menu lists the holder's own stacks and is not told of changes made outside it.** A menu's entries
  point at the container's lists (16106); `ContainerMenu` rebuilds only on an inventory update (51126, 51144), and
  a change to its target from outside left the old entry listed. Barter's stock merges the merchant's, its
  faction's chest's and its owned containers' lists (13770, 16135), and a sale goes to that chest when there is one
  (50951). *Read 2026-11-22 and 2026-12-04 (IDA, 1.7.104, `item-menus.md`). Measured
  (`guest-loot-menu-follows-corpse`: "Clothes" listed twice, held once).*
  Because `ContainerMenu` (51126), `BarterMenu` (50945), and `InventoryMenu` (51848) alias live `ExtraDataList*`
  pointers via `InventoryChanges::GetInventoryItemAt` (16106), freeing or merging a listed `ExtraDataList`
  (`InventoryChanges::RemoveItem` 16059, `UnequipWornList` 16067 under `38934`) while the menu is open leaves dangling
  pointers that crash on hover (`51130`) or take (`51132`) inside `GetExtraData` (12329). An inventory update naming a
  form (`SendInventoryUpdateMessage` 52849 with a non-null form) only adds that form to the menu's changed set; the
  next null-form update runs a partial rebuild (`51146` / `50960`) for only that set and empties it, so a full rebuild
  (`51144` / `50959`) runs only when the changed set is empty (requiring a second null-form update if it was not).
  *Read (IDA, 1.7.104, 2026-11-22 and 2026-11-23, `item-menus.md`, "How ContainerMenu lists and reads items" and "The
  crashes"). Measured 2026-11-22 (two guest crashes on hover/take in `GetExtraData` 12329 on Windows); double `52849`
  also noted in `Code/hooks/Bridges/ContainerItems.cpp` from Skyrim Souls RE's `ItemMenuUpdater`.*
- **E9. Gold is an item, paid out of the inventory that pays.** Gold001 (form 0xF) is counted in each actor's
  inventory; `TrainingMenu::Train` 52667 checks the player's count (37527) and pays through 37511 and
  `InventoryChanges::PayGold` 16117, a removal with the trainer as target. *Read 2026-12-02 (IDA, 1.7.104).*
- **E10. Removing a worn stack from an actor with no `AIProcess` can use and free its `ExtraDataList` twice.** When
  `InventoryChanges::RemoveItem` (16059) removes a worn stack from an actor without an `AIProcess` (such as a disabled
  actor during `TESObjectREFR::Enable` 19800 → `ResetInventory` 37322 before its new process is built), it calls
  `UnequipForRemove` (19694) → `Actor::UnequipItem` (37975) → `InventoryChanges::UnequipWornList` (16067), which frees
  the `ExtraDataList` if unwearing leaves it empty or merges it into an identical list on the same entry. Unlike
  `ActorEquipManager::UnequipObject` (38901), `19694` always returns `1`, which `16059` treats as the list surviving
  and passes the freed pointer into a nested `16059` call, causing a use-after-free and double free. *Read (IDA,
  1.7.104, 2026-11-22, `inventory-changes.md`, "A worn item removed from an actor with no process: the list freed
  twice"). Measured 2026-11-22 (`guest-ivarstead-fine-mouse-sweep` and `held_copy_shown_again_frees_no_list_twice`
  with heap history and quarantine).*
- **E11. Unequipping an item that is being removed retries until it succeeds.** When Skyrim removes a worn item and
  calls `ActorEquipManager::UnequipObject`'s worker (38934), a refused unequip causes the engine to retry
  indefinitely. *Stated in a comment in `Code/hooks/Copy/Equipment.cpp`, not said how.*
- **E12. Not all inventory additions and removals go through `Actor::AddObjectToContainer` (37525) or
  `TESObjectREFR::RemoveItem` (19689).** Papyrus `Actor.EquipItem` (54661) adds an unheld item directly through
  `InventoryChanges::AddListFrom` (16053) and queues an equip via `ActorEquipManager::EquipObject` (38894); console
  `AddItem` (22000) on non-actors and alchemy crafting (51354) add directly through `TESObjectREFR` 19688. Gold
  payments such as training (`TrainingMenu::Train` 52667 → `TESObjectREFR::PayGoldToContainer` 37511 →
  `InventoryChanges::PayGold` 16117) and soul-trapped gems remove items directly through
  `InventoryChanges::RemoveItem` (16059). *Read (IDA, 1.7.104, 2026-11-23 and 2026-12-02, `inventory-changes.md`, "A
  script's EquipItem" and "Gold: income shared, a spend its spender's"; `console.md` for `22000`/`19688`); alchemy
  crafting (`51354`) and soul-trapped gems stated in comments in `Code/hooks/ActorHooks/Item.cpp` and
  `Code/hooks/ReferenceHooks/Item.cpp`, not said how.*
- **E13. Runtime-created potions and enchantments are destroyed once nothing holds them.** Created forms (`0xFF...`)
  managed by `BGSCreatedObjectManager` are reference-counted; when a created potion or enchantment reaches count 0,
  `BGSCreatedObjectManager::DecrementRef` queues it for destruction through `GarbageCollector::DestroyForm` (36460),
  after which its form id is no longer valid and may be reused. *Read (IDA, 1.7.104, 2026-11-28,
  `2026-11-12-guest-gc-deletes-null-vtable.md`); invalidation and reuse also stated in a comment in
  `Code/sync/core/RecipeBook.cpp`.*

Not listed: a dying actor's weapon becoming an item (37320: death's E5); that an arrow can stay in what it hit
(stated in `docs/bugs.md`, seen 2026-12-08 in 1 of 3 runs, its function not found); a script's `AddItem` running
later than its call (56349, 56095), an untouched container ignoring a removal (19689, 16039), a taken roll still
counting one (16108) and `RemoveAllItems` leaving the player's quest objects (441570). The first is another file's,
the second not read, and the rest constrain how a game is told, not what a player sees.
