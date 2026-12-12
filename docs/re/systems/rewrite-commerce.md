# Service menus and merchant stock on Steam 1.7.104

[Read journal](../journal/1.7.104/rewrite-commerce.tsv). Addresses below are executable RVAs. These are
static reads. Live menu, callback and save checks remain outstanding.

## Which game opens the menu

Use one dispatch at NativeFunctionBase::Call (104651, 14A9C10). It reads the stack frame at stack+60h and
copies its self from frame+28h. The nonlatent success path stores the return value at stack+70h and returns
0 (completed). For a latent binding (function+42h), it calls WaitOnLatent at 14A9CEB before dispatch and
returns 2. Choose a routed call before entering that path. Keep solo calls and the local customer's own
native calls intact. Resolve the actual native's provider against the host's current NPCs. The line names
the customer, who may be talking to somebody else.

| Native | Evidence and presentation on the picker's game |
| --- | --- |
| Actor.ShowBarterMenu | 54765 at A02DD0 tail-calls 50955 with self. The registration at A088F0 uses A0B450, NativeFunction0&lt;Actor,void&gt;. Console 22340 at 35C103 also ignores the result. Treat 50955 (901CC0) as void(Actor*). It checks UI pause availability, sets the merchant handle and queues kShow. AL does not prove success. Calculate the copy's vendor faction with 37383 first. |
| Game.ShowTrainingMenu | 55582 at A2AEA0 takes argument 0 in R9 and jumps to 52942 at 992270. That function retains the actor in a UIMessageDataPtr for the Training Menu show. |
| Actor.OpenInventory | 54728 at A017C0 checks the **host actor's** flags at +E8 bit 26 (teammate) or argument 0 (force). Then it opens 51140 in mode 3. A copy may lack that bit. |
| Actor.ShowGiftMenu | At A08A3E the binding is NativeLatentFunction4&lt;Actor,int,bool,BGSListForm*,bool,bool&gt;. 54766 at A02DE0 chooses player → self when argument 0 is true, self → player otherwise. It supplies the filter and stolen-item flag, and passes a fourth flag that 51576 does not read on this build. |

GiftMenu::OpenMenu_Impl (51576, 930040) dereferences its third argument, a pointer to a callback smart
pointer. For presentation without a local VM stack, pass the **address of an empty pointer**. Preserve
the filter by plugin form ID (BGSListForm, type 91). Never send a VM pointer or an FF form. The ordinary
native allocates the callback with stack ID at +10h and VM at +18h. A second request while occupied calls
the incoming callback's slot 1 with zero. A routed zero-result policy can return integer 0 and completed
from 104651 before waiting. This loses the actual gift value. A script depending on that value needs a
proper reply to its own stack.

Use **kHide (3)** to interrupt a local gift. UI::ProcessMessages (82082) passes both 3 and 4 to the menu
unchanged at 116A02A. Only case 3 in 92ED20 runs and clears GiftMenu::callbackFn (92F20A, 92F21D).
A0C350 sends the accumulated integer to VM slot +158h. A force-hide alone risks leaving the callback live.
51567 (92F6B0) registers ItemSelect at 92FB30. It borrows a list matching the ownership filter and calls
the giver's +2B0h removal at 92FC8B with reason 4 and the receiver. It adds quantity × entry value to
menu+70h and marks ItemList+50h pending. Copy the selection inside the call. Defer edits to these lists
until GiftMenu closes. The local menu can count a selection before host acceptance.

## Whose stock and how much

* 37383 (67ED10) caches the faction at actor+168h using time at +170h. Recalculation checks hours,
  conditions and vendor area. 13770 (1C22F0) reads that field directly at 1C23FD. It merges actor stock
  and the faction's merchant container (+D0h) into TESDataHandler+DB8h. 13773 (1C2BE0) also considers
  nearby owned references in a buy/sell area. Only actor and chest stock are replicated here.
* Before reading the chest, 13770 calls 24495 (3B4780) at 1C241C. With a chest, reset occurs if the
  faction's last day (+D8h) is -1 or unsigned(today - last) reaches the interval at 209C650. It writes
  today **before** calling the chest's +450h reset. Two guest opens on that day share the roll with
  the host under the normal positive reset interval. Run that guarded step on host open. Never rebuild
  another shopper's global list to inspect it.
* ItemSelect (50951, 9014E0) reads menu at FxDelegateArgs+18h and arguments at +28h. They supply
  quantity, unit price and buy flag. 51017 (905290) returns no selection during UpdatePending. Row+8
  borrows InventoryEntryData. The sell helper 941290 can unequip, so avoid using it to inspect a row.
  The buyer needs the total in menu+98h. Sale payout is min(total, menu+9Ch) at 90175A–901777. The
  vendor chest receives the goods or payment when present. 15994 (228940) calculates the Speech award
  from the original entry. 50951 awards skill 17 at 9015CB or 9016B8. The replacement awards it on
  acceptance only. It trusts the customer's own displayed unit price and omits native TimesBartered
  and other presentation effects of replaying the entire callback.
* An unnamed inventory update in 50945 (900580) rebuilds via 50958 (902270) and 50959 (9026A0).
  50957 (901F10) reads the new till from the merged inventory at 902049. For list lifetimes see
  [item menus](item-menus.md).

## Fees and interrupted writes

52667 (985A90) checks the player's gold, pays the trainer at menu+38h through 37511 at 985B53
(return 985B58, +C8h), increments the skill and then player+940h. 37511 (68A930) also serves fines
and other payments. Use one detour and distinguish the caller. 16117 (239CD0) locates gold and uses
16059 with reason 4 and the trainer as destination. Observe the player's actual loss, capped by the
charge, and match it to the gold lists. A host lesson already paid the real provider.

The host save checks both HostInventory::Accounted (fees) and HostHolders::Settled (stock inverses).
A customer leaving does not cancel either debt. An active reader delays writes. For unavailable handles
allow 120 misses per failed exchange or fee. On a retired life, permanent loss or changed inverse
precondition, abandon the affected leg. The old holder can remain short. Never pay a replacement or
retry coins already submitted and spent inside the native call. A refused sale never credits the player.

## Related item lifetimes

* 40454 (746E00) returns its output handle pointer, writing an invalid handle at 746ED2 or 747283,
  or creating the reference handle at 74728F. A drop needs the real reference and a matching bag loss.
* 51354 (91FAB0) creates a potion or poison through 36167/36168 (63F270/63F320). The helper at
  6404D0 compares ordered effects. The crafting call releases its temporary with 36171 (63F650) after
  adding the item. 11822 (169C60) uses 184B90 to hold a poison on a list separately. A brewed stack
  uses its recipe. A change to one such form rereads the brewed group.

## Weapon coatings belong to the item

Read on Steam 1.7.104 in the [shops journal](../journal/1.7.104/rewrite-shops.tsv).
11822 (169C60) locks the list, normalizes a zero count to one (169CC7) and updates or adds type
62. Its helper 184B90 drops the previous temporary reference at 184BDA and takes one on the new
form at 184C17 during play. StackBase owns the factory reference only through this call. To clear
the coating, 12354 (17F8B0) unlinks the extra at 17F98A or 17F990, calls its deleting destructor
at 17F9D9 and clears its presence bit at 17F9F8 under the list write lock.

[Items R2](../../requirements/features/items.md) requires the next holder to get the same item.
`Stack` reads ExtraPoison on that list. `StackKey` carries its form or ordered recipe and dose count.
`MakeStackList` reconstructs it on a real transfer. A corpse menu reconciles the host's actual
lists, even if the guest's visual sword has the same base and no coating. Only wearing may differ
when selecting that list. Test a stale dose count, the final dose and a transfer while looting.

A player's copy has no accessible bag ([between players R4](../../requirements/party/between-players.md)).
Its hands identify the visible weapon. [Combat](rewrite-combat.md) uses the attacker's game and
[effects](rewrite-magic-effects.md) carry a created poison's recipe separately. No consumer here
needs an extra on a visual weapon. Neither capturing nor applying hands touches the coating.
Check native 38748 and the next inventory read after the final dose in play.

## Chests and bindings

### When a chest can roll

The [inventory reads](inventory-changes.md) distinguish 16038 from 16040. For an untouched
leveled chest, 16038 can commit a roll at the local player's level. On the host this must be
the host's level ([items E1](../../requirements/features/items.md)). 16040 alone creates an
empty changes list and can prevent the roll. PrepareHolder checks the reference and handle,
waits for menu readers and calls 16038 only when changes are absent. A chest with no leveled
entries can still need 16040 afterwards. Never try to undo an existing roll.

A guest looking at a placed chest cannot roll it through this path. The request originates at
ContainerMenu kShow (51126) in Watch, passes Opened and Holders::Send's local handle check,
then HostHolders::Apply verifies the player and target before preparing the host chest.
Crosshair changes, appearance and inventory notifications do not open a menu. A script's
GetItemCount on the chest stays native. It issues no holder request. This describes the coop
calls only. Skyrim can initialize the reference itself while loading a cell.

Barter similarly prepares the vendor chest at menu open, after 24495 checks its reset day.
Ordinary refreshes use Read. The other reasons to prepare a chest are an actual scripted
transfer, an evidence deposit and the initial contents of a newly created chest. A new runtime
twin may need its own changes before reconciling to the host roll. Its own roll never sets
the shared stock. Each press checks the birth against the world registry and the current handle.
Closing the last menu releases the watch. Arrival uses the transferred save and polls no old chests.
A newly constructed replacement for a missing saved twin gets the current roll on open. Actor loot
still updates the visible body. A vendor chest follows its shoppers. For gifts use UI message 3 so
the interrupted latent call can finish.

### Bound transfers

16059 with a target moves a whole selected list through 16053 and 16149. A menu press with a binding
requires its exact item, one matching alias and the entire count. The host rechecks both holders
while the menu lists are disconnected, then reads both destinations and accepts a new theft owner.
For a sale, settle ordinary gold first so a refusal can return the money. Transfer the binding last
to the vendor chest or merchant. A purchase takes it from the holder that actually has it. Each guest
moves its existing list on receipt and accounts for the bag change once. A missing alias in a guest
image cannot be synthesized by the presentation journal. Verify guest alias availability after the
host starts a quest during play.

For a movable bound drop, 16062 uses the dropper's cell. The reference path is
`dc4d621a2:Code/hooks/Bridges/HostEngineContainers.cpp`, DropPartyItem. The receiver uses the
existing player list, the reported transform and the handle returned by kDropping. A protected
quest object cannot be dropped. A different interior or worldspace refuses the guest request.
40533 retrieves the same original there. For crossed drops wait for the losing debit and refusal.
Bind the existing reference if the stack and site match. At a different site recover the losing
list before placing it again. Check for extra quest callbacks in that case. The host publishes
only a verified floor reference and saves its local form with the image. During live checks watch 16149, the quest stage, the actual
alias, crime and Speech on each game through store, theft, sale, buyback, drop and pickup. Include
a second reader and a guest in another cell.
