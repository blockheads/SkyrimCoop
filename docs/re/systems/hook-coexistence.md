# Hooks beside other SKSE plugins

Our engine hooks share functions with other plugins' hooks. They stay compatible only if the patch that goes in second can
relocate the one already there.

## Prologue copies break a jmp already in place

MinHook (our `HOOK_ID`) writes a 5-byte `E9 rel32` at a function's start and relocates whatever it overwrites,
including another plugin's jump. po3's `stl::hook_function_prologue<T, N>` (CommonLibSSE helpers in po3_FEC,
po3_LightPlacer, po3_PapyrusExtender) copies the first N bytes **raw** into its trampoline and jumps back to
`start + N`. When our jmp is already there, the copied `E9` is relative to the wrong address and jumps into
unmapped memory.

Our hooks go in at `SKSEPlugin_Load` (`InitPlugin` → `HOOK_COMMIT`). FEC installs at `kDataLoaded`, so FEC is
always the one that copies.

## TESNPC::UpdateHeadState (24724)

- Prologue `40 53 | 55 | 56 | 48 83 EC 40`: 8 bytes, the same on 1.7.104 (`0x1403C2940`) and 1.6.1170
  (`0x1403BB880`). Read in IDA (1.7.104) and in the unpacked 1.6.1170 executable.
- po3_FEC 6.1.3.1 `GRAPHICS::ARMOR::ATTACH::Install` (source: powerof3/FEC `src/graphics.cpp`):
  `hook_function_prologue<UpdateHeadAndHair, OFFSET(5, 8)>(RELOCATION_ID(24220, 24724))`. The DLL's RTTI name
  carries `$07`, which encodes 8.
- The 1.6.1170 crash (CrashLogger, 2026-11-29), worked out from its addresses: the head of 24724 is `jmp 0x13FFF1EF2` (FEC's
  14-byte stub). FEC's trampoline T = `0x13FFF1F00` holds our copied `E9`, which jumps to T + (relay − 24724) =
  `0x13FB37216`, the faulting address. That puts our relay at `0x13FF00B96` = MinHook slot `0x13FF00B80` + 0x16
  (8 copied bytes and a 14-byte jump).
- Callers: five direct calls and no indirect references (the rest is `.pdata`). Read in IDA on 1.7.104 (the
  journal); on 1.6.1170 each offset was checked for an `E8` to 24724 in the unpacked executable (no 1.6.1170 IDA
  session on this branch). The offsets are the same on both:
  - 24725 (`InitWornOn3D`) +0x2EB: worn items' 3D, then the head state
  - 24732 (`AttachHead`) +0x169: the built head attached to the head bone, then the head state. A tail call
    position: 24724's `rax` becomes AttachHead's return
  - 24740 (`RebuildWornAndHead`) +0x4E8 and +0x562: the worn models, `InitWornOn3D`, the head built (preprocessed
    or `TESRace::BuildRuntimeHead`) and attached; also on the background Load3D thread
  - 24741 (`AttachWornForms`) +0x104: each worn form attached by type, then the head state and `AttachParts` (15678)
- The return: no common result assignment in 24724's epilogue, and none of the five callers reads `rax` after the
  call (FEC declares `void`, skee64 `SInt32`). Our hooks pass it through as `uint64_t`, so AttachHead's tail is
  unchanged.
- skee64 (source: expired6978/SKSE64Plugins `skee64/SKEEHooks.cpp`) `Write5Call`s 24732+0x169 and 24725+0x2EB at
  its own `SKSEPlugin_Load` when face overlays are on; its wrappers call a fixed 24724. SKSE loads plugins in
  directory order, so either of us can write a site second:
  - skee64 first: we read its wrapper as the site's target and call it (ours → skee64 → 24724).
  - skee64 second: its call replaces ours. On the first main loop frame (every `SKSEPlugin_Load` has run),
    `FunctionHookManager::ReportPatchedOver` finds the site no longer calls ours, logs the plugin, and chains:
    ours → skee64's wrapper → 24724.
  - Hot reload (test builds only) puts our recorded bytes back, which then drops a later writer's call: cog
    swaps are not supported on the pack yet.

## The rule

Where another plugin patches a function's prologue, we hook its call sites instead. We read each site's current target, so
we chain onto anyone who patched it first; a plugin that writes the site after us (a raw `write_call` that drops our
call) is caught on the first main loop frame and chained behind ours (`FunctionHookManager::AddCallSite`).
Deferring our hooks to `kDataLoaded` would only race the other listeners, and FEC also patches at `kNewGame`.

Known prologue copiers in the Gate to Sovngarde pack, by AE ID, from their source: FEC 24724; LightPlacer
15704, 34154, 19678, 38780, 18895, 19679, 15660; PapyrusExtender 16024, 44213. Of these, we hook only 24724.

## Two hooks of ours on one function

MinHook takes one hook per target: a second `MH_CreateHook` returns `MH_ERROR_ALREADY_CREATED`. A failed
`FunctionHook` must not own the target, or its destructor's `MH_RemoveHook` takes out the hook that went in. That
happened on 25931 in test builds (seen 2026-11-30 as "HookLinearCast ... patched over by unknown": the engine's own
prologue `48 8B C4 41 56` back in place). The harness's swing watch now chains under the game's hook (`AddChained`),
and a failed hook logs "not installed" and leaves the target alone. The patched-over warning prints the first bytes:
the original prologue means removed, not overwritten.
