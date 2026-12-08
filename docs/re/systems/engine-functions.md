# Engine functions: one signature per ID

Every engine function the client calls or hooks has exactly one typed declaration, in `Code/engine/Functions/`.
Calls and hooks take their type from it, so a wrong argument list fails to compile, not at runtime.

```
Code/engine/Functions/Actor.h
  ENGINE_SIGNATURE(37612, void(Actor*, uint32_t)); // Actor::SetLifeState
        │
        ├── a call:   ENGINE_FUNCTION(s_setLifeState, 37612);
        │             s_setLifeState(pActor, kDead);       // typed by the table
        │
        └── a hook:   struct SetLifeState : Hooks::Detour<37612> { static void Hook(Actor*, uint32_t); };
                      Hooks::Install<SetLifeState>();
                      // Hook's type must be the table's (static_assert); Real runs the engine's
```

## The pieces

- `Code/engine/EngineFunction.h`:
  - `ENGINE_SIGNATURE(id, type)` specializes `Engine::Signature<id>`. An ID with no signature doesn't compile.
  - `ENGINE_FUNCTION(name, id)` is a `static constexpr Engine::Function<id>`. It resolves the address on first use,
    like the old `POINTER_SKYRIMSE`.
- `Code/engine/Hooks/FunctionHook.h`. Each install form asserts that the hook's type is the ID's signature.
  - A hook struct (`Code/engine/Hooks/Sides.h`: `Detour`, `OnCopy`, `OnOwned`, `CopyCause`, `Before`), installed with
    the others at startup by `Hooks::Install<T>()`; its `Real` is the engine's original.
  - `Hooks::TrampolineOf<id>`: the engine's original, behind a chained or harness hook.
  - `Hooks::Chain<id>`: chains under a hook already in place.
  - `Hooks::HookNow<id>`: installs at once, while the game runs (a harness command).
  - `Hooks::Resolve<id>`: points a trampoline at the engine function without hooking it; `Hooks::ResolveOnly<T>()`
    does it for a hook struct whose `Hook` is called directly while its patch is off.
- IDs of one signature that share a helper get one struct each (the item menus' `ProcessMessage`, the two ragdoll
  drives); an ID that differs by runtime is one struct whose base the `#if` picks (the Sleep/Wait OK callback: 52488
  on 1.6.1170, 524025 on 1.7.104).
- Data at an ID stays a `POINTER_SKYRIMSE` or `VersionDbPtr<T>`. Both refuse a function type.
- Call-site trampolines (`SwapCall`, `PutCall`) hook one call instruction rather than an ID, so they keep their own
  type.

## Checked by

- **The compiler:**
  - each hook's type;
  - each call's arguments;
  - no function type in a `VersionDbPtr`.
- **`scripts/check_re.py`** (in `scripts/check.sh`), for both runtimes' code:
  - every `ENGINE_SIGNATURE` is in `Code/engine/Functions/`, once per ID, and something calls or hooks it;
  - nothing outside `Code/engine/Hooks/` builds a trampoline with its own type or hooks an engine address through
    MinHook or `FunctionHook` directly.
- **`scripts/check_re.py` against IDA:** a signature must agree with the prototype set by hand in IDA (the RE
  journals' latest `type` row for its ID) on the parameter count and on which values travel in XMM registers. IDA's
  own guesses aren't compared (`docs/design/lint.md`, Engine signatures).
- **`ENGINE_REFERENCE.md`** lists each ID's signature row beside its calls and hooks (`build_re_data.py`).

## What typing found (2026-12-07)

- **`TESObjectREFR::MoveTo` (56626, `MoveTo_Impl`) passed its target handle with one indirection too many.**
  - The engine takes `const uint32_t&` and reads it only when moving the player, as the queued travel's target reference
    (`0x140a5d4ed`).
  - Our call passed a `uint32_t*` by reference, so the engine read the low 32 bits of the null handle's address as a
    handle. It now passes the null handle itself.
- 22 IDs had conflicting declarations in different files. The rest were imprecise types (`void*` for a known struct,
  a missing `const`), now one type each.
