# Scripted inventory moves on Steam 1.7.104

[Read-only IDA journal](../journal/1.7.104/rewrite-script-items.tsv). Static evidence only.
The existing [script dispatch](rewrite-scripts.md) covers RemoveItem 56218, its job 56098 and both queues.

* ObjectReference.AddItem 56145 rejects None and ineligible forms before it queues anything. At
  `0x140a44c46` it allocates 40 bytes. The stores at `0x140a44c66–0x140a44c97` fill the reference
  count (+8), VM stack ID (+0xc), destination handle (+0x10), item form ID (+0x14), evaluated
  count (+0x18), silent flag (+0x1c) and VM (+0x20). It calls QueuePostRenderCall 53955 at
  `0x140a44cc7`. Tag the job before publishing it and forget it on queue failure.
* Vtable slot 1 at `0x1419a7f50` points to 56095 at `0x140a415c0`. It resolves the handle and item
  at `0x140a415f9` and `0x140a41610`. A specific reference takes the one-object path at
  `0x140a41669`. The ordinary path passes the count at `0x140a4168f`. The result at
  `0x140a416ba–0x140a416cf` is an empty script variable. Construct it once in Skyrim's return
  buffer when the ledger handles the job. Skyrim resumes the waiting stack.

* The ordinary path is 56489 (`0x140a56220`). For a leveled item list (type 0x35) it rolls
  `TESLeveledList::CalculateCurrentFormList` 14751 at the receiver's `GetCalcLevel(false)` 20205, then adds every result
  with 16127. Lucan's gold is such a list (C0405, MS13 `Fragment_17`, 2026-12-20). The host rolls it when the job runs
  and orders each result. A story's reward uses the host's player's level (The party's R2). A form list (0x5b) adds
  every item in it and is still refused for a guest. Read in the executable, not journaled.

* The one-object path (`0x140a564c0`) takes the reference itself. It removes it from the world (`0x1402f38a0`: vfunc
  0x23, `TESObjectREFR::SetDelete` 19565) and then adds the item (`0x1402e7b60`). 19565 tail-calls
  `TESForm::SetDelete` 14636: that sets the deleted flag (0x20) and then calls vfunc +0x50, `AddChange` 14607 with
  flag 1, so the change hook sees a reference already flagged (disassembled, 2026-12-23; no IDA database was open).
  `defaultAddToLinkOnLoadScript` does this when its cell loads, on the host only: BleakFallsBarrow01's scroll 3C5A9
  goes into 67DCC. Nobody picked it up, so the guest's lay there still. The host now orders every placed item its
  game deletes out of the world (`HostInventory::Deleted`). A created item is followed as a drop.

* Skyrim flags what it frees, too. GarbageCollector::Add 36459 (`0x14064dab0`) calls SetDelete(true) through vfunc
  +0x118 (`0x14064db51`), and in the same call takes the form id away, whoever still holds the reference: 14627 at
  `0x14064dcc7` erases it from the form map, SetFormID(0) follows at `0x14064de0d`. So a freed item is not found by its
  id, while a placed one really removed is found with its flag: RemoveItem (56098), the console (22510) and an NPC's
  pickup (37521) free only a reference no plugin file holds (14621), and Delete (56154) only one with a created id
  (IsTemporaryFormID 14633). The host therefore asks again between frames
  (`Inventory::BetweenFrames`), and only an item found with its flag leaves the world. Items freed to come back:
  - The cell's unload: 13721 (`0x1401bbc80`) calls 19113 (`0x1402c5890`), which stores each one's changes (35570) and
    frees it. Seen on both games in QASmoke (ladles 32AFE, 32AFF, 32B00) as the party left.
  - A quest's or script's hold that outlasts the unload: DemoteReference 15331 frees it at `0x140204d55`
    ([copy lifecycle](copy-lifecycle.md)). Seen in QASmoke: a ladle a quest held stayed in the host's memory after the
    unload and was gone from it once the quest let go.
  - A move to a place that is not loaded: 19799 clears its parent cell and frees it at `0x1402f267f`.

## Scope

Resolve the script variables before PlayerRef substitution. At the job's run, resolve the handles
with 17201 and check the actual player and opposite endpoint against that order. Only the host
can submit it. A named destination spends only the source's items. A personal AddItem
credits one bag. A story gift to the player goes to the party and the host's reward history.
Removing an unwatched personal item marks one subsequent gold payment on that stack as a sale.
A collection recognized by the quest filter clears that mark. A fetch script without a
matching filter can look like a sale.

If the picker leaves, a child query passing PlayerRef still belongs to that departed player.
Calls confined to a chest and an NPC can still run. A script that cached a copy before
a wait can also keep its form ID. The party rules match it to the original query, reject
a number reclaimed by a live actor and allow a substitute receiver only for a shared
operation. An absent form ID gives no proof. The fake checks the case where the ID
survives. Whether a particular suspended Papyrus call still has it needs a live read.

The next sale payment uses up the seller mark without crediting another player. A later
story grant can still reach everyone. The host checks the job's world, item, count and
direction and rejects a destination belonging to another player. A retired recipient can
lose its handle before the job runs. Only a confirmed story gift survives that loss.
The host orders the grant once and records it for returning characters. The
[`[departed-deed]` cases](../../../Code/tests/games/script_dispatch_flows.cpp)
cover departure before AddItem, at job execution and before the host order.

A copy's outfit is never the source of that player's personal bag. The holder path covers placed containers and
registered NPCs. Unsupported specific references, lists and game-local forms at a guest endpoint
cannot be converted to plain stacks. Ordinary payments and transfers skip bound and equipped lists.

Only a scripted transfer calls PrepareHolder on a placed chest. A script's GetItemCount
leaves it alone. See [the first roll](rewrite-commerce.md#when-a-chest-can-roll) for why
16038 precedes 16040. The VM has already resolved the placed reference when its job ran.
PrepareHolder looks up the form and resolves
the current handle. It neither loads a cell nor requires 3D. The two-second allowance for
re-resolution is a scheduling bound. A changed handle ends that operation. Its completed
parts stay committed. During a missing reference, the next ordinary chest press can run if
it involves a different player and a different placed chest.

A normal UI reader holds a list for a menu pass. ItemMenuWatch handles its refresh. GiftMenu
borrows across frames, so an obstructed script requests that window's close. A 30-second
no-progress limit also bounds a stuck reader or world transition. The player's chat identifies
the item if a transfer times out. See
`game.holders.abandoned_script_transfers` for timeouts. A synchronous GetItemCount reads the
last published ledger. While a transfer is queued it cannot promise the post-transfer balance.

The harness records up to 128 distinct unclassified world-script method names on player bodies
in `game.unclassified_player_calls`, across the lifetime of that plugin. These include questions
as well as writes. A name identifies a call worth checking, not proof of a lost write.

For live verification use the Red Eagle sword box in RebelsCairn01 with only the guest carrying
`0x9fd50`. Check the guest's bag and the host's recorded amount through the handoff and return.
The historical `sword-box-asks-client` scenario's count on the outfit copy is obsolete.

## Story items and outfits

On Steam 1.7.104 the existing [EquipItem read](inventory-changes.md#a-scripts-equipitem-2026-11-23-ida-17104-read)
identifies 54661. It adds missing clothing directly through 16053. Dispatch reads the caller and the
item before player substitution. A quest, its alias, a dialogue info or a scene can give an item.
The caller check follows `GuestScripts::IsStoryScript` at `dc4d621a2`. A body effect, an equipment
script or an ordinary reference calling AddItem cannot grant the item to the party.

For an ordinary removable story outfit, the host intercepts the synchronous call and queues a single
Dress order instead. The host records a missing-item credit per player and tells present owners to put
it on. The serial adapter waits out readers and resolves the current personal stack through
`EquipStack` (38894, no wear lock). The next bag and actor observations supply the actual result.
No VM worker edits an inventory. A following script read can still see the old outfit until the order
settles. The saved gift carries a dress flag so an outstanding award stays ordered after a sheet change.
An arrival catching up in its bag gets missing clothing without replaying old outfit changes.
Setup calls and non-armour forms stay with Skyrim.

A restraint with `abPreventRemoval` also stays with Skyrim. For a guest's deed on PlayerRef the host
substitutes that guest's registered actor and runs 54661 on the stand-in. If the actor is unavailable
the substitution fails closed. Only the stand-in can wear that native lock. Its next equipment
refresh can replace it. Neither owner's bag is dressed or charged, and no lock enters reward history.
For a host deed Skyrim acts on the actual host player. This preserves personal armour during guest
jail travel. Crime R2 shares travel, confiscation and skill costs. Items E16 describes why replicating
the lock as ordinary story clothing would prevent every player from changing clothes. The forced
restraint flow checks the selected actor and both bags. The stand-in's visible duration still needs
a native check.

## One quest list

The host ledger holds the exact inventory of each player. Outfit actors carry their visible equipment.
A bag review at menu close can see changes to the existing alias with no container event. Report
losses before gains, including a return to a previously emptied key. This keeps the limit of one
copy per binding intact on both equip and unequip. A guest can propose an improvement to a matching
list. The host rechecks its real list and publishes only the observed result, including to arrivals
that already have an older save image. Each game preserves its own wear state. A created enchantment
travels by effects, charge and chosen name. An existing quest display name keeps Skyrim's precedence.

A host script taking the guest's sole unworn bound item first consumes the host's real list.
A guest losing a mirror cannot delete the original. Before propagating a removal, the adapter checks
the actual alias lists again because an unsupported list can be missing from the portable bag read.
A new plain stack in the same read could mean a binding was released. An unchanged plain twin is safe.
An ambiguous, worn or locked removal is left alone. The [removal evidence](inventory-changes.md)
covers the danger of freeing a worn list during an unequip. Sales and buyback now transfer the
actual list through the [merchant or vendor chest](rewrite-commerce.md#chests-and-bindings).

Live checks still needed include `quest-dresses-every-player` on both targets, a guest temper followed
by a named host enchant, a guest-directed `RemoveItem` with a plain twin on the host, and a bag menu
kept open during each edit. Check the actual list and quest stage, the displayed hands and the host
ledger separately. Verify save and rejoin after the menu closes.
