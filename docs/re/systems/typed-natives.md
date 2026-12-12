# Calling Papyrus natives by ID

Steam 1.7.104, read on 2026-12-12 in [the IDA journal](../journal/1.7.104/typed-natives.tsv).
The rewrite can load after native registration and does not install the registration hook.
Looking up a callback by name then caches a null pointer. Like [Delete (56154)](copy-lifecycle.md),
the seven engine methods below call the registered Skyrim entry point by Address Library ID.

## Verifying the calls

Actor registration (54784) and ObjectReference registration (56246) associate each name
with a callback at `NativeFunction+0x50`. Follow the registered vtable's slot `0x16`
(`MarshallAndDispatch`). Each dispatcher passes the VM in RCX, the 32-bit stack ID in
EDX and the resolved actor or reference in R8. The table gives instruction RVAs for
the callback address load and the dispatcher's indirect call. Types after self and
the native return come from the registered template and the call instructions.

| Method | Native ID | Registration | Dispatcher ID and call | After self | Return |
|---|---:|---|---|---|---|
| Actor.GetCombatTarget | 54680 | `+0xa050e5` | 55047 `+0xa0e983` | none | `Actor*` |
| Actor.RemoveFromAllFactions | 54735 | `+0xa077bd` | 55055 `+0xa0ee8a` | none | `void` |
| Actor.IsInCombat | 54945 | `+0xa06c0f` | 55056 `+0xa0ef43` | none | `bool` |
| ObjectReference.GetAnimationVariableInt | 56166 | `+0xa4be62` | 56577 `+0xa58488` | `const BSFixedString&` | `int32_t` |
| ObjectReference.GetOpenState | 56177 | `+0xa4c880` | 56563 `+0xa57663` | none | `uint32_t` |
| ObjectReference.RemoveAllItems | 56215 | `+0xa4e4f3` | 56611 `+0xa5ae7d` | `TESObjectREFR*, bool, bool` | `void` |
| ObjectReference.Reset | 56219 | `+0xa4e7d5` | 56593 `+0xa594dc` | `TESObjectREFR*` | `bool` |

Each wrapper looks up the VM on every call and passes stack ID zero because it
runs outside a script stack. Without `GameVM` or its `virtualMachine`, writes do
nothing and reads return false, null, `kNone` or zero.

## Behavior at the boundary

- **Combat.** 54945 jumps through the actor's vtable at `+0x718`, preserving the
  player override. 54680 resolves the handle at `Actor+0x104`, releases the lookup
  reference and returns the pointer in RAX. The caller acquires no ownership.
  Constructors 54821 and 54819 bind the boolean and actor results respectively.
- **Factions.** Registration at `+0xa077b3` selects `NativeFunction0<Actor, void>`.
  54735 updates the base or extra factions and tail-jumps to 37670 at `+0xa01c07`.
  Dispatcher 55055 ignores RAX. The declaration in `Functions/Core.h` also applies
  to any future port of the inactive `FactionEvents.cpp` hook.
- **Graph variables.** Registration at `+0xa4be58` specifies a signed integer and
  a string by const reference. 56166 copies from R9, calls graph holder slot
  `+0x88` and logs a failed lookup through the VM at `+0xa459f9`. The public
  wrapper preserves all 32 bits as unsigned and returns zero for a null name pointer.
- **Open state.** 56177 moves R8 into RCX and jumps to 14288. It returns 0 through
  4 in EAX, matching the unsigned result registered by 56373. Only the public
  wrapper narrows it to the byte-sized `OpenState`.
- **Inventory.** 56611 passes the destination in R9 and two booleans on the stack.
  The wrapper keeps `nullptr, false, true`. At `+0xa480f3` and `+0xa480fb`, 56215
  reads the quest-item flag and stores it at outgoing `[rsp+0x30]`. At the call
  to 441567 (`+0xa48116`), ownership occupies `[rsp+0x20]` and `[rsp+0x28]` is
  zero. 441567 reads only those first two stack arguments. This explains the
  [quest-item behavior](inventory-changes.md) despite the third script argument.
- **Reset.** 56383 binds a boolean callback with one reference argument. At
  `+0xa4e7f2` registration installs the latent wrapper with a void script result.
  56219 takes the optional target in R9, uses the invalid handle for null and
  saves the stack ID, both handles and the VM in a ResetFunctor. It returns the
  result of queuing the post-render call (`+0xa4859f`, AL saved at `+0xa485a4`).
  56593 tests AL at `+0xa594fe`. `Actor::Reset()` passes null and remains void.
