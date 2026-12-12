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
* At CTDA item 29924 retain comparison order. For bribery 37498 reads gold at 0x140688328.
  37499 uses a power at 0x140688596, perk entry 46 and integer truncation at 0x1406885a8.
  37500 uses the Speech advantage at 0x140688657 and perk entry 43 at 0x140688698.
* Barter 50955 takes the actor. OpenInventory 54728 can force ContainerMenu 51140 mode 3.
  ShowTrainingMenu 55582 passes its fourth argument to 52942. The receiving game needs its
  own live representative for the actor.
