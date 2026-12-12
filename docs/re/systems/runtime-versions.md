# Steam runtime builds

SkyrimCoop supports **1.7.104** (SKSE **2.3.1**, Address Library **v13**) and **1.6.1170** (SKSE **2.2.6**). The optional legacy configuration has no verified explosion child return for 43830. Children may appear twice there. The default
xmake `skyrim_version=latest` builds for 1.7.104; `--skyrim_version=1.6.1170` builds a separate DLL. Removed on
2026-11-26 (PR #146), restored 2026-11-29. Every difference is one constant in `Code/engine/RuntimeVersion.h`, except
the Sleep/Wait OK callback's ID, an `#if` in `hooks/Intercepts/Time.cpp` where `build_re_data.py` reads it.
Each binary advertises and checks its exact runtime; the launcher, resident loader and vanilla harness match the DLL.

The [live menu patches](rewrite-time.md#live-menus) are verified for Steam 1.7.104 only.
`LiveMenusVerified` leaves Skyrim's normal menu pauses intact on other builds. On 1.7.104 the stack search
and local map freeze calls are checked against image RVAs `0x116BA60` and `0xCE3AB0`. Recheck those two
targets in the executable when updating the runtime. The Address Library ID checks do not cover them.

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
players install SKSE and Address Library themselves ([install.md](../../install.md)).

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

**Restoration audit (2026-11-29).** Measured from both unpacked executables and Address Libraries by disassembly
(capstone); the 1.7.104 side of each changed path also read and named in IDA (journal `agent-restore-1170`); the
1.6.1170 IDA database was not opened.

- **IDs:** of the 905 IDs in `ENGINE_REFERENCE.md`, only `524025` is missing from the 1.6.1170 library.
- **Patch sites (28 places we patch inside an engine function):** 25 hold the same instruction at the same offset on
  both runtimes; for a call that means the same callee ID (the rel32 bytes differ). Among them the seven crime-warning
  calls (37556+0xF0/+0x13A, 39673+0x1CB/+0x207/+0x250/+0x29C/+0x2C8), now hooked on both. Different: the book call
  (51049) and the swing call (38628), in the table; the projectile jump (34452+0x374) differs only in a RIP-relative
  displacement our trampoline does not copy.
- **Structs:** the memory displacements of every function we use, compared between runtimes. Besides the player
  (+8, e.g. 52510 `+0x9B8`/`+0x9C0`) and the VM:
  - the default-object manager: 11436 (`objectInit[]`), 52538 (perk globals); see the table
  - the lockpicking menu: 51950, 51960 (built3D), 51981 (`LockpickingMenu::CheckLockpickCrime`: the reported flag,
    `+0x10D` / `+0x121`), 51968; every field from built3D on is 0x14 higher on 1.7.104
  - `BSWin32SaveDataSystemUtility` (109278): `Load_Impl` (35728) calls its vfunc at `+0x88` / `+0xB8`; we call its
    functions by ID only
  - `BSInputDeviceManager`: `PollInputDevices` (68617) reads `+0x88/+0xE0/+0x380` / `+0x98/+0xF0/+0x558`; we use
    only its event source at offset 0
  The 29 struct offsets added since the removal read the same on both.
- **Fixed by this audit, broken on 1.7.104 before it (both read in IDA):**
  - the beast perk globals: 52538 asks for default object 320 on 1.6.1170 and 326 on 1.7.104 (six inserted before
    it); we used 320/321 on both, so `GlobalEvents`' raise looked up `Snow LOD Material` and raised nothing
  - the lockpick crime flag: `CrimeEngine::LockpickMenu` put `Reported` at `+0x10D` on both, so on 1.7.104 the host's
    call of 51981 on a 0x10E-byte local read and wrote 0x14 bytes past it, and a caught guest set the wrong menu byte
  - on 1.6.1170, the lockpicking menu's main-thread build was off (its flag was thought 1.7-only), so a guest's
    lockpicking menu never built its lock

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
