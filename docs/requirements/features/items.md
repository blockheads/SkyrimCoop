# Items

What is in whose inventory and in which container on every game: looting, dropping and picking up, trading, crafting,
gold, and what of it is one player's or the party's.

## The same on every game

What the general rules cover here ([the same on every game](../general/same-on-every-game.md),
[arriving later](../general/arriving-later.md), [once](../general/once.md)):

- **What every container, body, merchant and NPC holds,** item for item, whoever changed it; where Skyrim rolls what
  is there (leveled loot), the host's roll.
- **Loose items in the world:** one dropped is one item on every game; picked up, it is gone from all.
- **What an item is:** tempered, enchanted, charged, poisoned, named, stolen.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. Of two players reaching for one item, one gets it** and the other nothing.
- **R2. Any number of players use one container at a time.** Nothing is locked. A list held open follows what the
  others take and put; a press on something gone takes nothing.
- **R3. An item stays what it is, wherever it goes.** Its next holder, the chest, the floor and the merchant have
  it as it was. An item a player made is the same item in anyone's hands.

Checked by: the same on every game `GameTests "[container-transfer]"`, `"[items-part]"`, `"[loose]"`,
`"[drops]"`, `HostAuthorityTests "[Items]"`, on the duo `chest-take-all`, `guest-loots-hosts-roll`,
`placed-leveled-items-are-hosts`, `host-drop-reaches-guest`, `guest-drop-reaches-host`, `world-changes-reach-guest`;
R1 `GameTests "[container-transfer]"` (the last-item flows); R2 `GameTests "[item-menu]"`, on the duo
`host-chest-list-follows-changes`, `guest-chest-list-follows-changes`, `guest-loot-menu-follows-corpse`,
`guest-barter-follows-merchant-stock`; R3 `GameTests "[potions]"`, `UnitTests "[ItemChanges]"`, on the duo
`guest-container-take-keeps-extra-data`, `guest-container-theft-is-stolen`. Nothing checks a merchant's gold, two
players reaching for one item on the duo (R1), or tempering and enchanting at a station on the duo (R3).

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
- **E9. Gold is an item, paid out of the inventory that pays.** Gold001 (form 0xF) is counted in each actor's
  inventory; `TrainingMenu::Train` 52667 checks the player's count (37527) and pays through 37511 and
  `InventoryChanges::PayGold` 16117, a removal with the trainer as target. *Read 2026-12-02 (IDA, 1.7.104).*

Not listed: a dying actor's weapon becoming an item (37320: death's E7); that an arrow can stay in what it hit
(stated in `docs/bugs.md`, seen 2026-12-08 in 1 of 3 runs, its function not found); a script's `AddItem` running
later than its call (56349, 56095), an untouched container ignoring a removal (19689, 16039), a taken roll still
counting one (16108) and `RemoveAllItems` leaving the player's quest objects (441570). The first is another file's,
the second not read, and the rest constrain how a game is told, not what a player sees.
