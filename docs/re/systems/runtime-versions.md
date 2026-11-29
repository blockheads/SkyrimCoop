# Steam runtime builds

SkyrimCoop supports **1.7.104** (SKSE **2.3.1**, Address Library **v13**) and **1.6.1170** (SKSE **2.2.6**). The default
xmake `skyrim_version=latest` builds for 1.7.104; `--skyrim_version=1.6.1170` builds a separate DLL. Removed on
2026-11-26 (PR #146), restored 2026-11-29. Every difference is one constant in `Code/engine/RuntimeVersion.h`, except
the Sleep/Wait OK callback's ID, an `#if` in `WaitBridge.cpp` where `build_re_data.py` reads it.
Each binary advertises and checks its exact runtime; the launcher, resident loader and vanilla harness match the DLL.

```bash
# Primary build
scripts/xmake-msvc.sh f -m dev
scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin

# Legacy configuration and artifacts are separate; select the option on both commands.
scripts/xmake-msvc.sh f -m dev --skyrim_version=1.6.1170
scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin --skyrim_version=1.6.1170

# The same selector applies to staging, packaging and RE tools.
COOP_SKYRIM_VERSION=1.6.1170 python3 scripts/coop_test.py duo --keep-running
COOP_SKYRIM_VERSION=1.6.1170 scripts/package.sh
COOP_SKYRIM_VERSION=1.6.1170 python3 scripts/re/build_re_data.py
```

The normal output is `build/windows/x64/dev`; legacy output is `build/skyrim-1.6.1170/windows/x64/dev`.
Native tests remain under `build/linux`. `COOP_SKYRIM_VERSION=1.6.1170` also selects the legacy Windows configuration
in the build wrapper. Packages include `-skyrim-<version>` in their names and use separate build directories. They hold only our mod;
SKSE and the other vendor mods reach players through SkyrimModSync ([launcher.md](../../design/launcher.md)).

## Staging

Keep Steam's installation read-only. The harness selects a matching `SkyrimSE.exe` or saved
`SkyrimSE_<version>.exe` sibling by PE file version and copies it into its own game directory. `SKYRIM_EXECUTABLE`
can name an explicit source. SKSE's loader, selected runtime DLL, scripts and the matching Address Library are staged
there too. A private `build/runtime-vendor/<version>/` takes precedence when present; otherwise the existing
`SKYRIM_SKSE_DIR` and `SKYRIM_ADDRESS_LIBRARY_DIR` overrides or the Steam installation supply them.
Never deploy or launch without the shared DUO reservation, including from an isolated worktree.

A 1.6.1170 duo needs SKSE **2.2.6**'s own loader: 2.3.1's refuses an older exe ("out of date and incompatible").
`build/runtime-vendor/1.6.1170/` holds `skse64_loader.exe` and `skse64_1_6_1170.dll` (2.2.6) and
`Data/SKSE/Plugins/versionlib-1-6-1170-0.bin`; the exe is `build/re/SkyrimSE_1.6.1170.exe`:

```bash
COOP_SKYRIM_VERSION=1.6.1170 SKYRIM_EXECUTABLE=build/re/SkyrimSE_1.6.1170.exe python3 scripts/coop_test.py duo --keep-running
```

## Engine differences used by this port

| Binding | 1.6.1170 | 1.7.104 |
|---|---|---|
| Address Library file encoding | v2 delta records | v5 dense offsets, zero = absent |
| Player fields following the event bases | original offsets | +8 bytes |
| Player PositionPlayerEvent source | `0x388` | `0x390` |
| SkyrimVM implementation pointer | `0x200` | `0x210` |
| SkyrimVM frozen state | `0x680` | `0x690` |
| SleepWaitMenu OK callback ID | `52488` | `524025` |
| BookMenu ProcessMessage menu-mode call | `51049+0x6F` | `51049+0x71` |
| Weapon swing's `applyPointImpulse` call (vfunc `0xA0`) | `38628+0x6A6` | `38628+0x6BE` |
| Default objects | 366 | 372: `Help Manual NX` at 188, five `Help - Motion/Amiibo` at 263 |
| Werewolf / Vampire Available Perks (default object) | `320` / `321` | `326` / `327` |
| `BGSDefaultObjectManager` `objectInit[]` | `+0xB90` | `+0xBC0` |
| `LockpickingMenu` built-3D flag (51950 tests, 51960 sets) and the fields after it | `+0x108` | `+0x11C` |

The player and VM layouts have compile-time offset assertions. NativeReach's perk-point store classifier uses the
typed player offset too. The BookMenu patch checks for a direct call to ID `35406` before replacing it. The initial
upstream reference is [TiltedEvolution #885](https://github.com/tiltedphoques/TiltedEvolution/pull/885); the wait callback,
book call-site movement and our additional player fields were checked in the actual 1.7.104 executable.

**Restoration audit (2026-11-29, both unpacked executables and Address Libraries; inferred from the bytes, the 1.7.104
side read in IDA):**

- **IDs:** of the 905 IDs in `ENGINE_REFERENCE.md`, only `524025` is missing from the 1.6.1170 library.
- **Patch sites:** the bytes at all 28 places we patch inside an engine function were compared on both runtimes. 25 match,
  including the seven crime-warning call sites (37556, 39673), now hooked on both. They differ at the book call and the
  swing call (the table), and at the projectile jump (34452+0x374), which differs only in a RIP-relative displacement
  our trampoline does not copy.
- **Structs:** the memory displacements of every engine function we use were compared on both runtimes. Besides the
  player (+8), the differences are the default-object manager and the lockpicking menu (the table; the menu's flag
  was 1.7-only in our code until 2026-11-29, so on 1.6.1170 a guest's lockpicking menu never built its lock), a vtable that grew
  in `BSWin32SaveDataSystemUtility` (+6 slots; we call it by ID) and `BSInputDeviceManager`'s device fields (we use only
  its event source at offset 0). The 29 struct offsets added since the removal read the same on both.
- **The default objects were inserted, not appended:** `StatsMenu::ModifyPerkPoints` (52538) asks for 320 on 1.6.1170
  and 326 on 1.7.104. Until 2026-11-29 we used 320/321 (CommonLib-NG's SE numbers) on both, so on 1.7.104 the beast
  perk-point raise in `GlobalEvents.cpp` looked up `Snow LOD Material`, which is not a global, and raised nothing.

## IDA and reference data

Keep `SkyrimSE_1.7.104.i64` and `SkyrimSE_1.6.1170.i64` separate under `build/re`. Generated data belongs in
`build/re/<version>/annotations.json`. The importer checks both the runtime and input-file SHA-256 before changing
anything. Stable-ID notes from `ida_notes.tsv` carry their 1.6.1170 provenance; new/revalidated notes are exported
to `ida_notes_1.7.104.tsv`. Local instruction offsets in historical comments require review.

`ENGINE_REFERENCE.md` describes the primary runtime; `ENGINE_REFERENCE_1.6.1170.md` is the legacy index, generated on
demand and not kept in the repo.
Direct `VersionDbPtr` declarations and RTTI registrations are included, and runtime-specific hook branches are
selected before scanning. Crash tools select the matching annotation set from the recorded Skyrim version.

The decoder tests cover sparse v5 IDs, v2 deltas, wrong runtimes and truncation. Offline comparison of the production
C++ reader with the Python reader agreed on all **435,162** 1.7.104 mappings and **428,461** 1.6.1170 mappings.
Three unused RTTI IDs (`392519`, `394235`, `398437`) were already absent on both runtimes and remain absent.

## Acceptance

Restoration (2026-11-29): `scripts/check.sh` passed; both DLLs built. On 1.6.1170, boot/join and 18 targeted
scenarios (join, late join, shared wait, theft and crime warnings, books, lockpicking, a guest's swing, melee, map
markers) passed; `guest-swing-moves-host` failed its end comparison once and passed the rerun. On 1.7.104, the same 16
passed, with `guest-container-theft-and-fine` failing once on its known setup step (`docs/bugs.md`) and passing the rerun.

The port's acceptance (2026-11-02) ran the full fast gate and native results:
1.7.104 passed boot/join plus all 10 targeted scenarios; legacy passed boot/join and 9/10 (baseline physics tolerance).
Reviewed engine lock signatures are runtime-specific; live overlaps remain failures.
