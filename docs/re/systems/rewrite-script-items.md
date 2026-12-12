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
can submit it. A named destination spends only the source's items. A direct AddItem
to a guest is a personal credit here. Story gift classification requires separate evidence. A copy's
outfit is never the source of that player's personal bag. The holder path covers placed containers and
registered NPCs. Unsupported specific references, lists and game-local forms at a guest endpoint
cannot be converted to plain stacks. Bound and equipped lists remain with their existing owners.

For live verification use the Red Eagle sword box in RebelsCairn01 with only the guest carrying
`0x9fd50`. Check the guest's bag and the host's recorded amount through the handoff and return.
The historical `sword-box-asks-client` scenario's count on the outfit copy is obsolete.
