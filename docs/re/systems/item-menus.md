# Item menus and the stacks they list (2026-11-22)

Read in IDA (1.7.104) for the 2026-11-22 playtest's guest crashes (Fabien, Windows): two of three were an open
`ContainerMenu` reading an extra data list our code had freed.

## How ContainerMenu lists and reads items

```
ProcessMessage 51126, kInventoryUpdate (8), the message's handle the target (405962) or the player's (403520), no form:
  51144: clear the ItemList (0x140904F70), refill it from the player's then the target's InventoryChanges
    0x140913EB0: per item InventoryChanges::GetInventoryItemAt (16106) builds a fresh InventoryEntryData
      whose extraLists hold the container's own ExtraDataList* (0x14023929d): aliases, not copies
  clears ItemList::UpdatePending (+0x50, at 0x140912e74)

hover:  51130 -> ItemList__GetSelectedItem (0x140905290) -> ItemCard::SetItem 51897 -> 16018 -> 11654 -> GetExtraData 12329
take:   51132 -> GetSelectedItem -> ContainerMenu__TransferItem 51141 -> 11756 -> GetExtraData 12329
        then ItemList::Update_Impl (51031, owner the player)
GetSelectedItem returns nothing while UpdatePending is set.
ItemList::Update_Impl (51031): UpdatePending = 1, then SendInventoryUpdateMessage (52849) for its owner.
```

At 0x140912b71 (player) and 0x140912b8f (target), 51144 passes the same ItemList at +0x48.
The GFx entryList includes both inventories. For example, the theft fixture shows one Gold row
for the guest's purse and one for the chest, even while browsing only the chest.

So a list freed while the menu lists it (a stack's last item removed, 16059) leaves the menu holding a freed pointer
until 51144 runs, and nothing in the engine runs it for a change made outside the menu.

The other item menus are built the same way (read 2026-11-22):

```
BarterMenu 50945:    ItemList at +0x30; kInventoryUpdate for the player (403520) or BarterMenu::handle (405823)
                     rebuilds (50958): with named items (+0x80, count +0x90) the partial 50960, else the full
                     fill 50959; both list the player's changes and TESDataHandler +0xDB8 (merchantInventory)
                     through 16106: aliases. merchantInventory is built afresh per fill (0x1401C22F0): the
                     merchant's own changes, the faction's merchant chest (+0xD0) and owned containers in the
                     vendor's area, merged by 0x14023D080, which inserts their lists' own pointers
InventoryMenu 51848: ItemList at +0x48; kInventoryUpdate only for the player rebuilds (RefreshItemList 51866,
                     16106 over the player's changes): aliases
```

Buying from that list (13771) takes a loose item by its original reference, and co-op sends that reference with the
price. **Not covered:** a container on the shop floor that the vendor's faction owns. 13773 merges its contents into the
list, but the host's stock is the merchant and the faction's chest alone, so buying from such a container is refused.

**The buyer's own pickup runs with the shop open (read 2026-12-19).** 13771 calls `PickUpObject` 40533 inside the
menu, so a paid item is in the bag at once. Our pickup waited for every item menu to close: the guest had paid, the
book was gone on the host and still lay in the guest's shop (Beggar Prince C83E7, live). A bought pickup now also runs
with the watched barter menu open, alone and outside a UI pass (`CanCollect`, `OpenItemMenu`). A container or gift menu,
a reader, and every ordinary pickup still wait.
- No list dangles. For a loose item 13773 builds a new `ExtraDataList`, a copy of the reference's with the reference's
  handle and no owner, so the stock never points into the world item. At the next fill 16136 destroys that copy, or
  drops the node unread when the handle no longer resolves. (A container's lists are aliased, next section but one.)
- The player's rows do alias the bag. `ItemMenuWatch::Change` on the player goes around the call, as for `Adjust`, so
  the open list is rebuilt whole before a callback reads it.

An update naming an item (the form non-null) does not rebuild: case 8 adds the item to the menu's changed set (+0x60,
ContainerMenu and InventoryMenu; +0x80 barter). ContainerMenu reads the set only at its next full update: 51144 then
runs the partial `ContainerMenu__UpdateChangedForms` (51146: per item `ItemList__RemoveForm` 0x140903920, then that
item's entries from the player's and the target's changes) instead of the whole list, and empties the set. Who sends
which (read and measured on the duo, 2026-11-23):

```
TESObjectREFR::RemoveItem 19689 (our bridges, InventoryService)  the item's update: SendInventoryUpdateMessage(this, item)
console removeitem (GameFunc::handler::RemoveItem)              a full update (52849 with no form, 0x14034d722)
Papyrus ObjectReference.RemoveItem                              the open loot menu re-listed at once (measured; path not read)
InventoryMenu, the player's item update                         re-listed at once (measured)
ContainerMenu, the player's item update (a host script's take)  re-listed at once (measured)
ContainerMenu, the corpse's item update                         stays listed until a full update (measured: the crashes' path)
BarterMenu, the merchant copy's reconcile                       stays listed (measured, guest-barter-follows-merchant-stock)
```

The engine's own take does both: 19689's item update, then 51132's `Update_Impl` (a full update), whose rebuild re-reads
the set. A full update alone, arriving while the set holds other items, re-reads only those.

403520 is this game's player's handle (it was misnamed `gBarterMenu_TargetRefHandle`): every item menu rebuilds for
an update naming the player, which is how 51132's `Update_Impl(list, player)` refreshes ContainerMenu after a take.
In a session all three run unpaused (`MenuPauseRules.h`), so the world changes under them. Skyrim Souls RE's
`ItemMenuUpdater` (`reference/plugins/SkyrimSoulsRE`) sends 52849 after the engine's own outside changes it knows.

## The crashes (2026-11-22)

Inferred from the dumps' stacks and registers, the logs' breadcrumbs and the alias in 16106 (the Windows dumps hold no
heap, so the free itself is not seen): a guest's take from a corpse copy goes to the host (`ContainerTransfers`); 1 to
3 s later the copy's items are reconciled (`InventoryService` -> `SetCarriedStacks`), whose `RemoveItem` frees the taken
worn stack's list. The menu,
rebuilt after the take from the copy's old stacks, still lists it. The next hover or take reads it: access violation
in `GetExtraData` +0x68 (the list's presence bits pointer garbage in both dumps). Logs: crash 1 at 02:57:31 (take,
copy `1EBF0`, worn arrows), crash 2 at 03:25:47 (hover, copy `9BCD6`, worn `5BF0F`).

On Linux it did not crash, but the menu kept listing the taken item on the corpse's side
(`guest-loot-menu-follows-corpse`, measured before the fix: "Clothes" listed twice, held once).

## What we do

```
each item menu's ProcessMessage hook (LiveMenuHooks: 51126, 50945, 51848), on the UI job
  kShow  -> ItemMenuWatch::Shown(kind, menu)      kHide / kForceHide -> Hidden(kind), before the engine frees the list
ItemMenuWatch::Change(holder), a scope around any thread's change to a holder's stacks:
  listed by an open item menu (ItemMenuRebuild.h, from ids cached on the UI's thread)?
     ContainerMenu: its target (405962), the player
     BarterMenu:    the merchant (405823), the player, any container (the vendor chest and the vendor's owned
                    containers are merged into its stock, 0x14023D080, aliased)
     InventoryMenu: the player
  listed: noted before and after (ItemMenuChanges), and the outermost one on the thread waits for the UI's call in
          progress (ItemMenuGate::RemovalBegin), unless this thread is the UI's (a menu's own take, 51141)
  called from: ContainerItems (SetCarriedStacks, SetContainerStacks, ApplyContainerContents) and the hooks on
               RemoveItem 16059, unequip 38934 (16067 merges worn lists), outfit reset 418622, ResetInventory 37322
ItemMenuWatch::UiCall, a scope around UI::ProcessMessages (82082) and the movies' advance (82083):
  waits for listed changes in flight (ItemMenuGate::UiBegin), then each tracked menu still the UI's menu of that name
  (else dropped), its listed holder cached again; with a noted change: its named items' count to 0 (+0x70; barter
  +0x90), so the rebuild is the full one, then ItemList::Update_Impl(list, player)  (selection hidden at once)
```

Why there: the take's callback runs from a menu's ProcessMessage (crash 1, inside 82082), the hover's from the movies'
advance (crash 2, 82083). Every caller of 82083 runs 82082 just before it (Job_UI 39042, 39039, 52216, the main loop
36564's `ProcessEvents_Enter`; read), but some run 82082 alone (init, loading): two windows, not one. Menus close inside
82082 on the UI's thread: the menu touched is alive. A change noted between the two calls marks the list pending at
82083's start, so that one advance sees no selection (a take pressed then is dropped) and the next 82082 rebuilds.

### The gate

`ItemMenuGate` (engine/ItemMenuGate.h) keeps a listed change and the UI's calls apart without an engine lock: each side
sets its flag, then waits for the other's to clear, at most 5 ms; a change that finds the UI reading steps back
(uncounts itself) while it waits, so the two never wait on each other. On a timeout the side goes on (logged): the
crash risk returns for that one overlap instead of a freeze. UnitTests `[item-menu-gate]`: each interleaving, both
timeouts, and two threads 20,000 rounds each with no overlap. Not measured on the duo: how often a listed change and a
UI call overlap at all (only our update and engine paths through these hooks can).

Measured on the duo: only the target's side of ContainerMenu and barter's merchant side went stale, both through
`ContainerItems` (`guest-loot-menu-follows-corpse`, `guest-barter-follows-merchant-stock`); the player's own stacks and
the console's and Papyrus's removals re-list by themselves. Not covered: any other path that frees a listed list
without these functions.

## Barter's stock and a copy's reconcile (2026-12-04, IDA 1.7.104, read and measured)

`guest-barter-follows-merchant-stock` hung the guest's game (3 of 3): the host's script took the sword from Belethor,
the guest's copy of him reconciled (our `SetCarriedStacks` -> `RemoveItem` 16059 freed the sword's list), and the next
barter fill never returned. The watchdog's lock report: the UI job thread in `LockForRead` (68233) on a lock word of
`0xdbdbdbdb` (the heap quarantine's fill: freed), from `BarterMenu::ProcessMessage` (50945) -> rebuild (50958) ->
`UpdateChangedForms` (50960) -> the stock build (13770) -> 16136 -> `GetOriginalReferenceHandle` (11682) ->
`GetExtraData` (12329).

```text
barter's stock: TESDataHandler +0xDB8 (merchantInventory; ModManager::merchantInventory), made once
each fill (13770, TESDataHandler__BuildMerchantInventory):
  stock exists -> 16136 MerchantInventory__Release (our name): for each list in the stock
                    its original reference (ExtraOriginalReference, read under the list's lock)
                    that reference's entry (or the player's) still holds the pointer -> unlinked only (an alias)
                    else                                                              -> the list destroyed
  then 16135 merges the merchant's, its vendor chest's (faction +0xD0) and owned area containers' lists into it:
  the same list pointers (aliased)
```

So the engine expects no merchant list to be freed while the stock holds it; a sale or a purchase goes through the
stock. Our copy reconcile frees one, and the stock's dangling pointer is read (and would be freed again) at the next
fill. Now `ItemMenuWatch::Change`, around our own change to a holder an open BarterMenu lists (not the player, and not
the UI's own call: a purchase through 13771 walks the stock holding its next node, 0x1401C2700), unlinks that
holder's lists from the stock first (`ForgetStockLists`, `UnlinkIf` in `GameListUnlink.h`, as 16136 unlinks a
node at 0x14023e21b), inside the gate that keeps the UI out; the fill that follows merges the holder again.
UnitTests `[GameListUnlink]`; duo `guest-barter-follows-merchant-stock`. Not read: whether a 1.6.1170 stock is at the
same offset (CommonLibSSE-NG gives 0xDB8 for both).

## A whole rebuild after named updates (2026-12-19, IDA 1.7.104, read and measured)

A guest's open pockets kept the copy's own roll after the host's had filled the copy (guest-pickpockets-lucan). Probe
lines on the guest, in one UI pass after the open:

- ten notes of the copy's fill against the open ContainerMenu;
- `RebuildNoted`: count 0, 51031 queued;
- then case 8 got three form-named updates for the copy's handle (count 0, 1, 2 before each) and only after them our
  null-form update for the player, with a count of 3.

Case 8 (51126, `0x14091034a`; barter 50945 at `0x14090073c`) acts only for the player's or the menu's target's handle.
A form appends it to the menu's named set (+0x60, a `BSTArray` of form pointers whose size is `ChangedFormCount`, +0x70;
barter +0x80/+0x90). No form calls `RebuildItemList` (51144; barter 50958). That refills both inventories only when the
count is 0, and otherwise re-reads the named forms alone (`UpdateChangedForms`). Each write to the copy queues its own
form-named update (52849 → "Top Menu" → down the menu stack), so the zero `RebuildNoted` writes when it queues is gone
by the time its update is answered. The shown rows stayed stale.

`ItemMenuWatch` therefore remembers per menu (the same `IMenu`) that it queued a whole rebuild (`PendingRebuilds`,
`Code/common/ItemMenuRebuild.h`). The first update that menu answers by rebuilding whole (no form, the player's or its
target's handle) zeroes the count first (`Arriving`, from the container and barter message hooks). A hide or a new show
of that kind drops it. Form-named and unrelated updates, and every later one, reach the menu as the engine has them.

- An earlier eligible null update can serve it. The writes it follows were finished before `RebuildNoted` queued ours
  (the gate), and every update is answered after that, so any whole refill then reads the current inventories. Ours
  then arrives as the engine's own would.
- Zeroing a non-empty named set: the elements are form pointers the menu does not own, and the buffer stays the
  array's (capacity kept). 51144 frees it after the whole refill (`0x140912bcb`), and later inserts reuse it.
  `RebuildNoted` already did the same zeroing.
- InventoryMenu's null branch (51848 → `RefreshItemList`) is unread, so it keeps the old behaviour.

## IDs

| ID | Name | What |
|---|---|---|
| 51126 | ContainerMenu::ProcessMessage | case 8 rebuilds (51144) for the target's or the player's handle |
| 51144 | ContainerMenu list rebuild (ours) | refills the ItemList; clears UpdatePending |
| 51130 | ContainerMenu__ItemSelectCallback (ours) | hover: ItemCard::SetItem on the selected entry |
| 51132 | ContainerMenu__ItemTransferCallback (ours) | take: TransferItem 51141, then Update_Impl |
| 51031 | ItemList::Update_Impl | UpdatePending, then 52849 for its owner |
| 16106 | InventoryChanges::GetInventoryItemAt | a menu entry over the container's own lists |
| 11756 | ExtraDataList__GetReferenceHandleRef (ours) | the crash 1 caller of 12329 |
| 405962 | ContainerMenu::handle | the menu's target |
| 50945, 50958 | BarterMenu::ProcessMessage, its rebuild | lists the player and merchantInventory |
| 50959, 50960 | BarterMenu__FillItemList, BarterMenu__UpdateChangedForms (ours) | full fill; named items only |
| 0x1401C22F0, 0x14023D080 | barter's stock build, the merge | a fresh InventoryChanges (no owner) merging the merchant's, the faction chest's (+0xD0) and owned area containers' lists, aliased |
| 16136 (0x14023DFB0) | MerchantInventory__Release (ours) | empties the stock before a fill: unlinks the lists their owners still hold, destroys the rest |
| 50951 (0x1409014E0) | BarterMenu__ItemSelect (ours) | a sale: the player's RemoveItem (19689) reason 2 with the stack's list, target the vendor chest or the merchant |
| 82082, 82083 | UI::ProcessMessages, the movies' advance | where the menus' callbacks run; both hooked (UiCall) |
| 39042 | Job_UI | one of the callers of 82082 then 82083 |
| 38934 | our UnEquipHook's target | an unequip; 16067 can merge and free a worn list |
| 51848, 51866 | InventoryMenu::ProcessMessage, RefreshItemList | lists the player |
| 403520 | this game's player's ref handle | every item menu rebuilds for it |

### Shared holders on 1.7.104

The host player's menu passes both references, the selected live list and the original 16059 removal reason.
Direction comes from the references. A teammate hand-off and a chest deposit can have the same direction.
For a guest the holder in the host's world still changes without a player destination and the guest receives a
separate credit. Host scripts that examine both ends of the transfer can therefore see a removal with no recipient.

## Reopening the test chest after travel

In 1.7.104, TESObjectCONT::Activate (17887) tests the lid state at 0x140281e02.
State 1 calls HandleOpen directly. The other branch calls 14284 at 0x140281e2c and
returns success even though an animated lid still needs its event (14285) to open the menu.
After arrest travel the party arrives at the cell entrance. Moving the guest back into view
restored the menu in both jail runs that reached cleanup, but the host still reported state 4
(Close active) for the full lid check. The fixture brings both players back to the chest for
the inspection so both games play the animation in view.

## Runs behind the container tests

- `journey-dungeon-trip` 20261220-054700: Take All closed the menu before the host's result arrived. The guest's chest kept
  the 2 rolls and 50 gold it had just taken.
- `two-players-race-for-horse` 20261219-192204: barrel 13092 rolled on the host after the join. A guest never rolls a placed
  container (`AllowLoot`), so its copy stayed empty and its prompt said Empty.
