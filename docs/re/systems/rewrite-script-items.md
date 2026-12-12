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

## Scope

Resolve the script variables before PlayerRef substitution. At the job's run, resolve the handles
with 17201 and check the actual player and opposite endpoint against that order. Only the host
can submit it. A named destination spends only the source's items. A personal AddItem
credits one bag. A story gift to the player goes to the party and the host's reward history.
Removing an unwatched personal item marks one subsequent gold payment on that stack as a sale.
A collection recognized by the quest filter instead clears that mark. A fetch script with no
such filter looks like a sale. A copy's
outfit is never the source of that player's personal bag. The holder path covers placed containers and
registered NPCs. Unsupported specific references, lists and game-local forms at a guest endpoint
cannot be converted to plain stacks. Bound and equipped lists remain with their existing owners.

An untouched placed chest is initialized with 16040 before counting. The VM has already
resolved the placed reference when its job ran. PrepareDeposit looks up the form and resolves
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
