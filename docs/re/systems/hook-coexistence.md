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
- Callers: five direct calls and no indirect references (the rest is `.pdata`). The offsets inside each function
  are the same on both runtimes:
  - 24725 (`InitWornOn3D`) +0x2EB
  - 24732 (`AttachHead`) +0x169
  - 24740 +0x4E8 and +0x562
  - 24741 +0x104
- skee64 patches the 24725 call site, not the prologue: the crash stack has a skee64 frame right above 24725+0x2F0
  (inferred from CrashLogger's stack scan).

## The rule

Where another plugin patches a function's prologue, we hook its call sites instead. We read each site's current target, so
we chain onto anyone who patched it first, and CommonLib's `write_call` chains onto us. Install order stops mattering.
Deferring our hooks to `kDataLoaded` would only race the other listeners, and FEC also patches at `kNewGame`.

Known prologue copiers in the Gate to Sovngarde pack, by AE ID, from their source: FEC 24724; LightPlacer
15704, 34154, 19678, 38780, 18895, 19679, 15660; PapyrusExtender 16024, 44213. Of these, we hook only 24724.
