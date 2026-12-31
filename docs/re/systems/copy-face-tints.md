# A copy's face tints after its 3D is built again (2026-11-08)

Playtest 2026-11-08: players' copies had black faces after loading into a new area.

## Material check in the rewrite (2026-12-12)

[FacePaint](../../../Code/adapters/Actors/FacePaint.cpp) checks both the shader property and the material
before reading or assigning the tint texture. CommonLibSSE-NG's `BSLightingShaderMaterialFacegen` has
`tintTexture` at +0xA0. An ordinary lighting material ends there. In the local 1.7.104 executable, Address
Library 254749 resolves to RVA 0x1B400B8 and the vtable's RTTI type descriptor names
`.?AVBSLightingShaderMaterialFacegen@@`. Recheck the material after creating the texture. A queued
head can finish after the actor has a model, so material availability wakes pending presentation.
The default characters in the [carry check](../../design/testing.md#copies-and-movement) had empty masks.
That run did not exercise painting.

## The engine path (1.7.104, IDA names recorded)

1. A new area (or `Reset3D`) builds the actor's 3D again: `AIProcess::Update3DModel_Impl` (39395) calls
   `TESNPC::BuildHead` (24731; skee64's `PreprocessedHeads`), which makes a new `BSFaceGenNiNode` and with it new
   head parts and a new face material (`BSLightingShaderMaterialFacegen`).
2. `BuildHead` loads the preprocessed head (`TESNPC::LoadPreprocessedHead`, 24727: `GetFaceGeomPath` 24726, the
   FaceGeom nif) if `bUseFaceGenPreprocessedHeads` holds and the file exists, else builds the head at runtime from
   the race's head parts (`TESRace` 25366).
3. The face part's tint texture (`tintTexture`, material `+0xA0`) comes from the base's FaceTint .dds
   (`TESNPC::ApplyFaceTintFileToHeadPart` 24728, `TESNPC::GetFaceTintPath` 24708). The path is built from the root
   `faceNPC`'s plugin file: a temporary base (a player's copy, `FF` id) has none, so the texture is null: a black
   face, the vanilla "dark face" look.

`FaceGenSystem::Paint` renders the owner's tints into a texture (`CreateSourceTexture` 70717,
`ApplyMasksToRenderTarget` 27040) and sets it as that material's `tintTexture`. The material belongs to the head
it was painted on; a head built again has a new material without it.

## How the engine renders a face tint at runtime

A copy's head is always built at runtime (`TESRace::BuildRuntimeHead` 25366): there is no FaceGeom file for its
temporary base. Each head part then goes through `BSFaceGenManager::PrepareHeadPartForShaders` (26838). For the face
part with a Facegen material it makes a new render texture, renders tint masks into it (`ApplyMasksToRenderTarget`
27040), and sets it as the material's `tintTexture` (`+0xA0`). The masks it renders:

1. the player's base (`7`): `PlayerCharacter`'s tint masks (`+0xB20`);
2. a base with `TESNPC+0x244` set: the player's overlay tint masks (`+0xB60`, the vampire skin);
3. any other NPC, only with `bUseFaceGenPreprocessedHeads` off: `TESNPC::GetTintMasks` (`1403C8870`), the base's
   tint layers (`tintLayers`, `+0x260`) over its race's tint assets.

With the setting on (the default) an NPC is expected to have its FaceTint file, so step 3 is skipped and the texture
stays unrendered: the vanilla dark face. A copy lands there on every head build.

The engine's own way for a copy would be step 3: the owner's tints as the copy base's tint layers, with that one
check passed for copies' bases.

Measured on the duo (2026-11-09, `guest-changes-looks-in-session` with the snapshot's `base_layers`): the guest's own
player base has no tint layers (`tintLayers` null) after the race menu, while its `PlayerCharacter` holds 34 tint
masks; the host's copy's base has none either. The player's tints live only on `PlayerCharacter`, so the NPC record
coop sends cannot carry them. Step 3 would need coop to build the layers: one per race tint asset (`GetTintMasks`
gives an asset with no layer its default colour and alpha), matched by texture path, and a patch of the check inside
26838, which can run on a queued head's thread.

## Which head part is the face

`BuildHead` builds from the base's own head parts, unless `TESNPC::HasOverlays` (24790) holds: for an NPC,
`overlayRace` (`+0x1E8`) set and not its race (`+0x158`). Then it builds from the base overlays
(`GetBaseOverlays` 24791 / `GetNumBaseOverlays` 24792, a global map keyed by the base). A vampire keeps its old face
this way. The face node names its geometry after the part it was built with, so the face is looked up through
`TESNPC::GetCurrentHeadPart`, as RaceMenu (skee64 `GetHeadGeometry`) and CommonLibSSE-NG's
`GetCurrentHeadPartByType` do. Looking it up by the own part found no geometry on a vampire copy:
`guest-changes-looks-in-session` showed `geometry: False` after the vampire change. It had passed before only because
`Generated` stayed true from a paint of the old head.

## What coop does

Every head attach ends in `TESNPC::UpdateHeadState` (24724): `TESNPC::AttachHead` (24732: `Update3DModel_Impl`,
`QueuedHead`, `QueuedCharacter`, `ModifyFaceGen`) and 24740 call it after attaching the face node; worn changes
reach it through 24725. RaceMenu hooks the same calls to put its face overlays back (skee64
`UpdateHeadState_Enable_Hooked`). Coop hooks the function (`hooks/HeadEvents.cpp`) and queues an
`ActorHeadUpdateEvent` (a queued head can finish off the main thread). `CharacterService::OnActorHeadUpdate` paints a
copy with a `FaceGenComponent` whose head is not painted; new tints are painted when they arrive (spawn, looks
change). A copy spawned before its 3D has no head to paint yet: its first head's update paints it.

### Off the main thread, and the cog swap

A queued actor's 3D is built on the loader thread, and two of its routes end in our hook (read in IDA 2026-12-04,
journal `agent-head-update-crash.tsv`):

- Worn items, the crash's (measured: the stack of 2026-12-03): `BackgroundProcessThread` 13049 →
  `QueuedCharacter::BackgroundLoad3D` 13108 → `QueuedReference::BackgroundLoad3D` 13019 → `Actor::Load3D` 37177 →
  `TESObjectREFR::Load3D` 19727 → its tail 20103 (graph, then for an NPC) → 19743 → `TESNPC` 24740 → `InitWornOn3D`
  24725, whose `+0x2EB` call to 24724 is our hook site 0.
- The head attach: 13108 → `QueuedCharacter::AttachQueuedHead` 13110 → `TESNPC::AttachHead` 24732 (hook site 1), with
  its `QueuedHead` child's face node (built by `QueuedHead::BuildHead` 13092).

The crash (`SkyrimCoop.dll+123E2B7`, `mov r8d, [rbx]`, `rbx = 0x388`): the hook posted through `World::Runner()`,
which is `s_pCurrent + 0x380` (read in the built DLL); `RunnerService`'s `TaskQueue`, mutex first, is at `+0x8`, so a
null `s_pCurrent` reads `0x388`. A cog swap has two windows with a null `s_pCurrent`: the new DLL commits its hooks
(`InitPlugin`) before `Plugin::Start` makes the World, and the old one's `~World` nulls it before `PluginUnload`
removes the hooks. Hooks now post with `World::Post` / `World::Queue`, which hold a `WorldGate::Reader` and drop the
event while there is no World; `World::SetCurrent` opens the gate, and `~World` of the current World closes it first
(services still find the World while they go). `World::Runner()` is private. GameTests `[cog-swap]`.

The painted texture is named `SkyrimCoop face tints` (`NiTexture::name`, `+0x20`). `FaceGenSystem::IsPainted` reads
the current head's face material: painted when its tint texture carries that name, so a worn change leaves a painted
head alone. The harness snapshot's `face` reads the head (`painted`, and `head`: geometry, material, tint name) and
the paint count.

Before this, `FaceGenComponent::Generated` was set once and never cleared by a 3D rebuild, so the copy kept the
first head's paint only.

Tests: GameTests "A player's copy keeps its painted face when its 3D is built again" (`[copy-looks]`): the fake's
actor builds its head the first frame its 3D is there and raises the event (`FakeEngine::BuildHeads`); its head and
tints go with its 3D (`DropHead`: `Unload3D`, a move to another cell, a disable, its cell unloading). Without the
event's listener the flow fails.

## Texture release during reload

Steam 1.7.104, `20261212-211704-duo`, `d3ac642cf`. The host had painted 34 masks on the
guest copy. Six milliseconds after the new client reported 21 failed hook installations,
a worker raised an access violation. The failing target was **absolute** `0x11EBE0`,
outside the recorded modules. Adding the game base would lead to an unrelated routine.
The return address `SkyrimSE.exe+100F20A` identifies the call. See the
[read journal](../journal/1.7.104/rewrite-handlers.tsv) and `host-current.log`.

1. The Facegen material destructor (106785, 15267A0) drops the reference at +A0.
   The last reference calls the texture destructor at 15267EC.
2. NiSourceTexture (70723, EF3DF0) hands its +48h resource to the renderer's virtual
   slot +E0. At 77322 (100F190) the last release of the wrapper's +20h count calls
   COM slot +10h on non-null fields in order +10h, +0, +8, +0, +8, +10h.
   The failing indirect call at 100F207 is the second release of the +10h field.
3. Renderer::CreateRenderTexture (77299, 100D990) creates the texture at +0 and its
   shader resource view at +10h. The original head builder (26838) also uses this
   routine after 70717. The mask job (27040) holds a reference to the source texture.
   The plugin assigns its painted texture to the material after submitting the job.

The same crash came back on 2026-12-31 (`1f29570de`, run `20261231-070023-party-panel`): the
host's worker freed a head with a painted face, and the second release of the +10h field jumped to address 2.

**Cause (read and measured, 1.7.104).** Every maker gives each part one reference: 77299, and the paint job 27041, which
drops the texture it is given and puts in one from 77318. 77322 then releases each part twice. The second release reads
an object already freed. It does nothing while the memory is untouched, and calls through whatever another thread has
put there otherwise. Measured with two references added to each part before the call: 300 of 300 parts had one left
of three. All textures freed through the renderer's slot +E0 (108533) come here, not only painted faces.

**Fix.** `ReleaseTexture` (`Code/hooks/Intercepts/FrameGuards.cpp`) counts the wrapper down itself. For the last holder
it adds the reference that 77322 takes too many, then calls it. The fake engine has no Direct3D objects, so no offline
test covers this.
