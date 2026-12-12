# Script dispatch on Steam 1.7.104

[Read-only IDA journal](../journal/1.7.104/rewrite-scripts.tsv). No live measurements. See also
[Papyrus](papyrus-guest-scripts.md), [dialogue](rewrite-dialogue.md) and [CTDA](conditions.md).

## A queued call belongs to one invocation

* SendEvent 104800 dispatches to each attached script through VM +312 at 0x1414b3ab0. A timer is
  one delivery even when several scripts receive it. The INFO event sink 53997 uses +328 at
  0x1409df997. It can bypass SendEvent. Capture ActiveLine at the query, including the end stage.
* RawFuncCallQuery 104943 copies self at 0x1414c6619. The arguments' count and data come from
  +0x18 and +8 at 0x1414c667c and 0x1414c6683. This is where the activating copy in OnActivate
  can identify the doer after the native press scope ends.
* A query can die before a stack receives it. CommonLibSSE-NG RawFuncCallQuery slot 0
  (252599, 0x141b29828) points to 105032. At 0x1414c8a29 it saves the deletion flags,
  destroys the arguments at 0x1414c8a32 and tests bit 0 at 0x1414c8a84 before freeing 0x50
  bytes at 0x1414c8a92. Retire the pending query before the destructor. A stack already owns
  its own copy by then.
* 104848 takes the stack and the query smart pointer. At 0x1414b9987 and 0x1414b9994 they go into
  the same message. Associate them before the push at 0x1414b99b7. A false result still goes through
  the overflow path at 0x1414b9a44 and 0x1414b9aea returns the original result. Keep the cause until
  Stack destruction (104480), including latent waits and migration between threads.
* NativeFunctionBase::Call 104651 reads stack +0x60 and copies frame +0x28 at 0x1414a9cb7. A
  completed nonlatent call writes stack +0x70 at 0x1414a9e28 and returns 0. Scope PlayerRef changes
  to the call. The comparison site is CodeTasklet 105220. 53954 and 53955 publish delayed jobs.
  A cast runs later in 55744, with its own copy of the cause.

## Payment and screens

* RemoveItem 56218 allocates 0x30 bytes. At 0x140a483ed–0x140a4841a it fills the stack (+0xc),
  source and destination handles (+0x10, +0x14), item form (+0x18), evaluated count (+0x1c),
  silent flag and VM pointer before calling 53955 at 0x140a4844b. CommonLibSSE-NG's vtable
  218376 slot 1 (0x1419a7fb0) points to **56098**. Its ordinary item path passes the count to
  removal at 0x140a41aa1. Its result is an empty Variable constructed at 0x140a41b23–0x140a41b33.
  Replace only the deduction, leaving the latent queue and return to Skyrim.
* PayFine 40659 reads the amount again at 0x14075a77d. Its call to PayGoldToContainer 37511
  at 0x14075a78b returns to 0x14075a790. The latter reads inventory at 0x14068a94c. The caller
  ignores its result, then handles confiscation separately at 0x14075a808.
* At CTDA item 29924 retain comparison order. The subject of 653–655 is the NPC. These three
  routines load g_thePlayer inside the calculation, even with the correct NPC subject and target.
  37498 loads inventory at 0x1406882fb, calls GetGoldAmount at 0x140688323, then independently
  loads player level, Speech and perk owner at 0x140688349, 0x1406883a3 and 0x140688411.
  37499 loads those at 0x1406884b6, 0x140688510 and 0x14068857e. It calls powf at 0x14068856c,
  applies perk entry 46 at 0x14068859c and truncates at 0x1406885a1. 37500 loads player
  Speech, level and perk owner at 0x1406885f2, 0x140688650 and 0x140688675. It applies entry
  43 at 0x140688698. Use the picker for these inputs and the party balance for affordability.
* Barter 50955 takes the actor. OpenInventory 54728 can force ContainerMenu 51140 mode 3.
  ShowTrainingMenu 55582 passes its fourth argument to 52942. The receiving game needs its
  own live representative for the actor.

## Further direct paths

* Guard dialogue uses CTDA 497. 22627 passes the optional faction to 21704. That path reads
  the host player's gold at 0x14033cb21, falls back to the subject actor's crime faction at
  0x14033cb30, then compares against player vfunc 0xB8 at 0x14033cb4e. Faction.CanPayCrimeGold
  55793 calls the same vfunc at 0x140a349b3 before reading gold at 0x140a349bc. Use 40641 for
  the host's bounty and the published party purse for both. Keep confiscation separate.
* 53987 finds a stage fragment at 0x1409de537 and calls VM +320 at 0x1409de6d9. The native scope
  covers that synchronous path. Spell.Cast 55747 writes its stack id at 0x140a32f31 and calls
  QueueDelayFunctor at 0x140a32f80. 55744 resolves the source and target handles at +0x18
  and +0x1c (0x140a32a05 and 0x140a32a1b). The blame handle at +0x20 is separate, read at
  0x140a32a35. Resolve a player target again at execution, preserving the source, blame
  and explicit NPC targets. 105220 compares object handles at 0x1414d60b9–0x1414d60df.
* 54076 takes its own filter lock at 0x1409e86c3, starts with a true result and checks its
  form and reference at 0x1409e8709 only for an existing list. Release the player's extra data
  and alias array locks first. The empty probe distinguishes unfiltered aliases as described in
  [inventory changes](inventory-changes.md). Query the live filter again after a load.
