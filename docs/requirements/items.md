# Items

What is in whose inventory and in which container on every game: looting, dropping and picking up, trading, crafting,
gold, and what of it is one player's or the party's.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds. How a worn item
looks is actors', where a dropped item lies physics', a theft as a crime crime's, a potion's effect magic's, a
character keeping its items over a leave session's.

- **R1. Every container and every NPC holds the same things on every game.** A chest, a body, a merchant's stock,
  an NPC's pockets: item for item, whoever changed them, also for a player who arrives later. Where Skyrim rolls
  what is there (leveled loot), the host's roll stands.
- **R2. An item is one item: never doubled, never lost.** What leaves one place arrives in the other, once. When two
  players reach for the same one, one gets it and the other nothing. An item dropped is one item in the world on
  every game; picked up, it is gone from all.
- **R3. An item stays what it is, wherever it goes.** Tempered, enchanted, charged, poisoned, named, stolen: its next
  holder, the chest, the floor and the merchant have it so. An item a player made is the same item in anyone's hands.
- **R4. Any number of players use one container at a time.** Nothing is locked. A list held open follows what the
  others take and put; a press on something gone takes nothing.
- **R5. What a player takes is its own.** Loot, purchases and what it crafts go to that player alone. No player can
  open another's inventory; to give, a player drops the item or leaves it in a container.
- **R6. Gold the world gives goes to every player; a spend is the spender's own.** Each player has its own gold.
  Loot or a reward adds the same to every player; a purchase, training or a fine takes only the payer's.
- **R7. What the story holds or hands out is the party's.** An item a quest holds is taken for everyone: the quest
  moves on whoever took it, and every player carries it as one item. A key or a story gift every player gets as its
  own. An item a player dropped that a quest then takes stays that player's.

Checked by: R1 `GameTests "[container-transfer]"`, `"[items-part]"`, `"[created]"`, `"[world]"` (the chest flows),
`HostAuthorityTests "[Items]"`, on the duo `chest-take-all`, `guest-loots-hosts-roll`,
`placed-leveled-items-are-hosts`, `guest-pickpockets-lucan`, `world-changes-reach-guest`; R2 `GameTests
"[container-transfer]"` (the last-item flows), `"[loose]"`, `"[drops]"`, `HostAuthorityTests "[Items]"`, on the duo
`host-drop-reaches-guest`, `guest-drop-reaches-host`; R3 `GameTests "[potions]"`, `"[loose]"`, `"[items][world]"`,
`"[records][potions]"`, `UnitTests "[ItemChanges]"`, `"[recipes]"`, `HostAuthorityTests "[Recipes]"`, `TPTests
"[encoding.items]"`, on the duo `guest-container-take-keeps-extra-data`, `guest-container-theft-is-stolen`; R4
`GameTests "[item-menu]"`, `UnitTests "[item-menu-gate]"`, `"[GameListUnlink]"`, on the duo
`host-chest-list-follows-changes`, `guest-chest-list-follows-changes`, `guest-loot-menu-follows-corpse`,
`guest-barter-follows-merchant-stock`, `guest-menus-close-when-target-goes`, `chest-take-all`; R5 `GameTests
"[party-items]"` (ordinary loot), `"[items-part]"` (a script's take), `"[records][knowledge]"`, `HostAuthorityTests
"[PartyItems]"`, on the duo `host-cannot-loot-guest`, `sword-box-asks-client`, `relief-takes-client-relics`,
`journey-first-session`; R6 `GameTests "[purse]"`, `HostAuthorityTests "[Purse]"`, on the duo
`income-shared-spend-own`, `quest-gold-turn-in-guest`, `journey-town-visit`; R7 `GameTests "[party-items]"`,
`"[item-events]"`, `"[join]"` (another host's character), `UnitTests "[PartyItems]"`, `"[StoryGifts]"`,
`"[ScriptEquips]"`, `HostAuthorityTests "[PartyItems]"`, on the duo `party-item-moves-host` and `-guest`,
`party-quest-item-host` and `-guest`, `party-item-sold-host` and `-guest`, `party-item-bought-back-guest`,
`party-reward-reaches-everyone`, `golden-claw-party-tag`, `arvels-journal-guest-loots`, `alias-key-taken-guest`,
`alias-item-guest-drops`, `dropped-item-guest-takes`, `dropped-item-handed-back`, `guest-items-reach-quest-count`,
`quest-dresses-every-player`, `party-item-removed-by-script`. Nothing checks a merchant's gold, or its stock beyond
one sold and one taken sword (R1); the arrow left in a victim, an open bug (R1); two players reaching for one item
on the duo, or an NPC's weapon let fall at its death (R2); tempering or enchanting at a station, a charge spent, or
a poisoned weapon changing hands, on the duo (R3); two players in one merchant's barter at once (R4); a skill book
or a spell tome (R5).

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

## Open questions

- **What counts as income (R6).** Today any gain pays every player: a sale of a player's own loot, and gold one
  player drops or stores and another takes. Is gold passed between players, or earned by selling, meant to multiply?
- **A merchant's gold and prices.** One stock and one gold for all players follows from R1, but nothing states or
  checks it, nor whose Speech and perks set a price when two players trade with one merchant.
- **Books and other one-time items.** A skill book or spell tome is one item in the world: does its reader alone
  learn, or the party? Only a story's grant (the Oghma Infinium) is settled.
- **A player who joins later** carries the quest-held items but none of the keys or gifts handed out before. Gifts
  were decided so (2026-12-02); for keys no source says.
- **A quest that counts items** hears every player's, but its count is of one inventory (E5): the last player to
  pick up sets it. Should it count the party's together?
