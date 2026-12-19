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
the incoming callback's slot 1 with zero.

In co-op, either player can pick. The issuing host VM waits via 104851. The adapter shows
the menu with an empty callback on the picker's game. Every selection needs the current
offer. The host returns the value of the items it actually transferred to the waiting
stack. A refused opening returns zero. This prevents the menu's own running total from
paying for an item the player still has after an interruption. A mod calling
`ShowGiftMenu` independently from a guest-only effect gets zero. Outside a session Skyrim
handles its own calls. A host alone in a session still uses the shared offer. A new gift during
admission returns zero while the script gate is closed.

A player's line keeps its picker. Without a deed, use the [same distance readings as a directed
spell](../../../Code/adapters/Scripts/Cast.cpp), measured from the provider. Skip dead and
travelling players for that choice. If no distances are comparable, prefer the available host.

The [native callback slot](../ENGINE_REFERENCE.md) is Address Library 406113 at 0x3256690 on
1.7.104. A nonempty callback belongs to the native picker, even if a previous co-op Show for the
same provider failed without sending a close event. A co-op picker has an empty slot and records
the provider handle until 35272 reports the close. Consume a late press on that picker after the
session ends because the hold has already been cancelled. The close is asynchronous.

While the host selects, leave both borrowed actor lists alone. Only an ordinary guest chest may
pass adjacent, uncredited selections from that gift. The host still checks the guest's bag and
the chest's contents. A payment, script, binding, different actor, partial credit or menu close
keeps its place in the queue. A script waiting on borrowed lists requests a close.
The [named-item case](../../../Code/tests/games/holder_transfer_flows.cpp) follows the same item
through two different guests' menus, each with its own host script.

Use **kHide (3)** to interrupt a local gift. UI::ProcessMessages (82082) passes both 3 and 4
to the menu unchanged at 116A02A. Only case 3 in the [1.7.104 handler](../journal/1.7.104/rewrite-commerce.tsv)
at RVA 92ED20 calls the callback with the accumulated value at menu +70h (92F20A).
A0C350 sends that integer to VM slot +158h. The handler reads the slot again (92F20D),
clears it (92F21D), then drops the reference (92F231). A later co-op picker can open after
this solo close. A force-hide alone risks leaving the callback live. This read does not establish
when the separate menu-close notification arrives or what happens if Show fails.

[CloseForDialogue](../../../Code/sync/dialogue/rules/Intercept.cpp) distinguishes a normal gift close
from closing a shop. [Conversations](../../../Code/adapters/Dialogue/Menu.cpp) keeps that decision
with the menu name. In `native-gift-interrupt`, Lydia interrupts the host's potion offer to
Valdr. Track the same VM stack until it finishes, verify Lydia on both games and check that
neither player lost a potion or reached stage 20. That scenario selects no item. The
[game cases](../../../Code/tests/games/conversation_flows.cpp) also press during the interruption
and open a fresh gift. The fake checks the offer and the return value. Only the native
check can establish that Skyrim processes the requested close.

51567 (92F6B0) registers ItemSelect at 92FB30. It borrows a list matching the ownership filter and calls
the giver's +2B0h removal at 92FC8B with reason 4 and the receiver. It adds quantity × entry value to
menu+70h and marks ItemList+50h pending. Copy the selection inside the call. Defer edits to these lists
until GiftMenu closes. The local menu can count a selection before host acceptance.

### A guest gives Valdr a potion

On 1.7.104, `TIF__00040F7E` calls `ShowGiftMenu(true, PotionList, false, true)` and
advances `dunMossMotherQST` to stage 20 only on a positive return. Returning zero for
every guest prevented the quest from progressing. The [new reads](../journal/1.7.104/rewrite-handlers.tsv)
and [scenario](../../../scripts/coop_harness/scenarios/dialogue/native_gift.py) use filter
000B15F9 and potion 0003EADD. The location-change story node
`MossMotherNodeCavernNode` (000C6CF2 in Skyrim.esm) names that quest, with conditions for
Moss Mother Cavern (0001927E) or Falkreath. The scenario visits the original reference
000411B9 in the cavern exterior before moving it to the test room. Require the running
quest and role 3 on both sides of the trip. A spawned copy of base 000411BA cannot
satisfy the role by itself.

- The menu enumerators 51583 and 51584 exclude quest objects and visit the ordinary
  form array at +20h, length +30h. The visitor 51834 stops on form equality or a
  matching keyword obtained through 14258. The host repeats that visit on its own
  form. A missing filter fails closed. ExtraOwnership on a list disqualifies it
  when stolen items are hidden. The picker's menu applies its own favor limit.
- 51018 returns the selected entry. 15995 reads the base and first list to calculate
  unit value, including temper and enchantment. The host borrows an entry around
  the actual removal list or the list about to be added. It reads the unit before
  mutation and counts only the observed quantity afterward. The picker sends no price.
- [SelectHolderItem](../../../Code/adapters/Holders/MenuAccess.cpp) intercepts the
  native removal. [RemoveItem](../../../Code/hooks/Intercepts/Holders.cpp) returns
  without calling the original for that press. The host moves items directly between
  its character and the NPC for a local transfer. An accepted guest transfer changes the
  guest bag through the normal amount message. A refusal leaves its contents alone.
  A UI job can select and close after the game has already drained its input. Keep the
  offer's ticket through the first input drain after the window disappears. This puts
  the last selection ahead of dismissal. On cancellation the host rejects a late press
  carrying the old ticket, even while the window is still closing. If the resumed
  script immediately requests another gift, keep that invitation until the last
  input from the first movie has drained. A cancellation names just one invitation.
- When an NPC offers supplies, a host picker uses the NPC's own inventory. A guest
  registers a temporary holder list. The
  copy must match the host's contents before Show because actor reports carry
  equipment only and a visible menu borrows the item lists. The temporary viewer
  closes when the menu opens or the offer ends.
  Since protocol 59 the host sends `NotifyHolderOpened` after publishing the contents.
  The guest waits for its own opening press and at least that revision before checking
  the local list. An older broadcast for the same NPC cannot open the gift menu.
  A refused or unmatched list ends the offer without a container notice.
  The reverse direction is covered in the fake. We have no live result for an
  NPC giving supplies to a guest.
- An ordinary container or shop can stay open until its owner closes it. Once
  free, allow two seconds for the NPC copy and up to 30 seconds for a stock
  read and reconciliation, as for other holder reads. A posted Show has its
  own two-second limit.
  If Show is still queued at cancellation or timeout, Hide queues behind it.
  Failure to appear returns zero. Back, dismissal or departure returns the value
  already committed. The death of the original speaker also ends the offer, even
  when the body retains the same identity.
- A manual save with a picker open reports that the party is not ready. When
  no other work blocks the save, the next publication interrupts just the offers
  open at the press. An offer that arrives later keeps its window. The serial
  update resumes the script outside the callback lock. Save again after settlement.
  Autosaves and routine publication leave the picker alone. A private join capture
  or departure interrupts it. A replaced VM never receives a reply.

The [live checklist](../../design/testing.md#session-checks-at-final-integration)
includes Back, kHide and an interrupted selection. The fake cannot verify Scaleform
focus, favor changes, or a native menu's cleanup with an empty callback.

### A guest takes supplies from Alvor

In the installed 1.7.104 records and scripts, `MQ102A` (0002BF9C) binds Alvor
(00013482) in alias 3. The supplies topic 0002D74B has different responses.
At stage 40 before 50, both `TIF__0002C44F` and `TIF__000D2325` set stage
47 in the opening fragment. The closing fragment calls `ShowGiftMenu(false)`
and discards its result. A player who backs out can therefore also reach 47.

The [supplies round of `native-gift`](../../../scripts/coop_harness/scenarios/dialogue/native_gift.py)
adds one sweetroll to Alvor on the host after the guest arrives. The guest's
copy must have that stock when its menu opens. One selection must take one from
Alvor, leave the host player unchanged, and give the guest one on both the
guest's screen and the host's roster. The script on the guest must stay idle.
This is a check to run in Skyrim. A passing stage check alone cannot establish it.

## Whose stock and how much

The [December 13 shop check](../../design/testing.md#session-checks-at-final-integration)
verified four consecutive purchases on Steam 1.7.104. The two players paid from their own
purses. The till rose by 24 gold and the stock fell from four rolls to zero in both games.
The separate Valdr checks stopped before the gift menu opened.

On 14 December, [two open counters](../../design/duo-investigations.md#a-purchase-with-both-shops-open)
on `3e9f98203` showed the separate holders. All four rolls came from Belethor.
His carried gold stayed at 12. The merchant chest went from 750 to 772 gold.
The guest paid 6 for each of three rolls and the host paid 4 for one.
[Both buyers](../../../Code/plugin/Play/ItemInput.cpp) used the co-op selection path.
This run leaves native solo behavior and a purchase from chest stock unverified.

Protocol 60 retires the old stock and trade packets. Both games use the holder menu request,
including the unit price and visible till. A reload reads the merchant and vendor chest from
the loaded game. The v23 party record still reads and validates its legacy stock list. New saves
write that list empty. A forced conversation closes the readers and discards uncommitted menu
orders. Stock returns and script transfers remain in order.

A sale can use spare copies from a row headed by a worn item. Require the worn list to still
exist and the spare copies to match every other field. When the selection includes the worn
copy, ask the seller to unequip it first. A fresh bag report makes the ordinary stack eligible
again. A sale does not invoke the native unequip helper while the menu borrows that row. See [items E10 and E11](../../requirements/features/items.md).

* 37383 (67ED10) caches the faction at actor+168h using time at +170h. Recalculation checks hours,
  conditions and vendor area. 13770 (1C22F0) reads that field directly at 1C23FD. It merges actor stock
  and the faction's merchant container (+D0h) into TESDataHandler+DB8h. 13773 (1C2BE0) also considers
  nearby owned references in a buy/sell area. Only actor and chest stock are replicated as contents.
  **Loose goods:** 13773 lists loose items the vendor's faction owns in that area, each with its own
  reference as ExtraOriginalReference. 13771 (1C2590) buys one at 1C29CD: the buyer's base becomes the owner, then
  the buyer's PickUpObject (+660h), never RemoveItem. 11930 drops that owner from the item inside 40533.
  Refused as stale on the duo 2026-12-19: 1ACC7 at Belethor's, reference C83E7, with the quoted revision and till both current.
  Now the press names the reference (`BarterPrice::goods`). The host checks the sale as before, then that 13770's area
  and owner rules list it. The area is 10000 units around the merchant for a cell location (29805), the faction's
  radius (+ACh) around a reference (29802). It pays the till, then grants a normal pickup marked `bought`.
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

[Steam 1.7.104 reads, 2026-12-12](../journal/1.7.104/rewrite-loot.tsv) for
[items E1](../../requirements/features/items.md) and [one roll](../../requirements/general/same-on-every-game.md).
The host runs Skyrim's own rolls for the world and NPCs. A guest keeps its solo rolls until
destructive preparation of the incoming party image. That callback switches the published
inbox before Skyrim initializes the new cells. The replacement inbox stays a guest through
installation, play and travel. PlayerRef (14h) keeps its native calls. A remote player copy
is registered by actor pointer even inside spawn, before its new form and handle are known.

* **World containers.** 16129 (23C380) reads the owner at InventoryChanges+8. It sets +19h
  while adding the inventory, so the usual container event cannot report the roll. It asks
  the reference for its calculation level at 23C3F4, skips already marked indices, then calls
  CalculateCurrentFormList at 23C597. Guest references skip 16129. The three calls at 22B289
  (16038), 2E6A0E and 35E9D9 all discard the result. Returning null leaves the surrounding
  inventory setup intact.
* **Actors.** 16129 uses the actor base level at 23C3E6. The two outfits at NPC+218h and +220h
  also supply fixed pieces through 23FA80. Keep this setup on copies. The random additions
  converge on 16128 (23C0B0) from 23C5F0 and 23FB59. The latter also serves InitOutfitItems
  through 233FB2. RCX is the changes, RDX the caller's temporary array, R8D the leveled
  index and R9 the outfit or null. Both callers dispose of the array. The callee makes
  extra lists and adds them through 16053 at 23C21D and 23C2FE. Skip that insertion on
  registered copies and on guest NPCs, even before adoption. Skyrim can still calculate
  the candidate. It never becomes gear the observer can equip or loot.
* **Death.** KillImpl at 6AADDE and ResetInventory at 6789BA both call 37198 (672B90).
  It rolls the base death list at 672C6A and adds the results at 672D62 or 672D89.
  Skip that call on the same observers. Leave the rest of death and reset intact.
  After native initialization or death an active inbox posts the form for any open
  readers. No actor or inventory pointer crosses the call.

### What a reader sees

* The host's native inventory is the source. A live story script's GetItemCount reads it
  directly. A duplicated guest world call is suppressed by PlanNative. Personal native
  queries can read the local base, saved changes and previous updates. A count never requests
  or prepares a holder. HostScriptItems prepares a placed chest on a real transfer.
* An actor report supplies worn gear and hands. ActorCopies::Dress and Equip can supply a
  missing visual piece before any holder read. Unopened pockets need no continuous inventory
  stream. The first ContainerMenu list, including a pickpocket list, can display base items,
  that visual gear or old saved quantities while the host answers.
* ContainerMenu kShow (51126) posts the handle. Holders::Send checks the local reference.
  HostHolders::Apply checks the player, holder and any actor life. It reads an NPC directly.
  For a placed chest, PrepareHolder waits for readers and runs 16038 if changes are absent,
  before 16040 can create empty changes (see [inventory reads](inventory-changes.md)).
  The reply gives the host's current ordinary stacks. Holders::Present reconciles them
  under the [menu reader guard](item-menus.md). A close discards access to that list.
* A guest cannot submit a take or plant through 51141 (9120D0) until that opening has
  received matching contents and the local quantities agree on the same handle and actor
  registration. 51141 calls AttemptPickpocket (40654) at 9121FB **before** removal.
  Waiting here avoids a private alarm or skill gain on an unconfirmed entry. All three
  callers (911784, 9118DD, 913DEF) check AL. An early press returns false and is never
  replayed. A valid attempt uses the picker's own chance roll. The host rechecks the
  actual stack on transfer. Concurrent players can still race for the same item.

The whole-game checks tagged `[loot]` cover entry, cell initialization, both readers, a
second opening, delayed script removal, picking a pocket and the subsequent death.
Check the first visible rows and pickpocket alarm in play. These tests exercise the
decision and real holder traffic with fake native inventories.

Barter similarly prepares the vendor chest at menu open, after 24495 checks its reset day.
Ordinary refreshes use Read. The other reasons to prepare a chest are an actual scripted
transfer, an evidence deposit and the initial contents of a newly created chest. A new runtime
twin can need an empty changes list before receiving the host roll. Each press checks the
birth against the world registry and the current handle.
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
